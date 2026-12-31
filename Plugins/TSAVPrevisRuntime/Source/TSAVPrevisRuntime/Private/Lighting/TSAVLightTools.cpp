// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVLightTools.h"
#include "Lighting/TSAVArtChannels.h"
#include "Core/TSAVUnits.h"
#include "Lighting/TSAVBasicLights.h"
#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Components/SpotLightComponent.h"
#include "Components/LocalLightComponent.h"
#include "Engine/Light.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVTransformGizmoActor.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace TSAVLightTools
{
namespace Patch
{
	struct FRecord
	{
		FString Name, Make, Model, Mode, Id, Status, Channels;
		int32 Universe=0, Start=0, Count=0;
		FVector Location=FVector::ZeroVector;
		bool bVisible=true, bConflict=false;
	};
	static FString Quote(FString Field)
	{
		Field.ReplaceInline(TEXT("\r"),TEXT(" "));
		Field.ReplaceInline(TEXT("\n"),TEXT(" "));
		Field.ReplaceInline(TEXT("\t"),TEXT(" "));
		const FString Trimmed=Field.TrimStart();
		if (!Trimmed.IsEmpty() && (Trimmed[0]=='=' || Trimmed[0]=='+' || Trimmed[0]=='-' || Trimmed[0]=='@')) Field=TEXT("'")+Field;
		return TEXT("\"")+Field.Replace(TEXT("\""),TEXT("\"\""))+TEXT("\"");
	}
}

bool WritePatch(UWorld* World, FString& OutPath, FString& OutMessage)
{
	using namespace Patch;
	OutPath.Empty();
	OutMessage=TEXT("Could not write the patch. Check the project folder.");
	if (!World || !World->GetGameInstance()) return false;
	const auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
	const FString Show=Project ? Project->GetProjectName() : TEXT("Show");
	const auto* Catalog=Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
	TArray<FRecord> Rows;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();
		auto* Fixture=Cast<ATSAVDMXFixture>(*It);
		if(Fixture && Fixture->IsShowAccessory() && !Fixture->GetFixturePatch())continue;
		if (!Fixture && !(Meta && Meta->ObjectType==ETSAVObjectType::Fixture && (It->IsA<ALight>() || It->IsA<ATSAVBasicLight>()))) continue;
		auto& Row=Rows.AddDefaulted_GetRef();
		Row.Name=Meta ? Meta->DisplayName.ToString() : It->GetName();
		Row.Id=Meta ? Meta->ObjectId.ToString(EGuidFormats::DigitsWithHyphens) : It->GetName();
		Row.Location=It->GetActorLocation();
		Row.bVisible=!It->IsHidden() && (!Meta || Meta->bVisible);
		if (!Fixture)
		{
			Row.Model=It->GetClass()->GetName();
			Row.Status=TEXT("Preview only");
			continue;
		}
		auto* Def=Catalog ? Catalog->Fixtures.FindByPredicate([&](const FTSAVDMXFixtureDefinition& Profile)
		{
			return Profile.DefinitionId==Fixture->FixtureDefinitionId;
		}) : nullptr;
		Row.Make=Def ? Def->Manufacturer.ToString() : FString();
		Row.Model=Def ? Def->DisplayName.ToString() : Fixture->FixtureDefinitionId.IsNone() ? Fixture->ExchangeGDTFName : Fixture->FixtureDefinitionId.ToString();
		Row.Mode=Fixture->GDTFModeName;
		const auto* P=Fixture->GetFixturePatch();
		const auto* Mode=P ? P->GetActiveMode() : nullptr;
		if (!Mode) { Row.Status=TEXT("Unpatched"); continue; }
		if (!Mode->ModeName.IsEmpty()) Row.Mode=Mode->ModeName;
		Row.Universe=P->GetUniverseID();
		Row.Start=P->GetStartingChannel();
		Row.Count=FMath::Max(P->GetChannelSpan(), Mode->ChannelSpan);
		TArray<FString> Functions;
		for (const auto& Function : Mode->Functions)
		{
			Row.Count=FMath::Max(Row.Count,Function.GetLastChannel());
			const int32 First=Row.Start+Function.Channel-1;
			const int32 Last=Row.Start+Function.GetLastChannel()-1;
			const FString Range=First==Last ? FString::FromInt(First) : FString::Printf(TEXT("%d-%d"),First,Last);
			Functions.Add(Range+TEXT(" ")+Function.Attribute.Name.ToString());
		}
		if (Mode->bFixtureMatrixEnabled)
		{
			const auto& Matrix=Mode->FixtureMatrixConfig;
			TArray<FString> Cells;
			for (const auto& Cell : Matrix.CellAttributes) Cells.Add(Cell.Attribute.Name.ToString());
			Functions.Add(FString::Printf(TEXT("%d Matrix %dx%d [%s]"),Row.Start+Matrix.FirstCellChannel-1,
				Matrix.XCells,Matrix.YCells,*FString::Join(Cells,TEXT("/"))));
		}
		Row.Channels=FString::Join(Functions,TEXT(" | "));
		if (Row.Universe<1 || Row.Universe>63999 || Row.Start<1 || Row.Count<1 || Row.Start+Row.Count-1>512)
			Row.Status=TEXT("Invalid range");
		else if (Def && !Def->IsLightOption())
			Row.Status=TEXT("Non-light profile. Verify device and channel assignments");
		else if (Def)
		{
			const FString Problem=TSAVArtChannels::PreviewReason(*Def,*Fixture);
			if (!Problem.IsEmpty()) Row.Status=TEXT("Preview only | ")+Problem;
		}
		else Row.Status=TEXT("Preview only | Unverified profile");
	}
	if (Rows.IsEmpty())
	{
		OutMessage=TEXT("Add a light to the event before exporting its patch.");
		return false;
	}
	Rows.Sort([](const FRecord& A, const FRecord& B)
	{
		if (A.Universe!=B.Universe) return A.Universe==0 ? false : B.Universe==0 || A.Universe<B.Universe;
		if (A.Start!=B.Start) return A.Start<B.Start;
		return A.Name==B.Name ? A.Id<B.Id : A.Name<B.Name;
	});
	TMap<int32,int32> Occupied;
	for (int32 I=0; I<Rows.Num(); ++I)
	{
		auto& Row=Rows[I];
		if (Row.Universe<1 || Row.Universe>63999 || Row.Start<1 || Row.Count<1 || Row.Start+Row.Count-1>512) continue;
		for (int32 C=Row.Start; C<Row.Start+Row.Count; ++C)
		{
			const int32 Key=Row.Universe*512+C;
			if (const int32* Used=Occupied.Find(Key)) Rows[*Used].bConflict=Row.bConflict=true;
			else Occupied.Add(Key,I);
		}
	}
	const TCHAR* Unit=TSAVUnits::DistanceUnit();
	FString CSV=FString::Printf(TEXT("Show,Fixture,Manufacturer,Model,Mode,Universe,Address,End,Channels,Status,Visible,X %s,Y %s,Z %s,Fixture ID,Channel assignments\r\n"),Unit,Unit,Unit);
	int32 Review=0;
	for (auto& Row : Rows)
	{
		if (Row.bConflict) Row.Status=Row.Status.IsEmpty() ? FString(TEXT("Overlap")) : TEXT("Overlap | ")+Row.Status;
		if (!Row.Status.IsEmpty()) ++Review; else Row.Status=TEXT("Patched");
		const FString PatchData=Row.Count>0 ? FString::Printf(TEXT("%d,%d,%d,%d"),Row.Universe,Row.Start,Row.Start+Row.Count-1,Row.Count) : TEXT(",,,");
		CSV+=FString::Printf(TEXT("%s,%s,%s,%s,%s,%s,%s,%s,%.4f,%.4f,%.4f,%s,%s\r\n"),
			*Quote(Show),*Quote(Row.Name),*Quote(Row.Make),*Quote(Row.Model),*Quote(Row.Mode),*PatchData,
			*Quote(Row.Status),Row.bVisible ? TEXT("Yes") : TEXT("No"),TSAVUnits::ToDisplay(Row.Location.X),TSAVUnits::ToDisplay(Row.Location.Y),TSAVUnits::ToDisplay(Row.Location.Z),*Quote(Row.Id),*Quote(Row.Channels));
	}
	const FString Folder=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Lighting");
	if (!IFileManager::Get().MakeDirectory(*Folder,true)) return false;
	const FString Stub=FPaths::MakeValidFileName(Show).Left(60)+TEXT("-Patch-")+FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
	FString Path=Folder/(Stub+TEXT(".csv"));
	for (int32 N=2; IFileManager::Get().FileExists(*Path); ++N) Path=Folder/FString::Printf(TEXT("%s-%d.csv"),*Stub,N);
	if (!FFileHelper::SaveStringToFile(CSV,*Path,FFileHelper::EEncodingOptions::ForceUTF8)) return false;
	OutPath=FPaths::ConvertRelativePathToFull(Path);
	OutMessage=FString::Printf(TEXT("Saved %d light(s). %d to review. %s"),Rows.Num(),Review,*FPaths::GetCleanFilename(OutPath));
	return true;
}

