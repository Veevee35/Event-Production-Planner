// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVHouseLights.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/GameInstance.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Imports/TSAVModel.h"
#include "Imports/TSAVRoomBounds.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Scene/TSAVEventBuilder.h"

namespace TSAVHouse
{
	static FString ZoneName(int32 Row,int32 Col,int32 Rows,int32 Cols)
	{
		FString Label=Rows==1 ? (Cols==1 ? TEXT("Whole room") : TEXT("")) :
			Row==0 ? TEXT("Front") : Row==Rows-1 ? TEXT("Rear") : Rows==3 ? TEXT("Middle") :
			FString::Printf(TEXT("Row %d"),Row+1);
		if(Cols==1)return Label;
		if(!Label.IsEmpty())Label+=TEXT(" ");
		return Label+(Col==0 ? TEXT("Left") : Col==Cols-1 ? TEXT("Right") :
			Cols==3 ? TEXT("Center") : FString::Printf(TEXT("%d"),Col+1));
	}

	// Count whole 10 ft bays. Equal margins at opposite walls, with a minimum
	// of one central downlight when the room is narrower than one bay.
	static int32 Count(double Length)
	{
		return FMath::Max(1,FMath::FloorToInt((Length+.005)/UTSAVHouseLights::PitchCm));
	}

	static void ReadRoom(UWorld* World,FTransform& Frame,FVector& Size)
	{
		Frame=FTransform::Identity;
		Size=FVector::ZeroVector;
		if(auto* Model=TSAVRoomBounds::Find(World,true))
		{
			Frame=Model->GetInteriorFrame();
			Size=Model->GetSizeCm();
		}
		else for(TActorIterator<ATSAVEventScenery> It(World);It;++It)
		{
			const auto& Piece=It->GetSettings();
			if(Piece.Kind!=ETSAVEventPiece::Room || It->IsActorBeingDestroyed())continue;
			Frame=It->GetActorTransform();
			Size=FVector(Piece.Depth,Piece.Width,Piece.Height)*Frame.GetScale3D().GetAbs();
			break;
		}
		Frame.SetScale3D(FVector::OneVector);
		if(Size.ContainsNaN() || Size.GetMin()<=0 || Frame.ContainsNaN())Size=FVector::ZeroVector;
	}
}

FTSAVHouseSettings::FTSAVHouseSettings()
{
	Resize(Rows,Columns);
}

bool FTSAVHouseSettings::IsValid() const
{
	if(Rows<1 || Rows>8 || Columns<1 || Columns>8 || Zones.Num()!=Rows*Columns ||
		!FMath::IsWithinInclusive(Master,0.f,1.f))return false;
	for(const auto& Z:Zones)
		if(Z.Name.Len()>80 || !FMath::IsWithinInclusive(Z.Level,0.f,1.f) ||
			!FMath::IsWithinInclusive(Z.Kelvin,2200.f,6500.f))return false;
	return true;
}

int32 FTSAVHouseSettings::ZoneAt(int32 Row,int32 Column,FIntPoint Grid) const
{
	// Assign by bay center, including when the divisions are uneven.
	return ((2*Row+1)*Rows/(2*FMath::Max(1,Grid.X)))*Columns+
		(2*Column+1)*Columns/(2*FMath::Max(1,Grid.Y));
}

void FTSAVHouseSettings::Resize(int32 NewRows,int32 NewColumns)
{
	NewRows=FMath::Clamp(NewRows,1,8);
	NewColumns=FMath::Clamp(NewColumns,1,8);
	TArray<FTSAVHouseZone> Next;
	for(int32 R=0;R<NewRows;++R)for(int32 C=0;C<NewColumns;++C)
	{
		auto& Z=Next.AddDefaulted_GetRef();
		const int32 Old=ZoneAt(R,C,FIntPoint(NewRows,NewColumns));
		if(Zones.IsValidIndex(Old))
		{
			Z=Zones[Old];
			if(Z.Name!=TSAVHouse::ZoneName(Old/Columns,Old%Columns,Rows,Columns))continue;
		}
		Z.Name=TSAVHouse::ZoneName(R,C,NewRows,NewColumns);
	}
	Rows=NewRows;
	Columns=NewColumns;
	Zones=MoveTemp(Next);
}

