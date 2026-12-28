// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimeline.h"
#include "Blocking/TSAVPerformer.h"
#include "Algo/BinarySearch.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Interaction/TSAVSceneObjectComponent.h"

namespace TSAVBlocking
{
	constexpr int32 MaxTracks=128;
	constexpr int32 MaxSamples=1000000;
	constexpr double Interval=1./30.;
	constexpr double Epsilon=1.e-6;

	static bool ValidPoint(const FVector& Point)
	{
		return !Point.ContainsNaN() && Point.GetAbsMax()<=1.e7;
	}

	static bool SamePose(const FTSAVBlockingKey& A,const FTSAVBlockingKey& B)
	{
		return A.Feet.Equals(B.Feet,.01) && FMath::Abs(A.Yaw-B.Yaw)<.01 &&
			FMath::Abs(A.Weight-B.Weight)<.001 && FMath::Abs(A.Stride-B.Stride)<.01;
	}

	// Hold the last mark between separate takes. Interpolate the short way
	// through the 180-degree wrap and use the same pose on seek and playback.
	static FTSAVBlockingKey At(const FTSAVPerformerTrack& Row,double Time,FVector& Travel)
	{
		FTSAVBlockingKey Result;
		Result.Seconds=Time;
		Result.Feet=Row.Home;
		Result.Yaw=Row.Yaw;
		Travel=FVector::ZeroVector;
		const auto& Keys=Row.Keys;
		if (Keys.IsEmpty()) return Result;
		const int32 Right=Algo::UpperBoundBy(Keys,Time,&FTSAVBlockingKey::Seconds);
		if (!Right || Right==Keys.Num() || Keys[Right].bCut)
		{
			Result=Keys[FMath::Max(0,Right-1)];
			Result.Weight=0;
		}
		else
		{
			const auto& A=Keys[Right-1];
			const auto& B=Keys[Right];
			const double Alpha=(Time-A.Seconds)/(B.Seconds-A.Seconds);
			Result.Feet=FMath::Lerp(A.Feet,B.Feet,Alpha);
			Result.Yaw=FRotator::NormalizeAxis(A.Yaw+FMath::FindDeltaAngleDegrees(A.Yaw,B.Yaw)*Alpha);
			Result.Stride=FMath::Lerp(A.Stride,B.Stride,Alpha);
			Result.Weight=FMath::Lerp(A.Weight,B.Weight,Alpha);
			Travel=(B.Feet-A.Feet).GetSafeNormal2D();
		}
		Result.Seconds=Time;
		Result.bCut=false;
		return Result;
	}

	// Preserve earlier and later motion, even when the edit falls in a long
	// stationary hold. No unrecorded walk is synthesized across a gap.
	static void Splice(FTSAVPerformerTrack& Row,TArray<FTSAVBlockingKey>& Take)
	{
		const double Begin=Take[0].Seconds, End=Take.Last().Seconds;
		auto& Keys=Row.Keys;
		const int32 Left=Algo::LowerBoundBy(Keys,Begin-Epsilon,&FTSAVBlockingKey::Seconds);
		const int32 Right=Algo::UpperBoundBy(Keys,End+Epsilon,&FTSAVBlockingKey::Seconds);
		FTSAVBlockingKey Before,After;
		FVector Ignored;
		const bool bBefore=Left>0 && Left<Keys.Num() && !Keys[Left].bCut && Begin-Keys[Left-1].Seconds>Interval;
		const bool bAfter=Right>0 && Right<Keys.Num() && !Keys[Right].bCut && Keys[Right].Seconds-End>Interval;
		if (bBefore) Before=At(Row,Begin-Interval,Ignored);
		if (bAfter) After=At(Row,End+Interval,Ignored);
		Take[0].bCut=true;
		TArray<FTSAVBlockingKey> New;
		New.Reserve(Left+Take.Num()+2+Keys.Num()-Right);
		if (Left>0) New.Append(Keys.GetData(),Left);
		if (bBefore) New.Add(Before);
		New.Append(Take);
		if (bAfter) { After.bCut=true; New.Add(After); }
		else if (Right<Keys.Num()) Keys[Right].bCut=true;
		if (Right<Keys.Num()) New.Append(Keys.GetData()+Right,Keys.Num()-Right);
		Keys=MoveTemp(New);
	}
}