bool TraceTarget(UWorld* World, AActor* Light, const FVector& Eye, const FVector& Direction, FVector& Target, const TArray<AActor*>& Lights)
{
	if (!World || !Light || Direction.IsNearlyZero()) return false;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TSAVAim),true,Light);
	for (auto* Ignore:Lights) if (IsValid(Ignore)) Params.AddIgnoredActor(Ignore);
	for (TActorIterator<ATSAVTransformGizmoActor> It(World); It; ++It) Params.AddIgnoredActor(*It);
	FHitResult Hit;
	const FVector End=Eye+Direction*1000000.;
	while (World->LineTraceSingleByChannel(Hit,Eye,End,ECC_Visibility,Params))
	{
		if (AActor* Object=Hit.GetActor(); Object && Object->IsHidden())
		{
			Params.AddIgnoredActor(Object);
			continue;
		}
		Target=Hit.ImpactPoint;
		return true;
	}
	// A blank stage plot may have no floor mesh. Only use the floor ahead of the viewer.
	if (FMath::Abs(Direction.Z)<.0001) return false;
	const double Distance=-Eye.Z/Direction.Z;
	if (Distance<0. || Distance>1000000.) return false;
	Target=Eye+Direction*Distance;
	return true;
}

static bool ApplyAim(AActor* Actor, const FVector& Target, FString& Message, bool bRotateMount, FString& BeforeState, bool& bStopped)
{
	auto* Meta=IsValid(Actor) ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	if (!Meta || Meta->bLocked || !Meta->bVisible || Actor->IsHidden() || !Actor->GetGameInstance())
	{
		Message=TEXT("Select a visible, unlocked light.");
		return false;
	}
	auto* Commands=Actor->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	auto* Fixture=Cast<ATSAVDMXFixture>(Actor);
	auto* Basic=Cast<ATSAVBasicLight>(Actor);
	if (!Commands || (Fixture && !Fixture->ProjectsBeam()) || (!Fixture && !Basic) || Target.ContainsNaN()) return false;
	if (Actor->IsA<ATSAVBasicPoint>())
	{
		Message=TEXT("A point source shines in all directions.");
		return false;
	}
	if (Fixture && !bRotateMount && (Fixture->IsPerimeterMount() || !FMath::IsNearlyEqual(Fixture->PanMinDegrees,Fixture->PanMaxDegrees) ||
		!FMath::IsNearlyEqual(Fixture->TiltMinDegrees,Fixture->TiltMaxDegrees)))
	{
		float Pan=0,Tilt=0;
		double Error=0;
		if (!Fixture->SolvePreviewAim(Target,Pan,Tilt,Error))
		{
			Message=TEXT("Outside head travel. Try another point or use Rotate mount.");
			return false;
		}
		BeforeState=Fixture->CaptureTSAVState();
		for (int32 I=0; I<2 && Fixture->PreviewEffects.IsValidIndex(I); ++I)
		{
			bStopped|=Fixture->PreviewEffects[I].Wave!=0;
			Fixture->PreviewEffects[I].Wave=0;
		}
		FDMXNormalizedAttributeValueMap Values;
		Values.Map.Add(FDMXAttributeName(Fixture->PanAttribute),Pan);
		Values.Map.Add(FDMXAttributeName(Fixture->TiltAttribute),Tilt);
		Fixture->ApplyAttributeValues(Values,true);
		Message=bStopped ? TEXT("Aimed. Pan and tilt effects stopped.") : TEXT("Aimed at the selected point.");
		return true;
	}
	if (Fixture && !bRotateMount && Fixture->HasFixedFloorAim())
	{
		BeforeState=Fixture->CaptureTSAVState();
		if (!Fixture->AimFloorBeam(Target))
		{
			Message=TEXT("Choose a point farther from the fixture.");
			return false;
		}
		Message=TEXT("Aimed the uplight with its base flat on the floor.");
		return true;
	}
	USceneComponent* Source=Fixture ? static_cast<USceneComponent*>(Fixture->GetBeamLightComponent()) : static_cast<USceneComponent*>(Basic->GetLamp());
	if (!Source) return false;
	const FVector Origin=Actor->GetActorLocation(), Offset=Source->GetComponentLocation()-Origin;
	const FVector Forward=Source->GetForwardVector();
	FQuat Delta=FQuat::Identity;
	for (int32 I=0; I<16; ++I)
	{
		const FVector Desired=(Target-Origin-Delta.RotateVector(Offset)).GetSafeNormal();
		if (Desired.IsNearlyZero()) break;
		Delta=(FQuat::FindBetweenNormals(Delta.RotateVector(Forward),Desired)*Delta).GetNormalized();
	}
	if (FVector::DotProduct(Delta.RotateVector(Forward),(Target-Origin-Delta.RotateVector(Offset)).GetSafeNormal())<.99999)
	{
		Message=TEXT("Choose a point farther from the fixture.");
		return false;
	}
	FTransform Pose=Actor->GetActorTransform();
	Pose.SetRotation((Delta*Pose.GetRotation()).GetNormalized());
	Actor->SetActorTransform(Pose,false,nullptr,ETeleportType::TeleportPhysics);
	Message=TEXT("Mount rotated. DMX values unchanged.");
	return true;
}