void UTSAVHouseLights::RefreshRoom()
{
	FTransform NewFrame;
	FVector NewSize;
	TSAVHouse::ReadRoom(GetWorld(),NewFrame,NewSize);
	if(NewSize.Equals(Size,.001) && NewFrame.Equals(Frame,.00001))return;
	Size=NewSize;
	Frame=NewFrame;
	Grid=Size.IsZero()?FIntPoint::ZeroValue:FIntPoint(TSAVHouse::Count(Size.X),TSAVHouse::Count(Size.Y));
	if(IsActive() || Rig)Rebuild();
}

void UTSAVHouseLights::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if(auto* Game=InWorld.GetGameInstance())
		if(auto* History=Game->GetSubsystem<UTSAVCommandSubsystem>())
			History->OnHistoryChanged.AddUniqueDynamic(this,&UTSAVHouseLights::SceneChanged);
}

void UTSAVHouseLights::SceneChanged()
{
	// Catch new scene materials on build, load and undo. Avoid walking every
	// mesh on a timer while the operator is playing back a show.
	RefreshRoom();
	if(IsActive())SuppressAmbient();
}

void UTSAVHouseLights::Tick(float DeltaTime)
{
	if(!Settings.bEnabled)return;
	UntilRefresh-=DeltaTime;
	if(UntilRefresh>0)return;
	UntilRefresh=.35f;
	RefreshRoom();
}

TStatId UTSAVHouseLights::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTSAVHouseLights,STATGROUP_Tickables);
}

void UTSAVHouseLights::Deinitialize()
{
	if(auto* Game=GetWorld()->GetGameInstance())
		if(auto* History=Game->GetSubsystem<UTSAVCommandSubsystem>())
			History->OnHistoryChanged.RemoveDynamic(this,&UTSAVHouseLights::SceneChanged);
	ClearGrid();
	RestoreAmbient();
	Super::Deinitialize();
}

void UTSAVHouseLights::BeginEdit()
{
	if(!EditStart)EditStart=Settings;
}

void UTSAVHouseLights::EndEdit()
{
	if(!EditStart)return;
	const auto Previous=EditStart.GetValue();
	EditStart.Reset();
	Record(Previous);
}

void UTSAVHouseLights::Record(const FTSAVHouseSettings& Previous)
{
	if(Settings==Previous)return;
	if(auto* History=GetWorld()->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>())
	{
		History->CommitSetting(FText::FromString(TEXT("House lights")),
			[Weak=TWeakObjectPtr<UTSAVHouseLights>(this),Previous,After=Settings](bool bRedo)
			{
				if(Weak.IsValid())Weak->Restore(bRedo?After:Previous);
			});
	}
}

void UTSAVHouseLights::SetSettings(const FTSAVHouseSettings& Next)
{
	if(!Next.IsValid())return;
	RefreshRoom();
	auto Adjusted=Next;
	if(HasRoom() && (Adjusted.Rows>Grid.X || Adjusted.Columns>Grid.Y))
		Adjusted.Resize(FMath::Min(Grid.X,Adjusted.Rows),FMath::Min(Grid.Y,Adjusted.Columns));
	const auto Previous=Settings;
	Apply(Adjusted);
	if(!EditStart)Record(Previous);
}

bool UTSAVHouseLights::Blackout(bool bBlackout)
{
	auto Next=Settings;
	Next.bBlackout=bBlackout;
	SetSettings(Next);
	return Settings.bBlackout;
}

void UTSAVHouseLights::Restore(const FTSAVHouseSettings& Next)
{
	EditStart.Reset();
	RefreshRoom();
	Apply(Next);
}

bool UTSAVHouseLights::ApplyPlayback(const FTSAVHouseSettings& Next)
{
	if (EditStart || !Next.IsValid()) return false;
	if (Settings!=Next) Apply(Next);
	return true;
}

void UTSAVHouseLights::Apply(const FTSAVHouseSettings& Next)
{
	const bool bLayout=Settings.Rows!=Next.Rows || Settings.Columns!=Next.Columns ||
		Settings.bEnabled!=Next.bEnabled;
	Settings=Next;
	if(bLayout || (IsActive() && (!IsValid(Rig) || Rig->IsActorBeingDestroyed() || Lights.Num()!=Grid.X*Grid.Y)))Rebuild();
	else if(Rig)UpdateLevels();
}

void UTSAVHouseLights::ClearGrid()
{
	if(IsValid(Rig))Rig->Destroy();
	Rig=nullptr;
	Lights.Reset();
	Faces.Reset();
}