struct UTSAVTimeline::FBlockingRun
{
	TMap<FGuid,TWeakObjectPtr<ATSAVPerformer>> Actors;
	TMap<FGuid,TWeakObjectPtr<AStaticMeshActor>> Props;
	TMap<FGuid,TWeakObjectPtr<AActor>> Anchors;
	FGuid Controlled, Last;
	FTSAVBlockingKey Live;
	FVector Direction=FVector::ZeroVector;
	double Start=0;
	bool bRecording=false;
	TArray<FTSAVBlockingKey> Pending;
};

bool FTSAVTimelineData::ValidateBlocking() const
{
	using namespace TSAVBlocking;
	if (Performers.Num()>MaxTracks) return false;
	TSet<FGuid> Seen;
	int32 Count=0;
	for (const auto& Row : Performers)
	{
		if (!Row.Id.IsValid() || Seen.Contains(Row.Id) || Row.Name.TrimStartAndEnd().IsEmpty() ||
			Row.Name.Len()>200 || Row.ColorIndex<0 || Row.ColorIndex>=MaxTracks ||
			!ValidPoint(Row.Home) || !FMath::IsFinite(Row.Yaw) || FMath::Abs(Row.Yaw)>360 ||
			Row.Keys.Num()>MaxSamples-Count) return false;
		Seen.Add(Row.Id);
		Count+=Row.Keys.Num();
		double Last=-1;
		for (const auto& K : Row.Keys)
		{
			if (!FMath::IsFinite(K.Seconds) || K.Seconds<0 || K.Seconds>86400 || K.Seconds<=Last ||
				!ValidPoint(K.Feet) || !FMath::IsFinite(K.Yaw) || FMath::Abs(K.Yaw)>360 ||
				!FMath::IsFinite(K.Stride) || K.Stride<0 || K.Stride>1.e9 ||
				!FMath::IsFinite(K.Weight) || K.Weight<0 || K.Weight>1) return false;
			Last=K.Seconds;
		}
	}
	if (Props.Num()>256)return false;
	int32 Total=0;
	for(const auto& P:Props)
	{
		if (!P.Id.IsValid() || Seen.Contains(P.Id) || P.Name.TrimStartAndEnd().IsEmpty() || P.Name.Len()>80 || P.Keys.IsEmpty())return false;
		Seen.Add(P.Id);
		double Prev=-1.;
		for(const auto& K:P.Keys)
		{
			if(++Total>20000 || !FMath::IsFinite(K.Seconds) || K.Seconds<0 || K.Seconds<=Prev || K.Seconds>=86400 ||
				K.Label.Len()>200 || !K.Holder.IsValid() || !ValidPoint(K.Position) ||
				(!K.bSetPiece && !Performers.ContainsByPredicate([&](const auto& R){return R.Id==K.Holder;})))return false;
			Prev=K.Seconds;
		}
	}
	return true;
}

void UTSAVTimeline::ResetBlocking()
{
	if (CastState) for(auto& Entry:CastState->Props) if(auto* A=Entry.Value.Get()) A->Destroy();
	if (CastState) for (auto& Entry : CastState->Actors)
		if (auto* Actor=Entry.Value.Get()) Actor->Destroy();
	CastState=MakeShared<FBlockingRun>();
}

FGuid UTSAVTimeline::ControlledId() const {return CastState?CastState->Controlled:FGuid();}
FGuid UTSAVTimeline::LastPerformer() const {return CastState?CastState->Last:FGuid();}
bool UTSAVTimeline::RecordingMovement() const {return CastState && CastState->bRecording;}
double UTSAVTimeline::TakeStart() const {return CastState?CastState->Start:0.;}

bool UTSAVTimeline::CanEditCast() const
{
	return CastState && !bPlaying && !bChase && !ControlledId().IsValid();
}

FTSAVPerformerTrack* UTSAVTimeline::FindPerformer(FGuid Id)
{
	return Data.Performers.FindByPredicate([Id](const auto& Row){return Row.Id==Id;});
}