int32 AimGroup(const TArray<AActor*>& Actors, const FVector& Target, FString& Message, bool bRotateMount)
{
	TArray<FVector> Targets;
	Targets.Init(Target,Actors.Num());
	return AimEach(Actors,Targets,Message,bRotateMount);
}

int32 AimEach(const TArray<AActor*>& Actors, TConstArrayView<FVector> Targets, FString& Message, bool bRotateMount)
{
	if(Actors.Num()!=Targets.Num()) { Message=TEXT("Select the lights and draw the line again.");return 0; }
	TArray<AActor*> Aimed;
	TArray<FString> States;
	TArray<FTransform> Poses;
	UTSAVCommandSubsystem* Commands=nullptr;
	FString Result;
	int32 Stopped=0,Skipped=0;
	for (int32 Index=0; Index<Actors.Num(); ++Index)
	{
		AActor* Actor=Actors[Index];
		if (!IsValid(Actor) || Aimed.Contains(Actor) || (!Actor->IsA<ATSAVDMXFixture>() && !Actor->IsA<ATSAVBasicLight>())) continue;
		auto* Service=Actor->GetGameInstance()?Actor->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>():nullptr;
		if (!Service || (Commands && Service!=Commands)) continue;
		Commands=Service;
		const auto Pose=Actor->GetActorTransform();
		FString State;
		bool bStopped=false;
		if (!ApplyAim(Actor,Targets[Index],Result,bRotateMount,State,bStopped)) {++Skipped;continue;}
		if (bStopped) ++Stopped;
		Aimed.Add(Actor);States.Add(MoveTemp(State));Poses.Add(Pose);
	}
	if (Aimed.Num())
	{
		const FString Label=Aimed.Num()>1?FString::Printf(TEXT("Aim %d lights"),Aimed.Num()):
			FString(States[0].IsEmpty()?TEXT("Rotate light mount"):TEXT("Aim light"));
		Commands->CommitAppliedActorStates(Aimed,States,FText::FromString(Label),Poses);
	}
	if (Aimed.Num()+Skipped>1)
	{
		Message=FString::Printf(TEXT("Aimed %d of %d lights."),Aimed.Num(),Aimed.Num()+Skipped);
		if (Skipped) Message+=TEXT(" Check point sources, locks and head travel.");
		if (Stopped) Message+=TEXT(" Pan and tilt effects stopped on aimed heads.");
	}
	else Message=Result.IsEmpty()?TEXT("Choose a visible, unlocked light."):Result;
	return Aimed.Num();
}

bool Aim(AActor* Actor, const FVector& Target, FString& Message, bool bRotateMount)
{
	return AimGroup({Actor},Target,Message,bRotateMount)>0;
}
}