void UTSAVHouseLights::Rebuild()
{
	ClearGrid();
	if(!IsActive()){RestoreAmbient();return;}
	UWorld* World=GetWorld();
	FActorSpawnParameters Params;
	Params.ObjectFlags|=RF_Transient;
	Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Rig=World->SpawnActor<AActor>(Params);
	if(!Rig){RestoreAmbient();return;}
	auto* Root=NewObject<USceneComponent>(Rig);
	Root->SetMobility(EComponentMobility::Movable);
	Rig->SetRootComponent(Root);
	Root->SetWorldTransform(Frame);
	Root->RegisterComponent();
	SuppressAmbient();

	auto* Cylinder=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	auto* Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
	auto Batch=[&](FLinearColor Color,float Fill)
	{
		auto* Mesh=NewObject<UInstancedStaticMeshComponent>(Rig);
		Mesh->SetupAttachment(Root);
		Mesh->SetStaticMesh(Cylinder);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetCastShadow(false);
		Mesh->RegisterComponent();
		if(auto* MID=Mesh->CreateDynamicMaterialInstance(0,Surface))
		{
			MID->SetVectorParameterValue(TEXT("Color"),Color);
			MID->SetScalarParameterValue(TEXT("Fill"),Fill);
		}
		return Mesh;
	};
	auto* Trim=Batch(FLinearColor(.14f,.15f,.16f),0);
	TArray<UInstancedStaticMeshComponent*> Lenses;
	for(int32 I=0;I<Settings.Zones.Num();++I)
	{
		auto* Lens=Batch(FLinearColor::White,0);
		Lenses.Add(Lens);
		Faces.Add(Cast<UMaterialInstanceDynamic>(Lens->GetMaterial(0)));
	}

	// Constant pool on the floor keeps zone edges useful at different trims.
	// These are preview sources only. No shadow maps or volumetric fog per can.
	const double H=FMath::Max(1.,Size.Z-3.);
	const float Outer=FMath::RadiansToDegrees(FMath::Atan2(PitchCm*1.23,H));
	const float Inner=FMath::RadiansToDegrees(FMath::Atan2(PitchCm*.32,H));
	for(int32 R=0;R<Grid.X;++R)for(int32 C=0;C<Grid.Y;++C)
	{
		const FVector P(((Grid.X-1)*.5-R)*PitchCm,(C-(Grid.Y-1)*.5)*PitchCm,Size.Z);
		Trim->AddInstance(FTransform(FQuat::Identity,P-FVector(0,0,1),FVector(.26,.26,.02)));
		const int32 Zone=Settings.ZoneAt(R,C,Grid);
		Lenses[Zone]->AddInstance(FTransform(FQuat::Identity,P-FVector(0,0,2.1),FVector(.205,.205,.003)));
		auto* Spot=NewObject<USpotLightComponent>(Rig);
		Spot->SetupAttachment(Root);
		Spot->SetMobility(EComponentMobility::Movable);
		Spot->SetRelativeLocationAndRotation(P-FVector(0,0,3),FRotator(-90,0,0));
		Spot->SetCastShadows(false);
		// These are small unshadowed downlights. Keep them on the deterministic
		// local-light path so a fader move has no sampled lighting history.
		Spot->bAllowMegaLights=false;
		Spot->SetVolumetricScatteringIntensity(0);
		Spot->SetIndirectLightingIntensity(0);
		Spot->SetUseInverseSquaredFalloff(true);
		Spot->SetIntensityUnits(ELightUnits::Candelas);
		Spot->SetOuterConeAngle(Outer);
		Spot->SetInnerConeAngle(Inner);
		Spot->SetAttenuationRadius(FMath::Sqrt(H*H+FMath::Square(PitchCm*1.23))*1.65);
		Spot->SetSourceRadius(9.f);
		Lights.Add(Spot);
	}
	// Register the initial level, including zones that start at zero. Avoid
	// submitting a full grid at the engine default intensity for the first frame.
	UpdateLevels();
	for(auto& Light:Lights)Light->RegisterComponent();
}