void UTSAVTimeline::EvaluateBlocking(bool bLocate)
{
	if (!CastState) return;
	for (const auto& Row : Data.Performers)
	{
		auto& Weak=CastState->Actors.FindOrAdd(Row.Id);
		if (!Weak.IsValid())
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags|=RF_Transient;
			Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Weak=GetWorld()->SpawnActor<ATSAVPerformer>(Row.Home,FRotator(0,Row.Yaw,0),Params);
			if (!Weak.IsValid()) {Note=TEXT("Unable to place character / ")+Row.Name; continue;}
		}
		if (Row.Id==ControlledId() && !bLocate) continue;
		FVector Travel;
		const auto Pose=TSAVBlocking::At(Row,Cursor,Travel);
		const bool bOffstage=Row.bOffstageBeforeFirst && Row.Id!=ControlledId() &&
			!Row.Keys.IsEmpty() && Cursor<Row.Keys[0].Seconds;
		if (Weak->IsHidden()!=bOffstage) Weak->SetActorHiddenInGame(bOffstage);
		if (Row.Id==ControlledId()) {CastState->Live=Pose; CastState->Direction=Travel;}
		Weak->Pose(Pose.Feet,Pose.Yaw,Pose.Stride,Pose.Weight,Row.ColorIndex,Travel);
	}
	EvaluateProps();
}

FGuid UTSAVTimeline::AddPerformer()
{
	if (!CanEditCast()) return {};
	if (Data.Performers.Num()>=TSAVBlocking::MaxTracks) {Note=TEXT("This show already has 128 characters."); return {};}
	int32 Slot=0;
	while (Data.Performers.ContainsByPredicate([Slot](const auto& Row){return Row.ColorIndex==Slot;})) ++Slot;
	auto& Row=Data.Performers.AddDefaulted_GetRef();
	Row.Name=FString::Printf(TEXT("Character %d"),Slot+1);
	Row.ColorIndex=Slot;
	Row.Home=ATSAVPerformer::StartingSpot(GetWorld(),Slot);
	Row.Yaw=FRotator::NormalizeAxis(ATSAVPerformer::StartingYaw(GetWorld()));
	const FGuid Id=Row.Id;
	EvaluateBlocking();
	if (!CastState->Actors.FindRef(Id).IsValid())
	{
		CastState->Actors.Remove(Id);
		Data.Performers.Pop();
		return {};
	}
	CastState->Last=Id;
	Note=TEXT("Name the character and choose Enter Blocking to rehearse.");
	Changed();
	return Id;
}

bool UTSAVTimeline::RenamePerformer(FGuid Id,const FString& Name)
{
	auto* Row=FindPerformer(Id);
	if (!CanEditCast() || !Row) return false;
	const FString Trimmed=Name.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Len()>200) {Note=TEXT("Choose a name from 1 to 200 characters.");return false;}
	if (Row->Name!=Trimmed)
	{
		Row->Name=Trimmed;
		Note=TEXT("Character renamed.");
		Changed();
	}
	return true;
}

bool UTSAVTimeline::SetPerformerHome(FGuid Id,FVector Feet,double Yaw)
{
	auto* Row=FindPerformer(Id);
	if (!CanEditCast() || !Row || !Row->Keys.IsEmpty() || !TSAVBlocking::ValidPoint(Feet) || !FMath::IsFinite(Yaw)) return false;
	Row->Home=Feet;
	Row->Yaw=FRotator::NormalizeAxis(Yaw);
	EvaluateBlocking();
	Changed();
	return true;
}

bool UTSAVTimeline::RemovePerformer(FGuid Id)
{
	for(const auto& P:Data.Props)for(const auto& K:P.Keys)if(!K.bSetPiece && K.Holder==Id)
	{ Note=TEXT("Reassign this character's prop handoffs before removing them.");return false; }
	if (!CanEditCast() || !Data.Performers.RemoveAll([Id](const auto& Row){return Row.Id==Id;})) return false;
	if (auto* Actor=CastState->Actors.FindRef(Id).Get()) Actor->Destroy();
	CastState->Actors.Remove(Id);
	if (CastState->Last==Id) CastState->Last.Invalidate();
	Note=TEXT("Character and movement removed.");
	Changed();
	return true;
}

bool UTSAVTimeline::ClearMovement(FGuid Id)
{
	auto* Row=FindPerformer(Id);
	if (!CanEditCast() || !Row) return false;
	if (!ArchiveMovementTake(*Row)) return false;
	Row->Keys.Empty();
	EvaluateBlocking();
	Note=TEXT("Movement cleared. Character returned to its starting mark.");
	Changed();
	return true;
}

bool UTSAVTimeline::ShiftMovement(FGuid Id,double NewStart)
{
	auto* Row=FindPerformer(Id);
	if (!CanEditCast() || !Row || Row->Keys.IsEmpty() || !FMath::IsFinite(NewStart) || NewStart<0) return false;
	const double Delta=NewStart-Row->Keys[0].Seconds;
	if (Row->Keys.Last().Seconds+Delta>86400.) {Note=TEXT("Movement must fit within one day.");return false;}
	for (auto& K : Row->Keys) K.Seconds+=Delta;
	Row->Keys[0].Seconds=NewStart;
	EvaluateBlocking();
	Note=TEXT("Movement retimed.");
	Changed();
	return true;
}

bool UTSAVTimeline::ControlPerformer(FGuid Id)
{
	if (!CanEditCast() || !FindPerformer(Id)) { Note=TEXT("Pause playback and select one character first.");return false; }
	CastState->Controlled=CastState->Last=Id;
	CastState->Start=Cursor;
	EvaluateBlocking(true);
	if (!CastState->Actors.FindRef(Id).IsValid()) { CastState->Controlled.Invalidate();return false; }
	Note=TEXT("Rehearsing. Start recording to keep movement.");
	return true;
}

void UTSAVTimeline::LeavePerformer()
{
	if (!ControlledId().IsValid()) return;
	if (RecordingMovement()) EndMovement();
	CastState->Controlled.Invalidate();
	EvaluateBlocking(true);
	++Generation;
}

FString UTSAVTimeline::PerformerName() const
{
	for (const auto& Row : Data.Performers) if (Row.Id==ControlledId()) return Row.Name;
	return FString();
}

bool UTSAVTimeline::BlockingPosition(FGuid Id,FVector& Feet) const
{
	if (!CastState) return false;
	if (const auto* Actor=CastState->Actors.FindRef(Id).Get())
	{
		Feet=Actor->GetActorLocation();
		return !Feet.ContainsNaN();
	}
	return false;
}

FTransform UTSAVTimeline::PerformerPose() const
{
	if (!CastState) return FTransform::Identity;
	return FTransform(FRotator(0,CastState->Live.Yaw,0),CastState->Live.Feet);
}

void UTSAVTimeline::MovePerformer(FVector WorldDelta,double NewYaw)
{
	const auto* Row=FindPerformer(ControlledId());
	if (!Row || WorldDelta.ContainsNaN() || !FMath::IsFinite(NewYaw)) return;
	auto& K=CastState->Live;
	WorldDelta.Z=0;
	const auto Previous=K.Feet;
	if (!WorldDelta.IsNearlyZero())
		K.Feet=ATSAVPerformer::MoveOnStage(GetWorld(),K.Feet,K.Feet+WorldDelta);
	const double Distance=FVector::Dist2D(Previous,K.Feet);
	K.Stride+=Distance;
	K.Yaw=FRotator::NormalizeAxis(NewYaw);
	if (Distance>.001) CastState->Direction=(K.Feet-Previous).GetSafeNormal2D();
	const double Dt=FMath::Clamp(double(GetWorld()->GetDeltaSeconds()),.001,.1);
	const double Target=FMath::Clamp(Distance/(Dt*75.),0.,1.);
	K.Weight=FMath::FInterpConstantTo(K.Weight,Target,Dt,8.);
	if (auto* Actor=CastState->Actors.FindRef(Row->Id).Get())
		Actor->Pose(K.Feet,K.Yaw,K.Stride,K.Weight,Row->ColorIndex,CastState->Direction);
	EvaluateProps();
}