void UTSAVHouseLights::UpdateLevels()
{
	// Evaluate the dimmer chain once per zone and drive both render paths
	// from the same value. A dimmer edit never rebuilds the fixture array.
	const float Peak=180.f*FMath::Square(float(Size.Z-3.)*.01f);
	struct FOutput {FLinearColor White;float Intensity;};
	TArray<FOutput,TInlineAllocator<64>> Outputs;
	for(int32 I=0;I<Settings.Zones.Num();++I)
	{
		const auto& Zone=Settings.Zones[I];
		const FLinearColor White=FLinearColor::MakeFromColorTemperature(Zone.Kelvin);
		const float Level=Settings.Output(I);
		Outputs.Add(FOutput{White,Peak*Level});
		if(Faces[I])
		{
			// The old 360x lens clipped to white through nearly the entire
			// fader throw at the planner's -5 EV preview exposure.
			Faces[I]->SetVectorParameterValue(TEXT("Color"),White*Level);
			Faces[I]->SetScalarParameterValue(TEXT("Fill"),42.f);
		}
	}
	for(int32 I=0;I<Lights.Num();++I)
	{
		const auto& Output=Outputs[Settings.ZoneAt(I/Grid.Y,I%Grid.Y,Grid)];
		auto* Spot=Lights[I].Get();
		Spot->SetLightColor(Output.White);
		Spot->SetIntensity(Output.Intensity);
		Spot->SetVisibility(Output.Intensity>0);
	}
}

void UTSAVHouseLights::SuppressAmbient()
{
	// Preserve exact visibility, including a pre-existing house dim or blackout.
	auto Hide=[this](ULightComponentBase* Light)
	{
		if(!Light)return;
		if(!Ambient.Contains(Light))Ambient.Add(Light,Light->IsVisible());
		if(Light->IsVisible())Light->SetVisibility(false);
	};
	for(TActorIterator<ADirectionalLight> It(GetWorld());It;++It)
		if(It->ActorHasTag(TEXT("TSAVHouseKey")) || It->ActorHasTag(TEXT("TSAVHouseFill")))Hide(It->GetLightComponent());
	for(TActorIterator<ASkyLight> It(GetWorld());It;++It)Hide(It->GetLightComponent());

	// Many scenery finishes have a self-lit detail floor. Remove that floor
	// for the duration of the preview, including material swaps during edits.
	// Video, projected media and theatrical emitters have their own shaders.
	for(auto It=Fills.CreateIterator();It;++It)
		if(!It.Key().IsValid())It.RemoveCurrent();
	for(TActorIterator<AActor> It(GetWorld());It;++It)
	{
		if(*It==Rig || It->IsActorBeingDestroyed())continue;
		TInlineComponentArray<UMeshComponent*> Meshes(*It);
		for(auto* Mesh:Meshes)for(int32 I=0;I<Mesh->GetNumMaterials();++I)
		{
			auto* MID=Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(I));
			if(!MID || Fills.Contains(MID) || !MID->Parent || MID->Parent->GetFName()!=TEXT("M_TSAVScenery"))continue;
			float Fill=0;
			if(MID->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Fill")),Fill) && Fill>0)
			{
				Fills.Add(MID,Fill);
				MID->SetScalarParameterValue(TEXT("Fill"),0);
			}
		}
	}
}

void UTSAVHouseLights::RestoreAmbient()
{
	for(const auto& Pair:Ambient)if(Pair.Key.IsValid())Pair.Key->SetVisibility(Pair.Value);
	for(const auto& Pair:Fills)if(Pair.Key.IsValid())Pair.Key->SetScalarParameterValue(TEXT("Fill"),Pair.Value);
	Ambient.Reset();
	Fills.Reset();
}

#if !UE_BUILD_SHIPPING
bool UTSAVHouseLights::Check(FString& Error)
{
	auto Fail=[&Error](const TCHAR* Why){Error=Why;return false;};
	RefreshRoom();
	if(Settings.bEnabled || Rig || !HasRoom())return Fail(TEXT("House default or venue"));
	auto* History=GetWorld()->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	FTSAVHouseSettings Scene;
	Scene.bEnabled=true;
	Scene.Resize(3,2);
	Scene.Zones[1].Name=TEXT("Presenter");
	Scene.Zones[1].Level=0;
	Scene.Zones[2].Kelvin=5100;
	SetSettings(Scene);
	if(!Rig || Lights.Num()!=Grid.X*Grid.Y || Grid.X<3 || Grid.Y<2 || Ambient.IsEmpty())
		return Fail(TEXT("Missing room lights or ambient control"));
	const auto Original=Ambient;
	FVector Center=FVector::ZeroVector;
	for(int32 I=0;I<Lights.Num();++I)
	{
		const auto* Light=Lights[I].Get();
		const FVector P=Frame.InverseTransformPosition(Light->GetComponentLocation());
		Center+=P;
		const int32 Zone=Scene.ZoneAt(I/Grid.Y,I%Grid.Y,Grid);
		if(!FMath::IsNearlyEqual(P.Z,Size.Z-3.,.01) || Light->IsVisible()!=(Zone!=1) ||
			Light->GetForwardVector().Dot(Frame.GetUnitAxis(EAxis::Z))>-.99999 ||
			(I%Grid.Y && !FMath::IsNearlyEqual(FVector::Distance(Light->GetComponentLocation(),Lights[I-1]->GetComponentLocation()),304.8,.01)) ||
			(I>=Grid.Y && !FMath::IsNearlyEqual(FVector::Distance(Light->GetComponentLocation(),Lights[I-Grid.Y]->GetComponentLocation()),304.8,.01)))
			return Fail(TEXT("Ceiling position, spacing, zone level or aim"));
	}
	if(Center.Size2D()>.01)return Fail(TEXT("House grid centering"));
	for(const auto& Pair:Ambient)if(Pair.Key.IsValid() && Pair.Key->IsVisible())return Fail(TEXT("House ambient suppression"));
	const auto* First=Lights[0].Get();
	const float Full=First->Intensity;
	auto CheckLevel=[&](int32 Zone,float Expected)
	{
		FLinearColor Face;
		if(!Faces[Zone] || !Faces[Zone]->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Color")),Face) ||
			!Face.Equals(FLinearColor::MakeFromColorTemperature(Settings.Zones[Zone].Kelvin)*Expected,.0001f))return false;
		int32 Count=0;
		for(int32 I=0;I<Lights.Num();++I)
		{
			if(Settings.ZoneAt(I/Grid.Y,I%Grid.Y,Grid)!=Zone)continue;
			++Count;
			if(!Lights[I]->IsRegistered() || Lights[I]->IsVisible()!=(Expected>0) ||
				!FMath::IsNearlyEqual(Lights[I]->Intensity/Full,Expected,.0001f))return false;
		}
		return Count>0;
	};
	if(Full<=0 || !CheckLevel(0,1) || !CheckLevel(1,0))return Fail(TEXT("House initial output"));
	BeginEdit();
	Scene.Master=.5f;SetSettings(Scene);
	if(!CheckLevel(0,.5f) || !CheckLevel(1,0))return Fail(TEXT("House live master response"));
	Scene.Master=.37f;SetSettings(Scene);
	EndEdit();
	if(!History->Undo() || Settings.Master!=1 || !CheckLevel(0,1) || !History->Redo() ||
		Settings.Master!=.37f || !CheckLevel(0,.37f) || Lights[0]!=First)
		return Fail(TEXT("House dimmer gesture history"));
	Scene.Zones[1].Level=.5f;
	Scene.Zones[2].Level=.25f;
	SetSettings(Scene);
	if(!CheckLevel(0,.37f) || !CheckLevel(1,.185f) || !CheckLevel(2,.0925f))
		return Fail(TEXT("House zone dimming, isolation or restore from zero"));
	Scene.Master=0;
	SetSettings(Scene);
	if(!CheckLevel(0,0) || !CheckLevel(1,0))return Fail(TEXT("House master at zero"));
	Scene.Master=.37f;
	SetSettings(Scene);
	Blackout(true);
	for(const auto& Light:Lights)if(Light->IsVisible() || Light->Intensity>0)return Fail(TEXT("House blackout"));
	Blackout(false);
	if(Settings!=Scene || !First->IsVisible() || !CheckLevel(0,.37f) || !CheckLevel(1,.185f))
		return Fail(TEXT("House restore from blackout"));
	auto Off=Scene;
	Off.bEnabled=false;
	SetSettings(Off);
	if(Rig || !Ambient.IsEmpty() || !Fills.IsEmpty())return Fail(TEXT("House off cleanup"));
	for(const auto& Pair:Original)if(Pair.Key.IsValid() && Pair.Key->IsVisible()!=Pair.Value)return Fail(TEXT("Restore environment"));
	if(!History->Undo() || !IsActive())return Fail(TEXT("Undo house off"));
	return true;
}
#endif