bool UTSAVTimeline::BeginMovement()
{
	if (!ControlledId().IsValid() || bPlaying || bChase || Cursor>=86399.999) return false;
	CastState->Pending.Reset();
	CastState->Start=Cursor;
	CastState->bRecording=true;
	CaptureMovement(true);
	Play();
	if (!bPlaying) {CastState->bRecording=false; return false;}
	Note=TEXT("Recording movement. Other characters follow the timeline.");
	return true;
}

void UTSAVTimeline::CaptureMovement(bool bForce)
{
	using namespace TSAVBlocking;
	auto& Samples=CastState->Pending;
	auto K=CastState->Live;
	K.Seconds=Cursor;
	if (!Samples.IsEmpty())
	{
		const double Span=Cursor-Samples.Last().Seconds;
		if (Span<=Epsilon) { if (bForce) Samples.Last()=K; return; }
		if (!bForce && Span<Interval-Epsilon) return;
		if (Samples.Num()>=2 && SamePose(K,Samples.Last()) && SamePose(K,Samples[Samples.Num()-2]))
		{
			// Long stationary sections only need two endpoints.
			Samples.Last()=K;
			return;
		}
	}
	Samples.Add(K);
}

void UTSAVTimeline::EndMovement(bool bKeep)
{
	if (!RecordingMovement()) return;
	CaptureMovement(true);
	CastState->bRecording=false;
	Release(false);
	auto* Row=FindPerformer(ControlledId());
	auto& Take=CastState->Pending;
	int32 Available=TSAVBlocking::MaxSamples;
	for (const auto& Item : Data.Performers) Available-=Item.Keys.Num();
	if (bKeep && Row && Take.Num()>=2 && Take.Num()+2<=Available && ArchiveMovementTake(*Row))
	{
		TSAVBlocking::Splice(*Row,Take);
		Note=TEXT("Movement recorded. Save the event to keep it.");
		Changed();
	}
	else
	{
		Seek(CastState->Start);
		Note=!bKeep?TEXT("Take discarded. Previous motion preserved."):
			Take.Num()<2?TEXT("Take too short. Try again."):TEXT("Movement or alternate capacity reached. Remove a saved take or shorten the recording.");
	}
	Take.Empty();
	EvaluateBlocking(true);
}

TArray<TPair<FGuid,FString>> UTSAVTimeline::PropTargets() const
{
	TArray<TPair<FGuid,FString>> Targets;
	for(TActorIterator<AActor> It(GetWorld());It;++It)
		if(auto* O=It->FindComponentByClass<UTSAVSceneObjectComponent>();O && O->bVisible && O->ObjectId.IsValid())
			Targets.Emplace(O->ObjectId,O->DisplayName.IsEmpty()?It->GetName():O->DisplayName.ToString());
	Targets.Sort([](const auto& A,const auto& B){return A.Value<B.Value;});
	return Targets;
}

static AActor* TSAVPropAnchor(UWorld* World,FGuid Id)
{
	for(TActorIterator<AActor> It(World);It;++It)
		if(auto* O=It->FindComponentByClass<UTSAVSceneObjectComponent>();O && O->ObjectId==Id)return *It;
	return nullptr;
}

FGuid UTSAVTimeline::GiveProp(FGuid PropId,FGuid Holder,const FString& Label,bool bSetPiece)
{
	if (!CanEditCast() || Cursor>=86400.) return {};
	FTSAVPropKey K;
	K.Holder=Holder; K.Seconds=Cursor; K.bSetPiece=bSetPiece;
	if(bSetPiece)
	{
		auto* A=TSAVPropAnchor(GetWorld(),Holder);
		if(!A)return {};
		K.Label=Label.Left(200);
		FBox B=A->GetComponentsBoundingBox(true);
		K.Position=B.IsValid?FVector(B.GetCenter().X,B.GetCenter().Y,B.Max.Z+4.):A->GetActorLocation();
	}
	else
	{
		auto* R=FindPerformer(Holder);
		if(!R)return {};
		K.Position=R->Home;
		K.Label=R->Name;
	}
	int32 Total=0;
	for(const auto& Row:Data.Props) Total+=Row.Keys.Num();
	if(Total>=20000){Note=TEXT("Prop key limit reached.");return {};}
	FTSAVProp* P=Data.Props.FindByPredicate([&](const auto& Prop){return Prop.Id==PropId;});
	if(!P)
	{
		if(PropId.IsValid() || bSetPiece || Data.Props.Num()>=256 || Label.TrimStartAndEnd().IsEmpty())return {};
		P=&Data.Props.AddDefaulted_GetRef();
		P->Name=Label.Left(80);
	}
	P->Keys.RemoveAll([&](const auto& Key){return FMath::Abs(Key.Seconds-Cursor)<.000001;});
	P->Keys.Add(K);
	P->Keys.Sort([](const auto& A,const auto& B){return A.Seconds<B.Seconds;});
	Note=P->Name+TEXT(" / ")+K.Label+TEXT(" at ")+Format(Cursor);
	EvaluateProps();
	Changed();
	return P->Id;
}

void UTSAVTimeline::RemovePropKey(FGuid PropId,double At)
{
	if(!CanEditCast())return;
	for(auto& P:Data.Props)if(P.Id==PropId && P.Keys.RemoveAll([At](const auto& K){return K.Seconds==At;}))
	{
		if(P.Keys.IsEmpty()){RemoveProp(PropId);return;}
		EvaluateProps();Changed();return;
	}
}

void UTSAVTimeline::RemoveProp(FGuid PropId)
{
	if (!CanEditCast())return;
	Data.Props.RemoveAll([PropId](const auto& P){return P.Id==PropId;});
	if (auto* A=CastState->Props.FindRef(PropId).Get()) A->Destroy();
	CastState->Props.Remove(PropId);
	Note=TEXT("Prop removed from this timeline.");
	Changed();
}

FVector UTSAVTimeline::PropPosition(FGuid Id) const
{
	if(CastState)if(auto* A=CastState->Props.FindRef(Id).Get())return A->GetActorLocation();
	return FVector::ZeroVector;
}

void UTSAVTimeline::EvaluateProps()
{
	if(!CastState)return;
	for(const auto& P:Data.Props)
	{
		auto& Weak=CastState->Props.FindOrAdd(P.Id);
		const int32 I=Algo::UpperBoundBy(P.Keys,Cursor+1.e-6,&FTSAVPropKey::Seconds)-1;
		if(I<0){if(Weak.IsValid())Weak->SetActorHiddenInGame(true);continue;}
		const auto& K=P.Keys[I];
		const bool Mic=P.Name.StartsWith(TEXT("Handheld"));
		if(!Weak.IsValid())
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags|=RF_Transient;
			Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* A=GetWorld()->SpawnActor<AStaticMeshActor>(FVector::ZeroVector,FRotator::ZeroRotator,Params);
			if(!A)continue;
			Weak=A;
			A->SetActorEnableCollision(false);
			auto* Mesh=A->GetStaticMeshComponent();
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,Mic?TEXT("/Engine/BasicShapes/Cylinder.Cylinder"):TEXT("/Engine/BasicShapes/Cube.Cube")));
			Mesh->SetWorldScale3D(Mic?FVector(.042,.042,.24):FVector(.17,.018,.235));
		}
		Weak->SetActorHiddenInGame(false);
		if(K.bSetPiece)
		{
			auto& Target=CastState->Anchors.FindOrAdd(K.Holder);
			if(!Target.IsValid())Target=TSAVPropAnchor(GetWorld(),K.Holder);
			FVector Place=K.Position;
			if(Target.IsValid())
			{
				const FBox B=Target->GetComponentsBoundingBox(true);
				if(B.IsValid)Place=FVector(B.GetCenter().X,B.GetCenter().Y,B.Max.Z+(Mic?2.2:1.));
			}
			Weak->SetActorLocationAndRotation(Place,Mic?FRotator(90,0,0):FRotator(0,0,90));
		}
		else if(auto* Actor=CastState->Actors.FindRef(K.Holder).Get())
			Weak->SetActorLocationAndRotation(Actor->RightHand(),Actor->GetActorRotation()+FRotator(Mic?-32:0,0,0));
		else Weak->SetActorHiddenInGame(true);
	}
}
