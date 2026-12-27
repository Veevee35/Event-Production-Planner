// Copyright TSAV. All Rights Reserved.
#include "Scene/TSAVEventBuilder.h"
#include "TSAVEventEdit.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVBackdropWall.h"
#include "Imports/TSAVRoomBounds.h"
#include "Rigging/TSAVCeilingChains.h"
#include "Core/TSAVUnits.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "TSAVScenerySurface.h"
#include "TSAVCrowdGeometry.h"
#include "TSAVFurniture.h"
#include "Scene/TSAVFurnitureCatalog.h"
#include "Audio/TSAVAudio.h"
#include "Cable/TSAVCableSubsystem.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonSerializer.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/ScopeExit.h"
#include "Scene/TSAVSceneGenerator.h"
#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "UObject/ConstructorHelpers.h"
#include "Video/TSAVCameraActor.h"
#include "Video/TSAVConfidenceMonitor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVEventBuilder)

float FTSAVEventAudio::EffectiveTiltDeg() const
{
	const auto* Model=ActivePick() ? FTSAVAudioCatalog::Find(Main) : nullptr;
	return Model ? FTSAVAudioCatalog::PickTiltDeg(*Model,MainPerSide,SplayDeg,JointAnglesDeg,ActivePick()) : float(TiltDeg);
}

namespace TSAVEvent
{
	static FVector MainFootprint(const FTSAVAudioModel& Main,const FTSAVEventAudio& A)
	{
		const FVector Size=FTSAVAudioCatalog::SizeCm(Main,A.MainPerSide,A.SplayDeg,A.bFlown,A.EffectiveTiltDeg(),A.JointAnglesDeg);
		const double Yaw=FMath::DegreesToRadians(double(A.ToeInDeg));
		const double S=FMath::Abs(FMath::Sin(Yaw)), C=FMath::Abs(FMath::Cos(Yaw));
		// Ground stacks are centered. A curved hang pivots at box one, so
		// allow its full reach on either side of the vertical suspension line.
		const double Depth=A.bFlown ? 2*Size.X : Size.X;
		return FVector(C*Depth+S*Size.Y,C*Size.Y+S*Depth,Size.Z);
	}

	static FVector FillSize(const FTSAVEventAudio& A)
	{
		return FTSAVAudioCatalog::SizeCm(*FTSAVAudioCatalog::Find(A.Fill),1,0,false,0,{},A.bRotateFills);
	}

	// Nominal preview spacing in cm, not an occupancy or rigging calculation.
	constexpr float SeatPitch = 56;
	constexpr float RowPitch = 95;
	constexpr float TablePitch = 335;
	constexpr float StandingPitch = 70;
	constexpr float Aisle = 180;
	constexpr float CrossAisle = 120;
	constexpr int32 RowsPerBank = 12;
	constexpr float UpstageClearance = 130;
	constexpr float FrontClearance = 285;
	constexpr int32 CompactThreshold = 1500;
	constexpr float DeckUnit = 121.92f;
	using EPiece = ETSAVEventPiece;
	struct FFormat
	{
		const TCHAR* Name;
		EPiece Kind;
		float CenterAisle;
	};
	static constexpr FFormat Formats[][FTSAVEventBuilder::FormatCount] = {
		{{TEXT("Theater"), EPiece::Seats, Aisle}, {TEXT("Classroom"), EPiece::Classroom, Aisle}, {TEXT("Chevron"), EPiece::Chevron, 215}},
		{{TEXT("Standing"), EPiece::Audience, Aisle}, {TEXT("Reserved seats"), EPiece::Seats, Aisle}, {TEXT("Fan seating"), EPiece::Chevron, 270}},
		{{TEXT("Processional"), EPiece::Seats, 305}, {TEXT("Angled rows"), EPiece::Chevron, 305}, {TEXT("Fellowship"), EPiece::Rounds, 275}},
		{{TEXT("Rounds of 8"), EPiece::Rounds, 130}, {TEXT("Cabaret of 6"), EPiece::Cabaret, 190}, {TEXT("Family tables"), EPiece::Communal, 165}}
	};

	// Width across the audience and depth from front to back, including circulation space.
	static FVector2f Pitch(EPiece Kind)
	{
		switch (Kind)
		{
		case EPiece::Audience: return {StandingPitch,StandingPitch};
		case EPiece::Chevron: return {76,108};
		case EPiece::Classroom: return {83,145};
		case EPiece::Cabaret: case EPiece::Rounds: return {TablePitch,TablePitch};
		case EPiece::Communal: return {320,285};
		default: return {SeatPitch,RowPitch};
		}
	}
	constexpr float RearClearance = 455;

	static bool Fail(FString& Message, const FString& Error)
	{
		Message = Error;
		return false;
	}

	using TSAVScenery::Tint;
}

ATSAVEventScenery::ATSAVEventScenery()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("Scene identity"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	Dark = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Cases"));
	Fabric = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Accent"));
	Trim = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Trim"));
	Metal = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Supports"));
	Rounds = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rounds"));
	Upholstery = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Seat cushions"));
	Black = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Velour"));
	Linen = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Tablecloth"));
	Skin = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Heads"));
	Clothing = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Jackets"));
	AccentClothing = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Shirts"));
	Hair = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Hair"));
	Glass = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Monitors"));
	Lamps = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Indicators"));
	for (auto* Mesh : { Dark.Get(), Fabric.Get(), Trim.Get(), Metal.Get(), Rounds.Get(), Upholstery.Get(), Black.Get(),
		Linen.Get(), Skin.Get(), Clothing.Get(), AccentClothing.Get(), Hair.Get(), Glass.Get(), Lamps.Get() })
	{
		Mesh->SetupAttachment(RootComponent);
		Mesh->SetMobility(EComponentMobility::Movable);
		const bool bRound = Mesh == Metal.Get() || Mesh == Rounds.Get() || Mesh == Linen.Get() || Mesh == Upholstery.Get();
		const bool bBody = Mesh == Skin.Get() || Mesh == Clothing.Get() || Mesh == AccentClothing.Get() || Mesh == Hair.Get();
		Mesh->SetStaticMesh(bRound ? Cylinder.Object : bBody ? Sphere.Object : Cube.Object);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		const bool bDetail = Mesh == Hair.Get() || Mesh == Skin.Get() || Mesh == Lamps.Get() || Mesh == Glass.Get() || Mesh == Metal.Get();
		Mesh->SetCollisionEnabled(bDetail ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
		if (bDetail) Mesh->SetCastShadow(false);
		Mesh->SetCanEverAffectNavigation(false);
	}
}

int32 FTSAVFOHStage::Treads() const
{
	// The platform is the final rise. Manual tread counts match the main stage editor.
	return StairSteps ? StairSteps : FMath::Clamp(FMath::RoundToInt(Height/16.5f)-1,1,20);
}

float FTSAVFOHStage::SideReach(bool bLeft) const
{
	return bEnabled && (StairPlacement==3 || StairPlacement==(bLeft?1:2)) ? Treads()*FTSAVStagePlan::TreadCm : 0.f;
}

float FTSAVFOHStage::RearReach() const
{
	return bEnabled && StairPlacement==4 ? Treads()*FTSAVStagePlan::TreadCm : 0.f;
}

float FTSAVFOHStage::ExtraDepth() const
{
	if (!bEnabled) return 0;
	// Match the side aisle behind rear stairs. A plain deck keeps its original wall clearance.
	return FMath::Max(0.f,Depth-FrontX+RearReach()+(RearReach()>0.f?120.f:36.f)-170.f);
}

FTSAVStageSpec FTSAVFOHStage::StageSpec() const
{
	FTSAVStageSpec Spec;
	Spec.Width=Width;
	Spec.Depth=Depth;
	Spec.Height=Height;
	Spec.StairCount=0;
	if (bEnabled && StairPlacement)
	{
		Spec.StairCount=StairPlacement==3 ? 2 : 1;
		Spec.Steps=Treads();
		Spec.StairWidth=StairWidth;
		Spec.bRails=bStairRails;
		// Local -X points behind the operators, the "front" edge of a stage plan.
		Spec.EdgeA=StairPlacement==4 ? 0 : StairPlacement==2 ? 2 : 1;
		Spec.EdgeB=2;
		Spec.PercentA=StairPlacement==4 ? 50.f : 10.f;
		Spec.PercentB=10.f;
	}
	Spec.bFront=Spec.bLeft=Spec.bRight=Spec.bBack=bSkirt;
	return Spec;
}

bool FTSAVFOHStage::Plan(FTSAVStagePlan& Out, FString& Error) const
{
	if (TableCount<1 || TableCount>MaxTables || !FMath::IsFinite(LegacyTableWidth) || LegacyTableWidth<0 ||
		(LegacyTableWidth>0 && (TableCount!=1 || LegacyTableWidth>100000)))
	{
		Error=FString::Printf(TEXT("FOH  |  Enter a table count from 1 to %d."),MaxTables);
		return false;
	}
	if (!bEnabled) { Out={}; return true; }
	if (!FMath::IsFinite(Width) || !FMath::IsFinite(Depth) || !FMath::IsFinite(Height) ||
		Width+.01f<TableSpan() || Width>10000 || Depth<195 || Depth>10000 || Height<10 || Height>500)
	{
		Error=FString::Printf(TEXT("FOH  |  The desk needs at least %s x %s of deck. Enter a height from %s to %s."),
			*TSAVUnits::Length(TableSpan(),2),*TSAVUnits::Length(195),*TSAVUnits::Length(10),*TSAVUnits::Length(500));
		return false;
	}
	if (StairPlacement<0 || StairPlacement>4 || StairSteps<0 || StairSteps>20 ||
		!FMath::IsFinite(StairWidth) || (StairPlacement && (StairWidth<50 || StairWidth>500)))
	{
		Error=FString::Printf(TEXT("FOH  |  Choose 1 to 20 steps or Auto and a stair width of %s to %s."),
			*TSAVUnits::Length(50),*TSAVUnits::Length(500));
		return false;
	}
	if (Out.Build(StageSpec(),Error,TSAVUnits::Feet())) return true;
	Error=TEXT("FOH  |  ")+Error;
	return false;
}

TArray<FTSAVStageItem> ATSAVEventScenery::GetFOHItems() const
{
	FTSAVStagePlan Deck;
	FString Error;
	FOH.Plan(Deck,Error);
	return MoveTemp(Deck.Items);
}

FString ATSAVEventScenery::CaptureTSAVState() const
{
	FString Json;
	if (Piece.Kind!=ETSAVEventPiece::ControlDesk)
		FJsonObjectConverter::UStructToJsonObjectString(Piece, Json);
	else
	{
		// Optional extension keeps strict legacy scenery deserialization intact.
		auto Object=FJsonObjectConverter::UStructToJsonObject(Piece);
		if (Object)
		{
			Object->SetObjectField(TEXT("riser"),FJsonObjectConverter::UStructToJsonObject(FOH));
			FJsonSerializer::Serialize(Object.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));
		}
	}
	return Json;
}

bool ATSAVEventScenery::RestoreTSAVState(const FString& State)
{
	FTSAVEventPieceSettings Settings;
	FTSAVFOHStage Riser;
	TSharedPtr<FJsonObject> Object;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State),Object) || !Object) return false;
	bool bOldDesk=true;
	if (Object->HasField(TEXT("riser")))
	{
		const TSharedPtr<FJsonObject>* Nested=nullptr;
		if (!Object->TryGetObjectField(TEXT("riser"),Nested) || !Nested || !Nested->IsValid()) return false;
		bOldDesk=!(*Nested)->HasField(TEXT("tableCount"));
		if (bOldDesk)
		{
			(*Nested)->SetNumberField(TEXT("tableCount"),1);
			(*Nested)->SetNumberField(TEXT("legacyTableWidth"),0);
		}
		// Pre-stair projects retain their original footprint and inventory.
		if (!(*Nested)->HasField(TEXT("stairPlacement")))
		{
			(*Nested)->SetNumberField(TEXT("stairPlacement"),0);
			(*Nested)->SetNumberField(TEXT("stairWidth"),Riser.StairWidth);
			(*Nested)->SetNumberField(TEXT("stairSteps"),Riser.StairSteps);
			(*Nested)->SetBoolField(TEXT("bStairRails"),Riser.bStairRails);
		}
		if (!FJsonObjectConverter::JsonObjectToUStruct(Nested->ToSharedRef(),&Riser,0,0,true)) return false;
		Object->RemoveField(TEXT("riser"));
	}
	// Partial migration only. All preexisting scenery fields stay strict on old shows.
	if (!Object->HasField(TEXT("bWashWalls"))) Object->SetBoolField(TEXT("bWashWalls"),false);
	if (!Object->HasField(TEXT("bConcertRoom"))) Object->SetBoolField(TEXT("bConcertRoom"),false);
	if (!Object->HasField(TEXT("contacts"))) Object->SetArrayField(TEXT("contacts"),TArray<TSharedPtr<FJsonValue>>{});
	if (!Object->HasField(TEXT("furnitureType"))) Object->SetStringField(TEXT("furnitureType"),TEXT("Chair"));
	if (!Object->HasField(TEXT("cameraParts"))) Object->SetArrayField(TEXT("cameraParts"),TArray<TSharedPtr<FJsonValue>>{});
	if (!FJsonObjectConverter::JsonObjectToUStruct(Object.ToSharedRef(),&Settings,0,0,true)) return false;
	if (bOldDesk && Settings.Kind==ETSAVEventPiece::ControlDesk)
		Riser.LegacyTableWidth=Settings.Width>100.f ? Settings.Width : 180.f;
	return Configure(Settings,Riser);
}

void ATSAVEventScenery::UpdateWashShadows(bool bActive)
{
	if (GIsEditor || !FApp::CanEverRender() || bWashShadowBudget==bActive) return;
	// Concert and perimeter rigs can overflow directional VSM marking on
	// camera cuts. Use the High preset's directional bias for these rooms
	// only. Local beams and explicit user settings retain their resolution.
	auto* Bias=IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"));
	if(!Bias) return;
	const FName Tag(TEXT("TSAVPerimeterWash"));
	if (bActive)
	{
		if (Bias->GetFloat()>=0.f || (Bias->GetFlags() & ECVF_SetByMask)>ECVF_SetByScalability) return;
		Bias->Set(0.f,ECVF_SetByScalability,Tag);
	}
	else Bias->Unset(ECVF_SetByScalability,Tag);
	bWashShadowBudget=bActive;
}

void ATSAVEventScenery::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UpdateWashShadows(false);
	Super::EndPlay(EndPlayReason);
}

bool ATSAVEventScenery::Configure(const FTSAVEventPieceSettings& Settings, const FTSAVFOHStage& NewFOH)
{
	using namespace TSAVEvent;
	// Version 1 retains the original detail for saved projects. Version 2 marks
	// reduced-detail audience sections, so all banks use the same detail on reload.
	if ((Settings.Version != 1 && Settings.Version != 2) || static_cast<uint8>(Settings.Kind) > static_cast<uint8>(ETSAVEventPiece::CustomFurniture)
		|| Settings.Count < 1 || Settings.Count > 1500 || Settings.Columns < 1 || Settings.Columns > 1000
		|| Settings.CameraParts.Num()>(Settings.Kind==ETSAVEventPiece::CameraRiser ? 4 : 0))
		return false;
	if (Settings.Kind==EPiece::CustomFurniture)
	{
		if (!TSAVFurnish::Valid(Settings)) return false;
	}
	else if (!Settings.Contacts.IsEmpty()) return false;
	FTSAVStagePlan RiserPlan;
	FString RiserError;
	if ((NewFOH.bEnabled && Settings.Kind!=EPiece::ControlDesk) || !NewFOH.Plan(RiserPlan,RiserError)) return false;
	for (float D : { Settings.Width, Settings.Depth, Settings.Height })
		if (!FMath::IsFinite(D) || D < 1 || D > 100000) return false;
	for (auto* Mesh : { Dark.Get(), Fabric.Get(), Trim.Get(), Metal.Get(), Rounds.Get(), Upholstery.Get(), Black.Get(),
		Linen.Get(), Skin.Get(), Clothing.Get(), AccentClothing.Get(), Hair.Get(), Glass.Get(), Lamps.Get() })
	{
		if (!Mesh->GetStaticMesh()) return false;
		Mesh->ClearInstances();
	}
	// The command subsystem captures equipment resting on the worktop or riser.
	// Geometry restoration alone must not move any other actor on file load.
	Piece = Settings;
	FOH=NewFOH;
	if (Piece.Kind==EPiece::ControlDesk && !FOH.LegacyTableWidth) Piece.Width=FOH.TableSpan();
	const bool bRoom = Piece.Kind == ETSAVEventPiece::Room;
	const bool bCompact = Piece.Version == 2;
	const bool bOutside = Piece.Kind == EPiece::Outdoor;
	for (UStaticMeshComponent* Wall : WashWalls) if (Wall) Wall->DestroyComponent();
	WashWalls.Reset();
	UpdateWashShadows(bRoom && (Piece.bWashWalls || Piece.bConcertRoom));
	if (bRoom && Piece.bWashWalls)
	{
		// Only the interior receives the wash. The reverse faces are culled, keeping
		// the cutaway view and room picking unobstructed from outside the venue.
		auto* Plane=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane"));
		if (!Plane) return false;
		auto Face=[&](FVector At, FRotator Angle, FVector Size)
		{
			auto* Wall=NewObject<UStaticMeshComponent>(this);
			WashWalls.Add(Wall);
			Wall->SetupAttachment(RootComponent);
			Wall->SetMobility(EComponentMobility::Movable);
			Wall->SetStaticMesh(Plane);
			Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Wall->SetCastShadow(false);
			Wall->SetRelativeTransform(FTransform(Angle,At,Size*.01));
			if (auto* Material=Wall->CreateDynamicMaterialInstance(0))
				Material->SetVectorParameterValue(TEXT("Color"),FLinearColor(.13f,.14f,.17f));
			Wall->RegisterComponent();
		};
		for (int32 Side : {-1,1}) Face(FVector(0,Side*Piece.Width*.5,Piece.Height*.5),
			FRotator(0,0,-90*Side),FVector(Piece.Depth,Piece.Height,100));
		Face(FVector(-Piece.Depth*.5,0,Piece.Height*.5),FRotator(-90,0,0),FVector(Piece.Height,Piece.Width,100));
	}
	if (OutdoorAir)
	{
		OutdoorAir->DestroyComponent();
		OutdoorAir=nullptr;
	}
	if (bOutside && GetWorld())
	{
		// A distant sky without a huge mesh that would affect framing, picking and room extents.
		OutdoorAir=NewObject<UExponentialHeightFogComponent>(this);
		OutdoorAir->SetMobility(EComponentMobility::Movable);
		OutdoorAir->SetupAttachment(RootComponent);
		OutdoorAir->FogInscatteringLuminance=FLinearColor(1.8f,3.1f,5.5f);
		OutdoorAir->SetFogDensity(.072f);
		OutdoorAir->SetFogHeightFalloff(.125f);
		OutdoorAir->SetStartDistance(FMath::Max(2600.f,FMath::Max(Piece.Depth,Piece.Width)*1.3f));
		OutdoorAir->RegisterComponent();
	}
	const bool bGuests=Piece.Kind==EPiece::Seats || Piece.Kind==EPiece::Chevron || Piece.Kind==EPiece::Audience ||
		FTSAVEventBuilder::SeatsPerTable(Piece.Kind)>0;
	if (bCompact)
	{
		// Coarse sections keep one selectable surface per guest. Avoid per-limb
		// collision bodies, shadows, and high-poly spheres at arena scale.
		for (auto* Mesh : { Dark.Get(), Fabric.Get(), Trim.Get(), Metal.Get(), Rounds.Get(), Upholstery.Get(), Black.Get(),
			Linen.Get(), Skin.Get(), Clothing.Get(), AccentClothing.Get(), Hair.Get() })
		{
			Mesh->SetCastShadow(false);
			if (Mesh != Black.Get() && (Piece.Kind != EPiece::Audience || (Mesh != Clothing.Get() && Mesh != AccentClothing.Get())))
				Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		// Cooked command-line validation has no render resources. Its collision
		// proxies still need the same units, guest count and envelope.
		if (!FApp::CanEverRender())
		{
			Clothing->SetStaticMesh(Dark->GetStaticMesh());
			AccentClothing->SetStaticMesh(Dark->GetStaticMesh());
		}
		else
		{
			using namespace TSAVCrowd;
			auto* Body=Shape(EShape::Body);
			if(!Body || !Shape(EShape::Face) || !Shape(EShape::Hair) || !Shape(EShape::Legs))return false;
			Clothing->SetStaticMesh(Body); AccentClothing->SetStaticMesh(Body);
			Upholstery->SetStaticMesh(Dark->GetStaticMesh());
			Skin->SetStaticMesh(Shape(EShape::Face));
			Hair->SetStaticMesh(Shape(EShape::Hair));
			if(Piece.Kind==EPiece::Audience)
			{
				Black->SetStaticMesh(Shape(EShape::Legs));
				Black->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Glass->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				Lamps->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			}
		}
	}
	const bool bSound = Piece.Kind == ETSAVEventPiece::SoundStack;
	Tint(Dark, bOutside ? FColor(59,88,66) : bRoom ? FColor(65, 74, 89) : FColor(39, 46, 58));
	Tint(Fabric, Piece.Accent, Piece.Kind == ETSAVEventPiece::Backdrop ? 19.f : 2.f);
	Tint(Trim, bSound ? FColor(64, 72, 82) : FColor(181, 190, 199));
	Tint(Metal, FColor(94, 101, 109));
	Tint(Rounds, bSound ? FColor(17, 20, 23) : FColor(216, 212, 198));
	Tint(Upholstery, FColor(38, 57, 77));
	Tint(Black, bOutside ? FColor(52,81,60) : bRoom ? FColor(55,63,75) : FColor(16,20,27));
	Tint(Linen, Piece.Kind == ETSAVEventPiece::Rounds ? FColor(127,132,146) : FColor(49,61,72));
	Tint(Skin, FColor(187,133,104), .32f);
	Tint(Clothing, FColor(44,62,86), .42f);
	Tint(AccentClothing, FColor(135,68,72), .4f);
	Tint(Hair, FColor(50,36,35), .32f);
	// Reuse two passive instance batches on audience sections for extra wardrobe colors.
	// Large crowds keep their selectable torsos in the collidable clothing batches.
	const bool bWardrobe=bGuests;
	Glass->SetStaticMesh(bWardrobe?Clothing->GetStaticMesh():Dark->GetStaticMesh());
	Lamps->SetStaticMesh(bWardrobe?Clothing->GetStaticMesh():Dark->GetStaticMesh());
	Tint(Glass, bWardrobe ? FColor(51,100,95) : FColor(31,112,141), bWardrobe?.4f:2.5f);
	Tint(Lamps, bWardrobe ? FColor(156,143,124) : FColor(75,213,194), bWardrobe?.4f:4.f);

	TMap<UInstancedStaticMeshComponent*, TArray<FTransform>> Batches;
	FVector WorktopOffset=FVector::ZeroVector;
	auto Part = [&](UInstancedStaticMeshComponent* Mesh, FVector Center, FVector Size, FRotator Angle = FRotator::ZeroRotator)
	{
		Batches.FindOrAdd(Mesh).Emplace(Angle,Center+WorktopOffset,Size*.01);
	};
	auto Rod = [&](FVector Start, FVector End, float Diameter)
	{
		const FVector Delta = End - Start;
		const FQuat Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Delta.GetSafeNormal());
		Batches.FindOrAdd(Metal.Get()).Emplace(Rotation,(Start+End)*.5+WorktopOffset,FVector(Diameter,Diameter,Delta.Size())*.01);
	};
	// Lower-detail sightline figures use actual seat and shoulder heights. Positions and
	// variations are deterministic so opening a project does not change its sightlines.
	FRandomStream People(401 + FMath::RoundToInt(GetActorLocation().Y));
	auto Guest = [&](FVector Center, float Yaw, bool bStanding)
	{
		const FRotator Facing(0, Yaw + People.FRandRange(-5,5), 0);
		const double Height = People.FRandRange(.945f,1.07f);
		const double Waist = bStanding ? 91 * Height : 53;
		auto P = [&](double X, double Y, double Z){ return Center + Facing.RotateVector(FVector(X,Y,Z)); };
		const float Pick=People.FRand();
		auto* Jacket = Pick < .18f ? AccentClothing.Get() : bWardrobe && Pick<.38f ? Glass.Get() :
			bWardrobe && Pick<.56f ? Lamps.Get() : Clothing.Get();
		const double Shoulder = Waist + Height * 47;
		const double Crown = Shoulder + 31;
		const double Lean = People.FRandRange(-4, 4);
		if (bCompact)
		{
			if(!FApp::CanEverRender())
			{
				Part(Jacket,P(0,0,(Waist+Shoulder)*.5),FVector(24,42,Shoulder-Waist+12),Facing);
				Part(Skin,P(Lean,0,Crown-13),FVector(21,18,26),Facing);
				if(bStanding) Part(Black,P(0,0,Waist*.5),FVector(19,29,Waist),Facing);
				return;
			}
			const float Build=People.FRandRange(.86f,1.04f);
			const FRotator Gaze(0,Facing.Yaw+People.FRandRange(-20,20),0);
			const auto Head=P(Lean*.7,0,Crown-22);
			Part(Jacket,P(0,0,Waist),FVector(100*Build,100*Build,100*Height),Facing);
			Part(Skin,Head,FVector(100,100,100),Gaze);
			if (People.FRand()>.09f)Part(Hair,Head,FVector(100,100,People.FRandRange(95.f,109.f)),Gaze);
			if (bStanding) Part(Black,Center,FVector(100,100*Build,100*Height),Facing);
			return;
		}
		Part(Jacket, P(0,0,Waist+23*Height), FVector(26,40,63*Height), Facing);
		Part(Jacket, P(0,0,Shoulder-3), FVector(23,43,21), Facing);
		Part(Skin, P(1,0,Shoulder+7), FVector(13,13,17), Facing);
		Part(Skin, P(1+Lean,0,Crown-11), FVector(21,17,24), Facing);
		const float Style=People.FRand();
		if(Style>.075f) Part(Hair, P(Lean-1,0,Crown-6), FVector(21,18,Style>.8f?20:16), Facing);
		if (Style>.68f) Part(Hair,P(Lean-7,0,Crown-17),FVector(10,19,Style>.86f?38:24),Facing);
		else if(Style>.55f) Part(Hair,P(Lean-10,0,Crown-5),FVector(11,12,13),Facing);
		else if(Style>.40f)
		{
			Part(Jacket,P(Lean-1,0,Crown-4),FVector(23,19,13),Facing);
			Part(Jacket,P(Lean+10,0,Crown-7),FVector(15,18,2),Facing);
		}
		for (int S : {-1,1})
		{
			auto Limb = [&](UInstancedStaticMeshComponent* Mesh,FVector A,FVector B,double Radius)
			{
				const FVector Delta=B-A;
				const FQuat Rotation=FQuat::FindBetweenNormals(FVector::UpVector,Delta.GetSafeNormal());
				Batches.FindOrAdd(Mesh).Emplace(Rotation,(A+B)*.5,FVector(Radius,Radius,Delta.Size()+7)*.01);
			};
			const FVector Hip = P(0,S*9,Waist), Knee = P(bStanding ? 3 : 36,S*11,bStanding ? Waist*.5 : 50);
			const FVector Foot = P(bStanding ? -1 : 37,S*13,7);
			Limb(Clothing,Hip,Knee,17);
			Limb(Clothing,Knee,Foot,13);
			Part(Hair,Foot+Facing.Vector()*6,FVector(26,12,11),Facing);
			const FVector Elbow = P(-3,S*21,Shoulder-27);
			const FVector Hand = P(bStanding ? 9 : 23,S*(bStanding ? 22 : 12),bStanding ? Waist-5 : Waist+8);
			Limb(Jacket,P(0,S*16,Shoulder),Elbow,12);
			Limb(Jacket,Elbow,Hand,10);
			Part(Skin,Hand,FVector(8,7,11),Facing);
		}
	};
	for (UInstancedStaticMeshComponent* Batch : Furniture) if (Batch) Batch->DestroyComponent();
	Furniture.Reset();
	SeatContacts.Reset();
	using TSAVFurniture::EModel;
	auto FurnitureBatch=[&](EModel Kind)
	{
		auto* Model=TSAVFurniture::Model(Kind);
		if (!Model) return static_cast<UInstancedStaticMeshComponent*>(nullptr);
		auto* Batch=NewObject<UInstancedStaticMeshComponent>(this);
		Furniture.Add(Batch);
		Batch->SetupAttachment(RootComponent);
		Batch->SetMobility(EComponentMobility::Movable);
		Batch->SetStaticMesh(Model);
		Batch->SetCollisionProfileName(TEXT("BlockAll"));
		Batch->SetCollisionEnabled(Kind==EModel::Setting ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
		Batch->SetCastShadow(!bCompact);
		Batch->SetCanEverAffectNavigation(false);
		Batch->RegisterComponent();
		return Batch;
	};
	UInstancedStaticMeshComponent *Seats=nullptr, *Tables=nullptr, *SettingsBatch=nullptr;
	if (FApp::CanEverRender() && ((bGuests && Piece.Kind!=EPiece::Audience) || Piece.Kind==EPiece::ControlDesk))
	{
		Seats=FurnitureBatch(EModel::Chair);
		if (!Seats) return false;
		if (FTSAVEventBuilder::SeatsPerTable(Piece.Kind))
		{
			Tables=FurnitureBatch(Piece.Kind==EPiece::Classroom ? EModel::Classroom :
				Piece.Kind==EPiece::Communal ? EModel::Communal : EModel::Round);
			if (!Tables) return false;
			if (Piece.Kind!=EPiece::Classroom && !bCompact)
			{
				SettingsBatch=FurnitureBatch(EModel::Setting);
				if (!SettingsBatch) return false;
			}
		}
	}
	auto Chair = [&](FVector Center, float Yaw)
	{
		const FRotator Facing(0, Yaw, 0);
		if (Seats) Part(Seats,Center,FVector(100),Facing);
		// NullRHI validation only needs the selectable envelope.
		else Part(Black,Center+FVector(0,0,45),FVector(47,46,90),Facing);
	};
	auto Table=[&](FVector Center, FVector ProxySize)
	{
		if (Tables) Part(Tables,Center,FVector(100));
		else Part(Trim,Center+FVector(0,0,37.75),ProxySize);
	};
	auto Setting=[&](FVector Center, float Yaw)
	{
		if (SettingsBatch) Part(SettingsBatch,Center+FVector(0,0,75.5),FVector(100),FRotator(0,Yaw,0));
	};

	const float W = Piece.Width, D = Piece.Depth, H = Piece.Height;
	switch (Piece.Kind)
	{
	case EPiece::CustomFurniture:
	{
		const auto& Item=TSAVFurnish::Item(Piece.FurnitureType);
		if (Piece.FurnitureType==ETSAVFurnitureType::Chair || Piece.FurnitureType==ETSAVFurnitureType::Lounge ||
			Piece.FurnitureType==ETSAVFurnitureType::Stool || Piece.FurnitureType==ETSAVFurnitureType::Sofa)
			SeatContacts=Piece.Contacts;
		auto* Batch=FApp::CanEverRender() ? FurnitureBatch(Item.Model) : Black.Get();
		if (!Batch) return false;
		const auto Shape=Batch->GetStaticMesh()->GetBoundingBox();
		const FVector Scale=FVector(D,W,H)/Shape.GetSize();
		const FVector Correction(Shape.GetCenter().X,Shape.GetCenter().Y,Shape.Min.Z);
		auto& Parts=Batches.FindOrAdd(Batch);
		Parts.Reserve(Piece.Count);
		for (const FVector& Contact:Piece.Contacts)
			Parts.Emplace(FQuat::Identity,Contact-Correction*Scale,Scale);
		break;
	}
	case EPiece::Outdoor:
		// Open turf with mowing bands, painted site perimeter and distance ticks.
		Part(Dark,FVector(0,0,-2),FVector(D,W,4));
		for (float X=0; X<D; X+=1000)
		{
			const float Length=FMath::Min(500.f,D-X);
			Part(Black,FVector(-D*.5+X+Length*.5,0,.05),FVector(Length,W,.1));
		}
		for (int S : {-1,1})
		{
			Part(Trim,FVector(0,S*(W*.5-10),.3),FVector(D-14,5,.2));
			Part(Trim,FVector(S*(D*.5-10),0,.3),FVector(5,W-14,.2));
			for (float X=0; X<D; X+=500)
				Part(Trim,FVector(D*.5-X,S*(W*.5-26),.3),FVector(4,34,.2));
		}
		break;
	case ETSAVEventPiece::Room:
	{
		// A cutaway venue keeps the audience and stage visible from the initial high view.
		// Where lighting is planned to the wall, recess the acoustic panels so
		// their face is on the measured boundary. Keep raised trim off the bases.
		const double Back=D*.5+(Piece.bWashWalls ? 15.5 : 0.);
		Part(Dark, FVector(0, 0, -2), FVector(D, W, 4));
		Part(Dark, FVector(Back, 0, H * .5), FVector(10, W, H));
		if (Piece.bWashWalls) Part(Black,FVector(D*.5+6,0,H*.025),FVector(12,W,H*.05));
		Part(Trim, FVector(-D*.5-(Piece.bWashWalls ? 4 : 0), 0, 5), FVector(8, W, 10));
		// Carpet tile seams and modular acoustic panels give the room scale without
		// blocking the two long cutaway sides or the high rear overview.
		for (float X = -D * .5f + 150; X < D * .5f; X += 150)
			Part(Black,FVector(X,0,.10),FVector(.55,W,.2));
		for (float Y = -W * .5f + 150; Y < W * .5f; Y += 150)
			Part(Black,FVector(0,Y,.11),FVector(D,.55,.22));
		for (float Y = -W * .5f + 75; Y < W * .5f - 60; Y += 145)
		{
			Part(Black, FVector(Back-9,Y,H*.51),FVector(9,138,H*.92));
			Part(Dark, FVector(Back-14,Y,H*.51),FVector(3,128,H*.90));
		}
		Part(Black,FVector(Back-10,0,H-5),FVector(17,W,10));
		for (int32 Side : {-1, 1})
		{
			const double Rail=Side*(W*.5+(Piece.bWashWalls ? 5.1 : 0.));
			Part(Black, FVector(0, Rail, 28), FVector(D, 10, 56));
			Part(Trim, FVector(0, Rail, 56), FVector(D, 11, 2));
			for (float X=-D*.5f + 100; X<D*.5f; X+=240)
			{
				Part(Dark, FVector(X,Rail-Side*5,28),FVector(18,7,56));
				Part(Glass, FVector(X,Rail-Side*9,20),FVector(12,2,6));
			}
			if (!Piece.bWashWalls) Part(Fabric, FVector(0, Side * (W * .5 - 24), .6), FVector(D, 5, 1));
			Part(Fabric, FVector(Back-8, Side * (W * .5 - 28), H * .5), FVector(6, 28, H));
		}
		break;
	}
	case ETSAVEventPiece::Audience:
	{
		const int32 BankRows = (Piece.Count + Piece.Columns - 1) / Piece.Columns;
		for (int32 I=0; I<Piece.Count; ++I)
		{
			const FVector P(((BankRows-1)*.5-I/Piece.Columns)*StandingPitch + People.FRandRange(-9,9),
				(I%Piece.Columns-(Piece.Columns-1)*.5)*StandingPitch + People.FRandRange(-7,7),0);
			Guest(P,People.FRandRange(-13,13),true);
		}
		break;
	}
	case EPiece::Classroom:
	case EPiece::Chevron:
	case EPiece::Cabaret:
	case EPiece::Communal:
	case EPiece::Seats:
	case EPiece::Rounds:
	{
		const int32 Capacity = FMath::Max(1,FTSAVEventBuilder::SeatsPerTable(Piece.Kind));
		const int32 Units = (Piece.Count + Capacity-1) / Capacity;
		const int32 NumRows = (Units + Piece.Columns - 1) / Piece.Columns;
		const auto Spacing = Pitch(Piece.Kind);
		const float ToeIn = Piece.Kind==EPiece::Chevron ? (GetActorLocation().Y < 0 ? 24.f : -24.f) : 0;
		auto Seated = [&](FVector At, float Yaw)
		{
			SeatContacts.Add(At);
			Chair(At,Yaw);
			if (Piece.Height > 100) Guest(At,Yaw,false);
		};
		for (int32 I=0; I<Units; ++I)
		{
			const FVector Center(((NumRows-1)*.5-I/Piece.Columns)*Spacing.Y,
				(I%Piece.Columns-(Piece.Columns-1)*.5)*Spacing.X,0);
			if (Piece.Kind==EPiece::Classroom)
			{
				Seated(Center-FVector(33,0,0),0);
				Table(Center+FVector(23,0,0),FVector(48,78,75.5));
				continue;
			}
			if (Capacity==1)
			{
				Seated(Center,ToeIn);
				continue;
			}
			const int32 Chairs = FMath::Min(Capacity,Piece.Count-I*Capacity);
			if (Piece.Kind==EPiece::Communal)
			{
				Table(Center,FVector(91,244,75.5));
				for (int Seat=0; Seat<Chairs; ++Seat)
				{
					const int S=Seat%2 ? 1 : -1;
					const double Along=(Seat/2-((Chairs+1)/2-1)*.5)*61;
					Seated(Center+FVector(S*73,Along,0),S>0 ? 180 : 0);
					Setting(Center+FVector(S*26,Along,0),S>0 ? 0 : 180);
				}
				continue;
			}
			Table(Center,FVector(160,160,75.5));
			for (int32 Seat = 0; Seat < Chairs; ++Seat)
			{
				// Leave the upstage side clear in cabaret layouts. Center partial tables.
				const float Yaw = Piece.Kind==EPiece::Cabaret ? 180.f + (Seat-(Chairs-1)*.5f)*38.f : 360.f*Seat/Chairs;
				const FRotator Position(0,Yaw,0);
				const FVector Place = Center + Position.Vector()*58;
				const FVector ChairCenter = Center + Position.Vector()*106;
				Seated(ChairCenter,Yaw+180);
				Setting(Place,Yaw);
			}
		}
		break;
	}
	case ETSAVEventPiece::SoundStack:
		Part(Dark, FVector(0, 0, 38), FVector(80, 88, 76));
		for (int32 Side : {-1, 1})
		{
			Part(Rounds,FVector(-41,Side*21,38),FVector(37,37,3),FRotator(90,0,0));
			Part(Black,FVector(0,Side*44,41),FVector(25,3,15));
			Rod(FVector(-10,Side*46,41),FVector(10,Side*46,41),3);
			for (int J : {-1,1})
				Part(Black,FVector(-41,Side*20,38+J*27),FVector(2,32,10));
		}
		for (double Y=-40; Y<=40; Y+=4)
			Part(Trim,FVector(-43,Y,38),FVector(.7,.55,69));
		Part(Black,FVector(-44,0,9),FVector(1,14,6));
		Part(Fabric,FVector(-45,0,9),FVector(1,9,2));
		Part(Black,FVector(0,0,78),FVector(18,18,4));
		Part(Metal, FVector(0, 0, 121), FVector(8, 8, 90));
		Part(Black,FVector(0,0,164),FVector(47,74,4));
		for (int32 I = 0; I < 4; ++I)
		{
			Part(Dark, FVector(0, 0, 180 + I * 31), FVector(52, 78, 30));
			Part(Black,FVector(-26.5,0,180+I*31),FVector(2,74,26));
			for (int32 Side : {-1,1})
			{
				Part(Trim,FVector(-27.5,Side*23,180+I*31),FVector(1,25,23));
				Part(Rounds,FVector(-28.5,Side*23,180+I*31),FVector(21,21,1),FRotator(90,0,0));
				Part(Black,FVector(2,Side*39,180+I*31),FVector(21,2,10));
				Rod(FVector(-19,Side*39,166+I*31),FVector(-19,Side*39,194+I*31),3);
			}
			for (int Z=-11; Z<=11; Z+=3)
				Part(Dark,FVector(-29,0,180+I*31+Z),FVector(.6,71,.45));
			Part(Fabric,FVector(-30,0,171+I*31),FVector(1,10,2));
		}
		break;
	case ETSAVEventPiece::Lectern:
		if (FApp::CanEverRender())
		{
			auto* Lectern=FurnitureBatch(EModel::Podium);
			if (!Lectern) return false;
			Batches.FindOrAdd(Lectern).Add(FTransform::Identity);
		}
		else Part(Dark,FVector(0,0,58.81),FVector(48.13,59.1,117.62));
		// Clamp at the high edge of the sloped writing surface.
		Rod(FVector(-19,24,117.3),FVector(-19,24,131),1.8f);
		Rod(FVector(-19,24,131),FVector(12,14,138),1.8f);
		Part(Hair,FVector(13,13,138),FVector(10,5,5),FRotator(14,-20,0));
		break;
	case ETSAVEventPiece::StageTrim:
		Part(Black, FVector(0, 0, H * .5 - 1), FVector(D + 1, W + 1, H - 2));
		for (float Y = -W*.5f+5; Y<W*.5f; Y+=10)
			Part(Dark,FVector(-D*.5-1,Y,H*.5-1),FVector(1.7,6,H-4),FRotator(0,26,0));
		Part(Trim,FVector(-D*.5-.5,0,H-2.5),FVector(2,W+2,4));
		Part(Fabric,FVector(-D*.5-2,0,H-7),FVector(2,W+1,2.5));
		for (float Y = -W*.5f+122; Y<W*.5f; Y+=122)
			Part(Black,FVector(0,Y,H+.08),FVector(D,.42,.16));
		for (float X = -D*.5f+244; X<D*.5f; X+=244)
			Part(Black,FVector(X,0,H+.08),FVector(.42,W,.16));
		break;
	case ETSAVEventPiece::Backdrop:
		Part(Black, FVector(0, 0, H * .5), FVector(16, W, H));
		for (float Y=-W*.5f+4; Y<W*.5f; Y+=8)
			Part(Dark,FVector(-8.5,Y,H*.5),FVector(2,6,H),FRotator(0,32,0));
		Rod(FVector(-3,-W*.5,H),FVector(-3,W*.5,H),6);
		for (int32 Side : {-1, 1})
		{
			for (int32 I = 0; I < 5; ++I)
			{
				const double Height = H * (.50 + I * .10);
				const double Y = Side * W * (.25 + I * .053);
				Part(Black,FVector(-14,Y,Height*.5),FVector(10,W*.039,Height+3));
				Part(Fabric,FVector(-19.5,Y,Height*.5), FVector(1.5, W * .03, Height));
				for (double Z=82; Z < Height; Z+=82) Part(Black,FVector(-20.5,Y,Z),FVector(1,W*.031,1.3));
			}
			Part(Trim, FVector(-11, Side * W * .49, H * .5), FVector(8, 4, H));
		}
		break;
	case ETSAVEventPiece::CameraPole:
	{
		if (Settings.Count>2 || H<25) return false;
		// Square steel base, flange, single Schedule 40 pipe and head adaptor.
		Part(Black,FVector(0,0,.62),FVector(D,W,1.24));
		Part(Metal,FVector(0,0,1.84),FVector(17,17,1.2));
		for (int32 X : {-1,1}) for (int32 Y : {-1,1})
			Part(Black,FVector(X*4.5,Y*4.5,2.94),FVector(1.7,1.7,1));
		Rod(FVector(0,0,2.44),FVector(0,0,H-4),4.826f);
		for (double Z : {5.,double(H)-6.5}) Part(Metal,FVector(0,0,Z),FVector(6.5,6.5,5.2));
		Part(Black,FVector(0,0,H-2.5),FVector(8,Settings.Count==2 ? 46 : 10,3));
		for (int32 I=0;I<Settings.Count;++I)
			Part(Dark,FVector(0,Settings.Count==2 ? (I ? 19. : -19.) : 0.,H-.5),FVector(19,20,1));
		break;
	}
	case ETSAVEventPiece::OperatorDeck:
	case ETSAVEventPiece::CameraRiser:
		if (H<15 || H>FTSAVEventVideo::MaxRise+.01f || W<30 || D<30) return false;
		Part(Dark,FVector(0,0,H-1.5),FVector(D,W,3));
		Part(Black,FVector(0,0,H-5),FVector(D-.2,W-.2,4));
		for (int32 Side:{-1,1})
		{
			Part(Metal,FVector(Side*(D*.5-1),0,H-3.5),FVector(2,W,1.5));
			Part(Metal,FVector(0,Side*(W*.5-1),H-3.5),FVector(D-4,2,1.5));
			for (int32 End:{-1,1})
			{
				const FVector Foot(Side*(D*.5-7),End*(W*.5-7),0);
				Part(Metal,Foot+FVector(0,0,(H-6)*.5),FVector(5,5,H-6));
				Part(Black,Foot+FVector(0,0,1),FVector(10,10,2));
				if (H>45) Rod(Foot+FVector(0,0,H-36),Foot+FVector(-Side*27,0,H-7),2.5f);
			}
		}
		if (Settings.Kind==EPiece::OperatorDeck)
		{
			if (Settings.Columns>3) return false;
			using V=FTSAVEventVideo;
			const int32 Steps=V::StairSteps(H);
			const bool Rear=Settings.Columns==1;
			const FVector Out=Rear ? FVector(-1,0,0) : FVector(0,Settings.Columns==2 ? -1 : 1,0);
			const FVector Across=Rear ? FVector(0,1,0) : FVector(1,0,0);
			const double Edge=(Rear ? D : W)*.5;
			const double Step=H/double(Steps+1);
			const auto Size=[Rear](double Run,double Span,double Rise) {
				return Rear ? FVector(Run,Span,Rise) : FVector(Span,Run,Rise);
			};
			for (int32 I=0;I<Steps;++I)
			{
				const double Z=H-(I+1)*Step;
				const FVector Center=Out*(Edge+(I+.5)*V::Tread);
				Part(Black,Center+FVector(0,0,Z-2),Size(V::Tread-.25,V::StairWidth,4));
				Part(Trim,Center+Out*(V::Tread*.5-1.5)+FVector(0,0,Z-.4),Size(2.5,V::StairWidth,.85));
				for (int32 S : {-1,1})
				{
					const FVector Support=Center+Across*(S*(V::StairWidth*.5-4));
					Part(Dark,Support+FVector(0,0,(Z-4)*.5),Size(V::Tread-1,4,Z-4));
				}
			}
		}
		break;
	case ETSAVEventPiece::CameraStand:
		for (int32 Leg = 0; Leg < 3; ++Leg)
		{
			const auto Axis=FRotator(0, Leg*120,0).Vector();
			Rod(Axis*55,FVector(0,0,H-12),4.5f);
			Rod(Axis*55,FVector(0,0,28),2);
			Rod(Axis*24+FVector(0,0,H*.5),FVector(0,0,H-10),6);
			Part(Black,Axis*55+FVector(0,0,2),FVector(12,12,4));
		}
		Part(Metal, FVector(0, 0, H - 8), FVector(26, 26, 16));
		Rod(FVector(0,-9,H-7),FVector(-44,-13,H-32),3);
		break;
	case ETSAVEventPiece::ScreenStand:
		for (int32 S : {-1, 1})
		{
			Part(Dark, FVector(0, S * W * .35, H * .5), FVector(15, 15, H));
			Part(Dark, FVector(0, S * W * .35, 4), FVector(90, 35, 8));
		}
		break;
	case ETSAVEventPiece::ControlDesk:
	{
		if (FOH.bEnabled)
		{
			const double Top=FOH.Height;
			const double Frame=FMath::Min(8.,Top*.3);
			const double Leg=Top-Frame-1.8;
			const double X=FTSAVFOHStage::FrontX-FOH.Depth*.5;
			for (const auto& Deck : RiserPlan.Decks)
			{
				const FVector Origin(X+Deck.X,Deck.Y,0);
				Part(Dark,Origin+FVector(0,0,Top-.9),FVector(Deck.Depth-.4,Deck.Width-.4,1.8));
				Part(Trim,Origin+FVector(0,0,Leg+Frame*.5),FVector(Deck.Depth-.25,Deck.Width-.25,Frame));
				Part(Black,Origin+FVector(0,0,Leg+Frame*.5),FVector(Deck.Depth-.14,Deck.Width-.14,Frame*.45));
				const bool Across=Deck.Width>Deck.Depth;
				for (int I=0;I<Deck.Legs/2;++I)
				{
					const double Along=-1.+2.*I/(Deck.Legs/2-1);
					for (const double Side : {-1.,1.})
					{
						const FVector LegPos=Origin+FVector((Deck.Depth*.5-5.5)*(Across?Side:Along),
							(Deck.Width*.5-5.5)*(Across?Along:Side),0);
						Part(Trim,LegPos+FVector(0,0,Leg*.5),FVector(5,5,Leg));
						Part(Black,LegPos+FVector(0,0,.8),FVector(8,8,1.6));
					}
				}
			}
			for (const auto& Skirt : RiserPlan.Skirts)
			{
				const bool Across=Skirt.Edge==0 || Skirt.Edge==3;
				const double Sign=Skirt.Edge==0 || Skirt.Edge==1 ? -1 : 1;
				const double Edge=Sign*((Across ? FOH.Depth : FOH.Width)*.5+.6);
				Part(Black,FVector(X+(Across?Edge:Skirt.Offset),Across?Skirt.Offset:Edge,Top*.5),
					FVector(Across?1.5:Skirt.Length,Across?Skirt.Length:1.5,Top-3));
			}
			if (!RiserPlan.Stairs.IsEmpty())
			{
				auto Flights=RiserPlan.StairMeshes(FOH.StageSpec(),FVector(X,0,0));
				Batches.FindOrAdd(Dark.Get()).Append(MoveTemp(Flights.Treads));
				Batches.FindOrAdd(Black.Get()).Append(MoveTemp(Flights.Supports));
				Batches.FindOrAdd(Trim.Get()).Append(MoveTemp(Flights.Nosing));
				Batches.FindOrAdd(Metal.Get()).Append(MoveTemp(Flights.Rails));
			}
			WorktopOffset.Z=Top;
		}
		// Each table has its own top, skirt and supports. Added work area is
		// reserved for equipment rather than spawning duplicate control desks.
		const double Span=FOH.TableSpan()/FOH.TableCount;
		for (int32 I=0; I<FOH.TableCount; ++I)
		{
			const double Center=(I-.5*(FOH.TableCount-1))*Span;
			Part(Dark,FVector(0,Center,73),FVector(90,Span,6));
			Part(Black,FVector(43,Center,35),FVector(4,Span,70));
			Part(Trim,FVector(-45,Center,74),FVector(1,Span-1,3));
			for (int32 S : {-1,1})
			{
				const double Y=Center+S*(Span*.5-15);
				Rod(FVector(-34,Y,0),FVector(-34,Y,70),4);
				Rod(FVector(34,Y,0),FVector(34,Y,70),4);
				Rod(FVector(-34,Y,14),FVector(34,Y,14),3);
			}
			if (I) Part(Black,FVector(0,Center-Span*.5,76.04),FVector(90,.45,.08));
		}
		if (W<=100) break;
		// A 96 cm video switcher gets the middle 100 cm. Fit the side
		// controllers, faders and displays fully inside the remaining bays.
		const bool bSingleTable=FOH.LegacyTableWidth==0.f && FOH.TableCount==1;
		const double SideWidth=bSingleTable ? (FOH.TableSpan()-100.)*.5-6. : 85.;
		const double PitchY=bSingleTable ? 53.+SideWidth*.5 : 102.;
		for (int32 Station : {-1,0,1})
		{
			const double Y=Station*PitchY;
			Chair(FVector(-85,Y,0),0);
			Part(Black,FVector(26,Y,77),FVector(24,35,2));
			Rod(FVector(26,Y,77),FVector(26,Y,112),5);
			Part(Black,FVector(24,Y,114),FVector(5,66,40));
			Part(Glass,FVector(21,Y,114),FVector(1,62,36));
			for (int32 C=-2; C<=2; ++C)
			{
				const float BarHeight=9.f+5.f*((C+Station+4)%4);
				Part(Lamps,FVector(20,Y+C*10,99+BarHeight*.5),FVector(1,2,BarHeight));
			}
			// Leave the center bay free for the editable switcher, including when
			// video is added to a desk after the initial build.
			if (!Station) continue;
			Part(Black,FVector(-15,Y,81),FVector(52,SideWidth,10));
			for (int32 Bank=0; Bank<15; ++Bank)
			{
				const double FaderY=Y+(Bank-7)*5.*SideWidth/85.;
				Part(Dark,FVector(-22,FaderY,86.4),FVector(25,2,1));
				Part(Trim,FVector(-31+Bank*11%19,FaderY,87.5),FVector(4,4,2));
				Part(Lamps,FVector(-4,FaderY,86.5),FVector(3,3,1));
				Part(Metal,FVector(3,FaderY,88),FVector(3,3,4));
			}
		}
		break;
	}
	case ETSAVEventPiece::Band:
		Part(Black,FVector(19,0,1),FVector(148,194,2));
		Part(Upholstery,FVector(64,0,49),FVector(35,35,7));
		Rod(FVector(64,0,3),FVector(64,0,46),5);
		Part(Metal, FVector(0, 0, 36), FVector(71, 71, 65), FRotator(90, 0, 0));
		Part(Rounds, FVector(-33, 0, 36), FVector(67, 67, 3), FRotator(90, 0, 0));
		Part(Linen,FVector(-35,14,25),FVector(13,13,1),FRotator(90,0,0));
		for (int32 S : {-1, 1})
		{
			Part(Linen,FVector(37,S*53,53),FVector(32,32,25));
			Part(Rounds,FVector(37,S*53,66),FVector(33,33,2));
			Rod(FVector(37,S*53,0),FVector(37,S*53,43),3);
			Part(Metal, FVector(0, S * 26, 85), FVector(39, 39, 29));
			Part(Rounds, FVector(0, S * 26, 100), FVector(39, 39, 2));
			Rod(FVector(0, S * 80, 0), FVector(0, S * 80, 120), 3);
			Part(Rounds, FVector(0, S * 80, 119), FVector(48, 48, 2),FRotator(0,0,S*13));
			Part(Metal,FVector(0,S*80,122),FVector(6,6,6));
			for (int32 Leg=0; Leg<3; ++Leg)
				Rod(FVector(0,S*80,18), FVector(0,S*80,0)+FRotator(0,Leg*120,0).Vector()*22,2);
			Part(Metal, FVector(-D * .42, S * W * .26, 2), FVector(32, 32, 4));
			Rod(FVector(-D * .42, S * W * .26, 0), FVector(-D * .42, S * W * .26, 150), 3);
			Rod(FVector(-D * .42, S * W * .26, 150), FVector(-D * .42 + 24, S * W * .26, 155), 4);
			Part(Linen,FVector(-D*.42+25,S*W*.26,155),FVector(6,6,11),FRotator(79,0,0));
		}
		break;
	}
	for (auto& Batch : Batches) Batch.Key->AddInstances(Batch.Value,false,false,false);
	return true;
}

namespace TSAVEvent
{
	// Keep the original presets first so existing wizard defaults and QA indices remain stable.
	static const FName TrussDefaults[] = {
		TEXT("Chauvet_Professional_Maverick_Force_1_Spot_31_05_2023_1"),
		TEXT("Chauvet_Professional_Maverick_Force_2_Profile_Rev_1_0_8"),
		TEXT("Chauvet_Professional_Maverick_Storm_2_Profile_19_07_2023_1"),
		TEXT("Chauvet_Professional_Rogue_R1_BeamWash_model_3d_full_tex_hex"),
		TEXT("Showtec_Xpression_2000S_Initial_upload_by_GDTFservice_powered_by_Q2Q_Technologies"),
	};
	static const FName FloorDefaults[] = {
		TEXT("Astera_LED_Technology_AX5_TriplePAR_tested_by_Astera_V3"),
		TEXT("Astera_LED_Technology_AX9_PowerPAR_tested_by_Astera_V3"),
		TEXT("Astera_LED_Technology_PB15_PixelBrick_tested_by_Astera_V3"),
	};

	// One allocation per profile. The two ordered views share the same searchable records.
	struct FWizardCatalog
	{
		using FOption = FTSAVEventBuilder::FLightOption;
		TArray<FOption> Truss,Floor;
		void Init(const UTSAVDMXFixtureCatalog& Source)
		{
			TArray<FOption> Lights;
			for (const auto& Def : Source.Fixtures)
			{
				if (!Def.IsLightOption()) continue;
				auto Item=MakeShared<FTSAVEventLightOption>();
				Item->Id=Def.DefinitionId;
				Item->Name=Def.DisplayName.ToString();
				Item->Brand=Def.Manufacturer.ToString();
				Item->Mode=Def.GDTFModeName;
				Item->Channels=Def.ChannelSpan;
				Item->bShowPack=!Def.SupplementSource.IsEmpty();
				Item->bPixels=Def.ShowKind==TEXT("Pixels");
				Item->bReview=Def.bReviewPatch || Def.bUsesInvalidProfileFallback || Def.GDTFModeName==TEXT("TSAV Safe 9 Channel");
				Item->Search=FString::Printf(TEXT("%s %s %s %dch %s %s %s %s %s"),
					*Item->Brand,*Item->Name,*Item->Mode,Item->Channels,*Def.Revision,*Def.ShowKind,
					Item->bShowPack ? TEXT("show pack") : TEXT("original"),Item->bReview ? TEXT("generic preview") : TEXT(""),*Item->Id.ToString()).ToLower();
				Lights.Add(Item);
			}
			Lights.Sort([](const FOption& A,const FOption& B)
			{
				if (A->Brand!=B->Brand) return A->Brand<B->Brand;
				if (A->Name!=B->Name) return A->Name<B->Name;
				return A->Id.LexicalLess(B->Id);
			});
			auto Pin=[&Lights](TArray<FOption>& View,TConstArrayView<FName> Defaults)
			{
				View.Reserve(Lights.Num());
				for (FName Id : Defaults)
					if (const auto* Entry=Lights.FindByPredicate([Id](const FOption& Item){return Item->Id==Id;}))
						View.Add(*Entry);
				for (const auto& Item : Lights)
					if (!Defaults.Contains(Item->Id)) View.Add(Item);
			};
			Pin(Truss,TrussDefaults);
			Pin(Floor,FloorDefaults);
		}
	};

	// Use the same channel rollover rule for the preview and for every fixture placed.
	static bool PlanPatch(const FTSAVEventRig& Rig, FTSAVEventLayout& Layout, FString& Message)
	{
		int32 Universe=Rig.StartUniverse, Address=Rig.StartAddress;
		auto Row=[&](bool bFloor, int32 Index, int32 Count)
		{
			if (!Count) return true;
			const auto& List=FTSAVEventBuilder::LightOptions(bFloor);
			if (!List.IsValidIndex(Index)) return Fail(Message,TEXT("Lighting  |  Choose a light from the installed fixture library."));
			const auto& Model=*List[Index];
			if (Model.Channels<1 || Model.Channels>512) return Fail(Message,TEXT("Lighting  |  Choose a mode that fits one DMX universe."));
			Layout.bReviewPatch |= Model.bReview;
			Layout.bHasPixels |= Model.bPixels;
			for (int32 I=0; I<Count; ++I)
			{
				if (Address+Model.Channels-1>512) { ++Universe; Address=1; }
				if (Universe>63999) return Fail(Message,TEXT("Lighting  |  The patch exceeds universe 63,999. Start at a lower universe."));
				if (!Layout.FirstUniverse) { Layout.FirstUniverse=Universe; Layout.FirstAddress=Address; }
				Address+=Model.Channels;
				Layout.LastUniverse=Universe;
				Layout.LastAddress=Address-1;
			}
			return true;
		};
		return Row(false,Rig.FrontModel,Rig.Front) && Row(false,Rig.RearModel,Rig.Rear) &&
			(!Rig.bPerimeter || Row(true,Rig.UplightModel,Rig.UplightCount));
	}

	static bool HasUplights(const FTSAVEventOptions& O)
	{
		return O.bLighting && O.Rig.bPerimeter;
	}

	// Keep the footprint clear of a full-depth FOH riser at the rear wall.
	static float RearGap(const FTSAVEventOptions& O)
	{
		return HasUplights(O) && O.FOH.bEnabled ? 45.f : 0.f;
	}

	static constexpr double UplightInset=FTSAVUplightPoint::SetbackCm, UplightSpacing=42.;
	static constexpr double UplightPad=25., PlateClearance=23.+UplightPad;

	// Store positions relative to the inset floor, so fixtures against a wall
	// remain against it even when automatic room sizing or a room import changes.
	static FBox2D UplightFloor(const FTSAVEventLayout& L)
	{
		const double X=L.StageDepthCm*.5+L.UpstageCm, Y=L.RoomWidthCm*.5-UplightInset;
		return FBox2D(FVector2D(X-L.RoomDepthCm+UplightInset,-Y),FVector2D(X-UplightInset,Y));
	}

	static bool FacesCloth(const FTSAVEventLayout& L, double Y)
	{
		return L.DrapeWidth>0 && FMath::Abs(Y)<=L.DrapeWidth*.5+.001;
	}

	// The visible upstage boundary is the curtain within its span. Normalize
	// depth against it so snapped positions follow a change in room depth.
	static double UplightRun(const FTSAVEventLayout& L, const FBox2D& Floor, double Y)
	{
		return (FacesCloth(L,Y) ? L.DrapeX-UplightInset : Floor.Max.X)-Floor.Min.X;
	}

	static int32 DrapeBays(const FTSAVEventOptions& O, const FTSAVEventLayout& L)
	{
		auto Spec=O.Drape;
		Spec.Width=L.DrapeWidth;
		return Spec.Bays();
	}

	// Pieces are expressed relative to the camera pin. Keep the space beside
	// side stairs available instead of blocking the full bounding rectangle.
	using FCameraParts=TArray<FBox2D,TInlineAllocator<3>>;
	static FCameraParts CameraParts(const FTSAVEventVideo& Video,int32 Index)
	{
		using V=FTSAVEventVideo;
		FCameraParts Parts;
		const int32 Heads=Video.PTZHeads.FindRef(Index);
		const float Rise=Video.CameraRisers.FindRef(Index);
		const double Half=V::RiserSide*.5;
		const double Base=Rise>0 ? Half : Heads ? V::PlateSide*.5 : 61.;
		const FVector2D Radius(Base,Heads==2 ? FMath::Max(38.,Base) : Base);
		Parts.Emplace(-Radius,Radius);
		if (const auto* Side=Video.OperatorStairs.Find(Index); Side && Rise>0)
		{
			Parts.Emplace(FVector2D(-3*Half,-Half),FVector2D(-Half,Half));
			const double Run=V::StairSteps(Rise)*V::Tread, W=V::StairWidth*.5;
			if (*Side==0)
				Parts.Emplace(FVector2D(-3*Half-Run,-W),FVector2D(-3*Half,W));
			else
			{
				const double Y=*Side==1 ? -Half-Run : Half;
				Parts.Emplace(FVector2D(-2*Half-W,Y),FVector2D(-2*Half+W,Y+Run));
			}
		}
		return Parts;
	}

	enum class EFloorItem { Light, Cursor, Camera, Confidence };
	static bool FloorClear(const FTSAVEventOptions& O, const FTSAVEventLayout& L, const FTSAVStagePlan& Deck,
		FVector2D XY, FString* Reason, EFloorItem Item=EFloorItem::Light, FVector2D Extent=FVector2D::ZeroVector)
	{
		if (Item==EFloorItem::Light) Extent=FVector2D(UplightPad,UplightPad);
		const double Pad=Extent.GetAbsMax();
		auto Reject=[Reason](const TCHAR* Why) { if (Reason) *Reason=Why; return false; };
		const double X=XY.X, Y=XY.Y;
		const double D=L.StageDepthCm*.5,W=L.StageWidthCm*.5;
		// Leave room for the housing, the drape foot plates and rear stair access.
		if (FMath::Abs(X)<D+Extent.X && FMath::Abs(Y)<W+Extent.Y)
			return Reject(TEXT("Choose a floor position off the stage."));
		for (const auto& Flight : Deck.Stairs)
		{
			const bool AlongY=Flight.Edge==0 || Flight.Edge==3;
			const double Across=(AlongY ? Y : X)-Flight.Offset;
			const double Out=(Flight.Edge==0 ? -X : Flight.Edge==3 ? X : Flight.Edge==1 ? -Y : Y)-(AlongY ? D : W);
			const double Reach=AlongY ? Extent.X : Extent.Y;
			if (Out>=-Reach && Out<FTSAVStagePlan::TreadCm*O.Stage.Steps+Reach+(Item==EFloorItem::Confidence ? 60. : 0.) && FMath::Abs(Across)<Flight.Length*.5+(AlongY ? Extent.Y : Extent.X))
				return Reject(TEXT("Keep the stage stairs clear."));
		}
		if (Item!=EFloorItem::Confidence && !L.ConfidencePositions.IsEmpty())
		{
			const auto HalfMonitor=ATSAVConfidenceMonitor::SizeCm(O.Video.ConfidenceInches)*.5;
			for (const auto& P:L.ConfidencePositions)
				if (FMath::Abs(X-P.X)<Extent.X+HalfMonitor.X && FMath::Abs(Y-P.Y)<Extent.Y+HalfMonitor.Y)
					return Reject(TEXT("Keep the confidence monitors clear."));
		}
		const auto& LED=L.BackdropBounds;
		const double SideGap=FMath::Max(30.,Extent.Y);
		if (LED.IsValid && X>=LED.Min.X-Extent.X && Y>LED.Min.Y-SideGap && Y<LED.Max.Y+SideGap)
			return Reject(TEXT("Move to either side of the LED backdrop."));
		const double PlateGap=23.+FMath::Max(UplightPad,Extent.Y);
		if (O.bDrape && FMath::Abs(Y)<L.DrapeWidth*.5+PlateGap)
		{
			if (X>L.DrapeX-Extent.X)
				return Reject(TEXT("Choose a position in front of the drape or beyond its ends."));
			if (!O.Drape.bFlown && X>L.DrapeX-30.-Extent.X)
			{
				// Ground drape bases are 60 x 46 cm, one at each bay break.
				const double Bay=double(L.DrapeWidth)/DrapeBays(O,L);
				const double Along=Y+L.DrapeWidth*.5;
				if (FMath::Abs(Along-FMath::RoundToDouble(Along/Bay)*Bay)<PlateGap-.001)
					return Reject(TEXT("Keep clear of the drape foot plates."));
			}
		}
		const bool ScreenSide=O.Video.Placement==ETSAVWallPlacement::Both ||
			(Y<0 ? O.Video.Placement==ETSAVWallPlacement::HouseLeft : O.Video.Placement==ETSAVWallPlacement::HouseRight);
		if (O.bVideo && ScreenSide && O.Video.bProjection)
		{
			const auto& P=O.Video.Projection;
			const double Offset=FMath::Abs(FMath::Abs(Y)-W-L.WingCm-L.ScreenWidthCm*.5);
			if (FMath::Abs(X)<59.+Pad && Offset<P.Width*.5+10.+Pad)
				return Reject(TEXT("Keep the projection screen and its legs clear."));
			const double Along=P.bRear ? X : -X;
			if (Along>-Pad && Along<P.Distance+66.+Pad &&
				Offset<Pad+FMath::Max(31.,P.Width*.5*(1.-FMath::Max(0.,Along-Pad)/P.Distance)))
				return Reject(TEXT("Keep the projector and its throw clear."));
		}
		else if (O.bVideo && ScreenSide && !O.Video.bFlown)
		{
			const double Offset=FMath::Abs(Y)-W-L.WingCm-L.ScreenWidthCm*.5;
			const double HalfSpan=O.Video.bUseFantekTowers ? FMath::Max(225.,L.ScreenWidthCm*.4+108.5) : L.ScreenWidthCm*.5;
			const double Foot=O.Video.bUseFantekTowers ? (O.Video.BottomCm+L.ScreenHeightCm+55>800 ? 181. : 146.) : 31.;
			if (X>-31.-Pad && X<Foot+Pad && FMath::Abs(Offset)<FMath::Max(HalfSpan,L.ScreenWidthCm*.5)+Pad)
				return Reject(TEXT("Keep the side screens and supports clear."));
		}
		if (O.bAudio && FMath::Abs(X+D-40.)<200.)
		{
			const auto& A=O.Audio;
			const auto Overlaps=[&](const FVector& Size)
			{
				return FMath::Abs(X+D-40.)<Size.X*.5+Extent.X && FMath::Abs(FMath::Abs(Y)-W-L.PAOffsetCm)<Size.Y*.5+Extent.Y;
			};
			const auto* Sub=A.SubsPerSide ? FTSAVAudioCatalog::Find(A.Sub) : nullptr;
			const auto* Main=!A.bFlown && A.MainPerSide ? FTSAVAudioCatalog::Find(A.Main) : nullptr;
			if ((Sub && Overlaps(FTSAVAudioCatalog::SizeCm(*Sub,A.SubsPerSide))) ||
				(Main && Overlaps(MainFootprint(*Main,A))))
				return Reject(TEXT("Keep the speaker stacks clear."));
		}
		for (const auto& Section : L.Sections)
			if (FMath::Abs(X-Section.Center.X)<Section.Depth*.5+Extent.X && FMath::Abs(Y-Section.Center.Y)<Section.Width*.5+Extent.Y)
				return Reject(TEXT("Keep the audience area clear."));
		const auto& FOH=O.FOH;
		const double Front=L.DeskX+FTSAVFOHStage::FrontX;
		const double Rear=FOH.bEnabled ? Front-FOH.Depth-FOH.RearReach() : L.DeskX-112.;
		const double Half=FOH.FootprintWidth()*.5+FOH.SideReach(Y<L.DeskY);
		if (X>Rear-Extent.X && X<Front+Extent.X && FMath::Abs(Y-L.DeskY)<Half+Extent.Y)
			return Reject(TEXT("Keep the FOH desk and stairs clear."));
		if (Item==EFloorItem::Camera || Item==EFloorItem::Confidence)
		{
			for (const auto& Light:L.Uplights)
				if (FMath::Abs(X-Light.Position.X)<Extent.X+UplightPad && FMath::Abs(Y-Light.Position.Y)<Extent.Y+UplightPad)
					return Reject(TEXT("Keep clear of the uplights."));
		}
		if (Item!=EFloorItem::Camera) for (int32 I=0; I<L.CameraPositions.Num(); ++I)
			for (const auto& Part:CameraParts(O.Video,I))
				if (Part.ExpandBy(Extent).IsInsideOrOn(XY-FVector2D(L.CameraPositions[I])))
					return Reject(TEXT("Keep the camera supports and stairs clear."));
		return true;
	}

	static FBox2D CameraFloor(const FTSAVEventLayout& L)
	{
		const double X=L.StageDepthCm*.5+L.UpstageCm, Y=L.RoomWidthCm*.5;
		return FBox2D(FVector2D(X-L.RoomDepthCm,-Y),FVector2D(X,Y));
	}

	static bool CameraFits(const FTSAVEventOptions& O,const FTSAVEventLayout& L,const FTSAVStagePlan& Deck,
		const FCameraParts& Parts,FVector2D XY,const TArray<FBox2D>& Occupied,FString* Reason=nullptr)
	{
		const FBox2D Floor=CameraFloor(L);
		for (const FBox2D& Part:Parts)
		{
			const FBox2D Box=Part.ShiftBy(XY);
			if (!Floor.IsInsideOrOn(Box.Min) || !Floor.IsInsideOrOn(Box.Max))
			{
				if (Reason) *Reason=TEXT("Keep the entire camera support, deck and stairs in the room.");
				return false;
			}
			for (const FBox2D& Other:Occupied)
				if (Box.Intersect(Other))
				{
					if (Reason) *Reason=TEXT("Leave space for the other camera supports, decks and stairs.");
					return false;
				}
			if (!FloorClear(O,L,Deck,Box.GetCenter(),Reason,EFloorItem::Camera,Box.GetExtent())) return false;
		}
		return true;
	}

	static bool CameraHome(const FTSAVEventOptions& O,const FTSAVEventLayout& L,const FTSAVStagePlan& Deck,
		const FCameraParts& Parts,int32 Index,const TArray<FBox2D>& Occupied,FVector2D& Position)
	{
		const double Offset=L.CameraCount==1 ? 0. : (Index%2 ? 1. : -1.)*(78.+154.*(Index/2));
		const double Y=O.bCenterWideShot && FMath::Abs(L.DeskY)>365 && !Index ? 0. : L.DeskY+Offset;
		FBox2D Bounds=Parts[0];
		for (const auto& Part:Parts) Bounds+=Part;
		const double Reach=Parts.Num()>1 ? -Bounds.Min.X-FTSAVEventVideo::RiserSide*.5 : 0.;
		const FVector2D Target(L.DeskX+165.+Reach,Y);
		Position=Target;
		if (CameraFits(O,L,Deck,Parts,Target,Occupied)) return true;

		// Search along the edges of the actual obstructions, independent of room size.
		// These candidate rows include the narrow spaces next to a flight of stairs.
		const FBox2D Floor=CameraFloor(L);
		const FBox2D Range(Floor.Min-Bounds.Min,Floor.Max-Bounds.Max);
		if (Range.Min.X>Range.Max.X || Range.Min.Y>Range.Max.Y) return false;
		TArray<double> Xs={Target.X,Range.Min.X+1,Range.Max.X-1};
		TArray<double> Ys={Target.Y,0.,Range.Min.Y+1,Range.Max.Y-1};
		if (!L.Uplights.IsEmpty())
		{
			const double Margin=UplightInset+UplightPad+1;
			Xs.Add(Range.Min.X+Margin);
			Ys.Add(Range.Min.Y+Margin);
			Ys.Add(Range.Max.Y-Margin);
		}
		auto AddEdges=[&](const FBox2D& Obstacle)
		{
			for (const auto& Part:Parts)
			{
				Xs.AddUnique(Obstacle.Min.X-Part.Max.X-1);
				Xs.AddUnique(Obstacle.Max.X-Part.Min.X+1);
				Ys.AddUnique(Obstacle.Min.Y-Part.Max.Y-1);
				Ys.AddUnique(Obstacle.Max.Y-Part.Min.Y+1);
			}
		};
		const auto& FOH=O.FOH;
		const double Front=L.DeskX+FTSAVFOHStage::FrontX, Half=FOH.FootprintWidth()*.5;
		const double Rear=FOH.bEnabled ? Front-FOH.Depth-FOH.RearReach() : L.DeskX-112.;
		AddEdges(FBox2D(FVector2D(Rear,L.DeskY-Half-FOH.SideReach(true)),FVector2D(Front,L.DeskY+Half+FOH.SideReach(false))));
		double RearLimit=Range.Max.X;
		if (!L.Sections.IsEmpty())
		{
			FBox2D AudienceBounds(ForceInit);
			for (const auto& S:L.Sections)
			{
				const FVector2D Radius(S.Depth*.5,S.Width*.5);
				AudienceBounds+=FVector2D(S.Center)-Radius;
				AudienceBounds+=FVector2D(S.Center)+Radius;
			}
			AddEdges(AudienceBounds);
			RearLimit=AudienceBounds.Min.X-Bounds.Max.X;
		}
		for (const auto& Other:Occupied) AddEdges(Other);
		Xs.Sort([&](double A,double B){ return FMath::Abs(A-Target.X)<FMath::Abs(B-Target.X); });
		Ys.Sort([&](double A,double B){ return FMath::Abs(A-Target.Y)<FMath::Abs(B-Target.Y); });
		// Favor another position behind the last row over one in an audience aisle.
		const double AislePenalty=Floor.GetSize().SizeSquared()+(Target-Floor.GetCenter()).SizeSquared();
		double Best=TNumericLimits<double>::Max();
		for (double Row:Xs)
		{
			if (FMath::Square(Row-Target.X)>=Best) break;
			for (double Column:Ys)
			{
				const FVector2D XY(Row,Column);
				const double Distance=(XY-Target).SizeSquared()+(Row>RearLimit ? AislePenalty : 0.);
				if (Distance>=Best) break;
				if (Range.IsInsideOrOn(XY) && CameraFits(O,L,Deck,Parts,XY,Occupied))
				{
					Position=XY;
					Best=Distance;
					break;
				}
			}
		}
		return Best<TNumericLimits<double>::Max();
	}

	static void PlanCameras(const FTSAVEventOptions& O,FTSAVEventLayout& L,const FTSAVStagePlan& Deck)
	{
		if (!L.CameraCount) return;
		L.CameraPositions.SetNum(L.CameraCount);
		TArray<FBox2D> Occupied;
		// Show blocked pins in place for correction. Only unpinned cameras may move automatically.
		TArray<int32> Automatic;
		auto Place=[&](int32 I,const FCameraParts& Parts,FVector2D XY)
		{
			L.CameraPositions[I]=FVector(XY,FTSAVEventVideo::CameraHeight+O.Video.CameraRisers.FindRef(I));
			for (const auto& Part:Parts) Occupied.Add(Part.ShiftBy(XY));
		};
		for (int32 I=0;I<L.CameraCount;++I)
		{
			if (const auto* Pin=O.Video.CameraMoves.Find(I))
			{
				const auto Parts=CameraParts(O.Video,I);
				FString Why;
				if (Pin->ContainsNaN() || !CameraFits(O,L,Deck,Parts,*Pin,Occupied,&Why))
				{
					const FString Warning=FString::Printf(TEXT("Camera %d is blocked. %s Move or reset it in Camera map & risers."),I+1,*Why);
					L.CameraConflicts.Add(I,Warning);
					if (L.CameraError.IsEmpty()) L.CameraError=TEXT("Video  |  ")+Warning;
				}
				Place(I,Parts,Pin->ContainsNaN() ? FVector2D::ZeroVector : *Pin);
				L.MovedCameras.Add(I);
				continue;
			}
			Automatic.Add(I);
		}
		Automatic.StableSort([&](int32 A,int32 B){ return O.Video.OperatorStairs.Contains(A) && !O.Video.OperatorStairs.Contains(B); });
		for (int32 I:Automatic)
		{
			const auto Parts=CameraParts(O.Video,I);
			FVector2D XY;
			if (!CameraHome(O,L,Deck,Parts,I,Occupied,XY))
			{
				L.CameraError=FString::Printf(TEXT("Video  |  No clear space for camera position %d. Change stair sides, reduce positions or enlarge the room."),I+1);
				L.CameraPositions.Reset();
				L.MovedCameras.Reset();
				return;
			}
			Place(I,Parts,XY);
		}
	}

	static bool PlaceUplight(const FTSAVEventOptions& O, const FTSAVEventLayout& L, const FTSAVStagePlan& Deck,
		FVector2D XY, bool bSnap, FTSAVUplightPoint& Point, FString* Reason)
	{
		if (XY.ContainsNaN())
		{
			if (Reason) *Reason=TEXT("Choose a point on the floor.");
			return false;
		}
		const FBox2D Floor=UplightFloor(L);
		XY=Floor.GetClosestPointTo(XY);
		const bool Cloth=FacesCloth(L,XY.Y);
		const double Front=Cloth ? L.DrapeX-UplightInset : Floor.Max.X;
		if (bSnap && Cloth && XY.X<=L.DrapeX) XY.X=FMath::Min(XY.X,Front);
		if (!FloorClear(O,L,Deck,XY,Reason,bSnap ? EFloorItem::Cursor : EFloorItem::Light)) return false;

		// Project onto only one run. Near corners the closest wall owns the
		// fixture, so its coordinate along that wall stays under the cursor.
		const double Up=Front-XY.X, Down=XY.X-Floor.Min.X, Side=Floor.Max.Y-FMath::Abs(XY.Y);
		const double Gap=FMath::Min3(Up,Down,Side);
		const FVector Outward=Gap==Up ? FVector::ForwardVector : Gap==Down ? -FVector::ForwardVector :
			(XY.Y<0 ? -FVector::RightVector : FVector::RightVector);
		if (bSnap)
		{
			XY+=FVector2D(Outward)*Gap;
		if (!FloorClear(O,L,Deck,XY,Reason)) return false;
		}
		Point.Position=FVector(XY,0);
		Point.Outward=Outward;
		Point.bManual=true;
		return true;
	}

	static void ApplyUplightMoves(const FTSAVEventOptions& O, FTSAVEventLayout& L, const FTSAVStagePlan& Deck)
	{
		if (O.Rig.UplightMoves.IsEmpty()) return;
		const FBox2D Floor=UplightFloor(L);
		const auto Automatic=L.Uplights;
		for (int32 I=0; I<L.Uplights.Num(); ++I)
			if (const auto* UV=O.Rig.UplightMoves.Find(I))
			{
				const double Y=Floor.Min.Y+UV->Y*Floor.GetSize().Y;
				const double X=Floor.Min.X+UV->X*UplightRun(L,Floor,Y);
				PlaceUplight(O,L,Deck,FVector2D(X,Y),false,L.Uplights[I],nullptr);
			}

		// A resize can put lights on top of one another. Restore only conflicting
		// overrides, including any now occupying a restored automatic position.
		bool bRestored;
		do
		{
			bRestored=false;
			for (int32 I=0; I<L.Uplights.Num(); ++I)
			{
				auto& P=L.Uplights[I];
				if (!P.bManual) continue;
				for (int32 J=0; J<L.Uplights.Num(); ++J)
				{
					const auto& Q=L.Uplights[J];
					if (I==J || (Q.bManual && I<J)) continue;
					if (FVector::DistSquared(P.Position,Q.Position)<FMath::Square(UplightSpacing)-.001)
					{
						P=Automatic[I];
						bRestored=true;
						break;
					}
				}
			}
		} while (bRestored);
	}

	static FVector2D StageLip(const FTSAVEventLayout& L) { return FVector2D(-L.StageDepthCm*.5,0); }

	static bool ConfidenceFits(const FTSAVEventOptions& O,const FTSAVEventLayout& L,const FTSAVStagePlan& Deck,
		int32 Index,FVector2D XY,FString* Reason=nullptr)
	{
		const FVector2D Half=FVector2D(ATSAVConfidenceMonitor::SizeCm(O.Video.ConfidenceInches))*.5;
		const double Offset=StageLip(L).X-XY.X;
		const double Limit=L.ApronCm-(O.Preset==ETSAVEventPreset::Concert ? 100. : 0.);
		const auto Room=CameraFloor(L);
		if (XY.ContainsNaN() || Offset<Half.X+2. || Offset>Limit-Half.X ||
			!Room.IsInsideOrOn(XY-Half) || !Room.IsInsideOrOn(XY+Half))
		{
			if (Reason) *Reason=TEXT("Keep the whole display between the stage and the audience.");
			return false;
		}
		for (int32 I=0; I<L.ConfidencePositions.Num(); ++I)
		{
			const FVector& Other=L.ConfidencePositions[I];
			if (I!=Index && Other.X<0 && FMath::Abs(Other.X-XY.X)<Half.X*2.+5. && FMath::Abs(Other.Y-XY.Y)<Half.Y*2.+5.)
			{
				if (Reason) *Reason=TEXT("Leave space between the two monitors.");
				return false;
			}
		}
		return FloorClear(O,L,Deck,XY,Reason,EFloorItem::Confidence,Half);
	}

	static bool PlanConfidence(const FTSAVEventOptions& O,FTSAVEventLayout& L,const FTSAVStagePlan& Deck,FString& Message)
	{
		const auto& V=O.Video;
		if (!V.ConfidenceCount) return true;
		if (V.ConfidenceCount<0 || V.ConfidenceCount>2 || !FMath::IsFinite(V.ConfidenceInches) ||
			V.ConfidenceInches<32 || V.ConfidenceInches>85)
			return Fail(Message,TEXT("Video  |  Choose one or two confidence monitors, 32 to 85 inches."));
		const FVector2D Lip=StageLip(L);
		const auto Size=ATSAVConfidenceMonitor::SizeCm(V.ConfidenceInches);
		// Reserve manual placements first, retaining blocked pins so the map can fix or reset them.
		L.ConfidencePositions.Init(FVector::ZeroVector,V.ConfidenceCount);
		for (int32 I=0; I<V.ConfidenceCount; ++I)
		{
			if (V.ConfidenceOutput[I]<0 || V.ConfidenceOutput[I]>3)
				return Fail(Message,TEXT("Video  |  Choose a valid confidence monitor output."));
			if (const auto* Pin=V.ConfidenceMoves.Find(I))
			{
				if (Pin->ContainsNaN()) return Fail(Message,TEXT("Video  |  Reset the confidence monitor positions."));
				const auto XY=Lip+*Pin;
				FString Error;
				if (!ConfidenceFits(O,L,Deck,I,XY,&Error))
					L.ConfidenceConflicts.Add(I,FString::Printf(TEXT("Monitor %d. %s Move or reset it in Monitor map."),I+1,*Error));
				L.ConfidencePositions[I]=FVector(XY,O.FloorSurfaceCm());
				L.MovedConfidence.Add(I);
			}
		}
		for (int32 I=0; I<V.ConfidenceCount; ++I)
		{
			if (L.MovedConfidence.Contains(I)) continue;
			const double Span=FMath::Max(Size.Y*.5+20.,FMath::Min(155.,L.StageWidthCm*.14));
			const double Center=V.ConfidenceCount==1 ? 0. : (I ? Span : -Span);
			const double Range=FMath::Min(L.RoomWidthCm*.5,L.StageWidthCm*.5+Size.Y*.5);
			auto FindSpace=[&]()
			{
				// Leave a clear view of the lower bezel from a standing position behind the lectern.
				const double Clearance=FMath::Clamp(double(L.StageHeightCm),85.,130.);
				const double Limit=L.ApronCm-(O.Preset==ETSAVEventPreset::Concert ? 100. : 0.);
				const double Aim=FMath::Min(Limit-Size.X*.5,Size.X*.5+Clearance);
				for (int32 Row=0; Row*7.5<=Limit; ++Row)
				{
					const double Back=Aim+((Row+1)/2)*(Row%2 ? 15. : -15.);
					if (Back<Size.X*.5+2. || Back>Limit-Size.X*.5) continue;
					for (int32 J=0; J*5.<=Range+FMath::Abs(Center); ++J)
						for (int32 Sign:{-1,1})
						{
							const FVector2D XY(Lip.X-Back,Center+Sign*J*5.);
							if (FMath::Abs(XY.Y)>Range || !ConfidenceFits(O,L,Deck,I,XY)) continue;
							L.ConfidencePositions[I]=FVector(XY,O.FloorSurfaceCm());
							return true;
						}
				}
				return false;
			};
			if (!FindSpace())
				return Fail(Message,TEXT("Video  |  No clear space for confidence monitors. Reduce size or count, or change the stage stairs."));
		}
		return true;
	}

	static bool PlanFloorEquipment(const FTSAVEventOptions& O, FTSAVEventLayout& L, const FTSAVStagePlan& Deck, FString& Message)
	{
		if (!HasUplights(O)) { PlanCameras(O,L,Deck); return true; }
		const int32 N=O.Rig.UplightCount;
		const FBox2D Floor=UplightFloor(L);
		const double W=Floor.GetSize().Y;
		double X=Floor.Max.X, D=Floor.GetSize().X;
		const double ClothX=L.DrapeX-UplightInset;
		// Wrap the wash around visible surfaces. Leave the LED face and its supports
		// clear, including when the screen is the only upstage scenic element.
		const double CenterGap=L.BackdropBounds.IsValid ?
			FMath::Max(FMath::Abs(L.BackdropBounds.Min.Y),FMath::Abs(L.BackdropBounds.Max.Y))+30. : 0.;
		const double ClothHalf=FMath::Max(0.,L.DrapeWidth*.5-CenterGap);
		// Ground drape end plates extend 23 cm sideways. Keep wall fixtures clear
		// of them, and bring both side runs forward for a full-width curtain.
		const double Blocked=FMath::Max(CenterGap,O.bDrape ? L.DrapeWidth*.5+50. : 0.);
		const double Wing=FMath::Max(0.,W*.5-Blocked);
		if (O.bDrape && Wing==0.)
		{
			const double SideStart=ClothX-UplightPad;
			D-=X-SideStart;
			X=SideStart;
		}
		const double Walls=2.*(Wing+D)+W;
		const int32 WallCapacity=FMath::FloorToInt32(Walls/UplightSpacing);
		int32 ClothCapacity=0;
		TArray<double> GroundSlots;
		if (O.bDrape && O.Drape.bFlown)
			ClothCapacity=CenterGap>0. ? 2*FMath::FloorToInt32(ClothHalf/UplightSpacing) :
				FMath::Max(1,FMath::FloorToInt32(2.*ClothHalf/UplightSpacing));
		else if (O.bDrape && ClothHalf>0.)
		{
			// At a one-foot setback the housings share the depth of the ground
			// plates. Space the available positions between consecutive uprights.
			const int32 Bays=DrapeBays(O,L);
			const double Bay=double(L.DrapeWidth)/Bays;
			const int32 Slots=1+FMath::FloorToInt32((Bay-2.*PlateClearance)/UplightSpacing);
			for (int32 B=0; B<Bays; ++B)
				for (int32 K=0; K<Slots; ++K)
				{
					const double Y=(B-(Bays-1)*.5)*Bay+(K-(Slots-1)*.5)*UplightSpacing;
					if (FMath::Abs(Y)>=CenterGap) GroundSlots.Add(Y);
				}
			ClothCapacity=GroundSlots.Num();
		}
		if (N>WallCapacity+ClothCapacity) return Fail(Message,FString::Printf(TEXT("Lighting  |  Reduce uplights to %d or enlarge the room to give each light space."),
			WallCapacity+ClothCapacity));
		// Allocate proportionally, reserving a light for each exposed cloth run
		// even in a ballroom where the normal perimeter pitch exceeds the stage width.
		const double Cloth=ClothCapacity ? 2.*ClothHalf : 0.;
		const int32 MinCloth=FMath::Min3(N,ClothCapacity,CenterGap>0 ? 2 : 1);
		const int32 MaxCloth=FMath::Min(N,ClothCapacity);
		int32 OnCloth=FMath::Clamp(FMath::RoundToInt32(N*Cloth/(Walls+Cloth)),FMath::Max(MinCloth,N-WallCapacity),MaxCloth);
		if (CenterGap>0 && OnCloth>1 && OnCloth%2) OnCloth+=(OnCloth<MaxCloth ? 1 : -1);
		const double WallPitch=Walls/FMath::Max(1,N-OnCloth);
		const int32 BeforeCloth=FMath::FloorToInt32(Wing/WallPitch+.5);
		L.UplightPitchCm=(Walls+Cloth)/N;
		L.Lights+=N;
		// Clockwise order is also the DMX chain order. With no upstage obstruction
		// this is the original, uniformly spaced closed rectangle.
		for (int32 I=0; I<N; ++I)
		{
			FTSAVUplightPoint Point;
			if (I>=BeforeCloth && I<BeforeCloth+OnCloth)
			{
				const int32 Index=I-BeforeCloth;
				double Y=(Index+.5)*Cloth/OnCloth-ClothHalf;
				if (!GroundSlots.IsEmpty())
				{
					// Pick matching positions on both sides of the center line.
					const int32 FromEdge=FMath::Min(Index,OnCloth-1-Index);
					const int32 Slot=FMath::FloorToInt32((FromEdge+.5)*ClothCapacity/OnCloth);
					Y=GroundSlots[Index==FromEdge ? Slot : ClothCapacity-1-Slot];
				}
				else if (CenterGap>0.) Y=OnCloth==1 ? -CenterGap-ClothHalf*.5 : Y+FMath::Sign(Y)*CenterGap;
				Point.Position=FVector(ClothX,Y,0);
				Point.Outward=FVector::ForwardVector;
			}
			else
			{
				const double S=I<BeforeCloth ? (I+.5)*WallPitch : (I-OnCloth+.5)*WallPitch+W-2.*Wing;
				if (S<W) {Point.Position=FVector(X,S-W*.5,0);Point.Outward=FVector::ForwardVector;}
				else if (S<W+D) {Point.Position=FVector(X-(S-W),W*.5,0);Point.Outward=FVector::RightVector;}
				else if (S<W*2+D) {Point.Position=FVector(X-D,W*.5-(S-W-D),0);Point.Outward=-FVector::ForwardVector;}
				else {Point.Position=FVector(X-D+(S-2*W-D),-W*.5,0);Point.Outward=-FVector::RightVector;}
			}
			switch (O.Rig.UplightColor)
			{
			case 1: Point.Color=FLinearColor(1,.57f,.24f); break;
			case 2: Point.Color=FLinearColor(.045f,.62f,1); break;
			case 3: Point.Color=FLinearColor(.36f,.045f,1); break;
			case 4: Point.Color=FLinearColor(1,.035f,.24f); break;
			case 5: Point.Color=FLinearColor::White; break;
			default:
			{
				const auto Look=!O.bAdvanced || O.Rig.Look==ETSAVEventLook::Automatic ?
					(O.Preset==ETSAVEventPreset::Banquet ? ETSAVEventLook::Amber :
					O.Preset==ETSAVEventPreset::Concert ? ETSAVEventLook::CyanPink : ETSAVEventLook::Automatic) : O.Rig.Look;
				switch(Look)
				{
				case ETSAVEventLook::Daylight: Point.Color=FLinearColor::White; break;
				case ETSAVEventLook::Amber: Point.Color=FLinearColor(1,.28f,.055f); break;
				case ETSAVEventLook::Indigo: Point.Color=FLinearColor(.32f,.05f,1); break;
				case ETSAVEventLook::CyanPink: Point.Color=I%2 ? FLinearColor(1,.034f,.23f) : FLinearColor(.03f,.63f,1); break;
				default: Point.Color=O.Preset==ETSAVEventPreset::Worship ? FLinearColor(.18f,.3f,1) : FLinearColor(.05f,.5f,1); break;
				}
				break;
			}
			}
			L.Uplights.Add(Point);
		}
		ApplyUplightMoves(O,L,Deck);
		PlanCameras(O,L,Deck);
		// Keep a wall reference for imported-room remapping. Its distance and height
		// must never change the pan or tilt of an individual uplight.
		for (auto& Point:L.Uplights)
		{
			const bool Curtain=Point.Outward.X>0 && FacesCloth(L,Point.Position.Y);
			auto& Target=Point.SurfaceTarget;
			Target=Point.Position;
			Target.Z=Curtain ? O.Drape.Bottom()+O.Drape.Height*.5 : FMath::Min(225.,L.WallHeightCm*.75);
			if (Point.Outward.X<0) Target.X=Floor.Min.X-UplightInset;
			else if (Point.Outward.X>0) Target.X=Curtain ? L.DrapeX : Floor.Max.X+UplightInset;
			else Target.Y=Point.Outward.Y*L.RoomWidthCm*.5;
		}
		return true;
	}

	static bool PlanProduction(const FTSAVEventOptions& Options, FTSAVEventLayout& Layout, FString& Message)
	{
		const auto& Video = Options.Video;
		const auto& Audio = Options.Audio;
		const auto& Rig = Options.Rig;
		if (Options.bLighting)
		{
			if (Rig.Front < 0 || Rig.Rear < 0 || Rig.Front > 24 || Rig.Rear > 24 || (!Rig.bPerimeter && Rig.Front + Rig.Rear == 0))
				return Fail(Message,TEXT("Lighting  |  Use 0 to 24 per truss. Include at least one light or enable room uplights."));
			if (Rig.bPerimeter && (Rig.UplightCount<1 || Rig.UplightCount>128 || Rig.UplightColor<0 || Rig.UplightColor>5))
				return Fail(Message,TEXT("Lighting  |  Choose an uplight model, color and a total from 1 to 128."));
			if (Rig.StartUniverse < 1 || Rig.StartUniverse > 63990 || Rig.StartAddress < 1 || Rig.StartAddress > 512)
				return Fail(Message,TEXT("Lighting  |  Specify a starting universe from 1 to 63,990 and address from 1 to 512."));
			if (!PlanPatch(Rig,Layout,Message)) return false;
			if (!FMath::IsFinite(Rig.TrimCm) || Rig.TrimCm < 350 || Rig.TrimCm > 1800 || Rig.LevelPercent < 1 || Rig.LevelPercent > 200)
				return Fail(Message,FString::Printf(TEXT("Lighting  |  Set trim to %s to %s and relative brightness to 1 to 200%%."),
			*TSAVUnits::Length(350),*TSAVUnits::Length(1800)));
			Layout.Lights = Rig.Front + Rig.Rear;
			if (Layout.Lights) Layout.WallHeightCm=FMath::Max(Layout.WallHeightCm,Rig.TrimCm+90.f);
		}
		if (Options.bVideo && !Video.bProjection)
		{
			if (Video.bFlown && Video.bUseFantekTowers)
				return Fail(Message,TEXT("Video  |  Choose towers or flown supports for the wall."));
			if (Video.Columns<1 || Video.Columns>64 || Video.Rows<1 || Video.Rows>64)
				return Fail(Message,TEXT("Video  |  Use 1 to 64 columns and rows per wall."));
			if (Video.PixelsX<1 || Video.PixelsX>8192 || Video.PixelsY<1 || Video.PixelsY>8192)
				return Fail(Message,TEXT("Video  |  Enter 1 to 8,192 pixels per cabinet in each direction."));
			if (!FMath::IsFinite(Video.WidthMm) || !FMath::IsFinite(Video.HeightMm) || Video.WidthMm<100 || Video.WidthMm>3000 ||
				Video.HeightMm<100 || Video.HeightMm>3000 || !FMath::IsFinite(Video.BottomCm) || Video.BottomCm<0 || Video.BottomCm>2000)
				return Fail(Message,FString::Printf(TEXT("Video  |  Use %s to %s per panel edge and 0 to %s from floor to wall bottom."),
			*TSAVUnits::Length(10),*TSAVUnits::Length(300),*TSAVUnits::Length(2000)));
			if (!FMath::IsFinite(Video.PanelWatts) || Video.PanelWatts<1 || Video.PanelWatts>10000 ||
				!FMath::IsFinite(Video.PanelPowerFactor) || Video.PanelPowerFactor<.01f || Video.PanelPowerFactor>1 ||
				!FMath::IsFinite(Video.CircuitVolts) || Video.CircuitVolts<1 || Video.CircuitVolts>1000 ||
				Video.PanelsPerCircuit<1 || Video.PanelsPerCircuit>4096)
				return Fail(Message,TEXT("Video  |  Use 1 to 10,000 W, 0.01 to 1 power factor, 1 to 1,000 V and 1 to 4,096 panels per circuit."));
			Layout.ScreenWidthCm=Video.WidthMm*.1f*Video.Columns;
			Layout.ScreenHeightCm=Video.HeightMm*.1f*Video.Rows;
			const float Header=Video.bUseFantekTowers ? 95.f : Video.bFlown ? 135.f : 0.f;
			Layout.WallHeightCm=FMath::Max(Layout.WallHeightCm,(Header>0 ? Video.BottomCm : 0)+Layout.ScreenHeightCm+Header);
		}
		if (!Options.bAudio) return true;
		if (Audio.MainPerSide<1 || Audio.MainPerSide>32 || Audio.SubsPerSide<0 || Audio.SubsPerSide>6 ||
			Audio.Monitors<0 || Audio.Monitors>12 || Audio.Fills<0 || Audio.Fills>12 || Audio.RackUnits<0 || Audio.RackUnits>16)
			return Fail(Message,TEXT("Audio  |  Allow 1 to 32 mains and 0 to 6 subs per side, up to 12 fills or monitors and 16 rack units."));
		if (!FMath::IsFinite(Audio.ToeInDeg) || FMath::Abs(Audio.ToeInDeg)>90 ||
			Audio.ActivePick()<0 || Audio.ActivePick()>FTSAVAudioCatalog::PickHoles)
			return Fail(Message,TEXT("Audio  |  Use -90 to +90 degrees of toe-in and select a listed fly bracket point."));
		if (!FTSAVAudioCatalog::Valid(Audio.MainPerSide,Audio.SplayDeg,Audio.EffectiveTiltDeg(),Audio.JointAnglesDeg) ||
			(Audio.bFlown && (!FMath::IsFinite(Audio.TopCm) || Audio.TopCm<150 || Audio.TopCm>3000)))
			return Fail(Message,FString::Printf(TEXT("Audio  |  Use 0 to 15 deg per joint, -45 to 75 deg tilt and a total down angle up to 85 deg. Set flown height to %s to %s."),
			*TSAVUnits::Length(150),*TSAVUnits::Length(3000)));
		const auto* Main=FTSAVAudioCatalog::Find(Audio.Main);
		const auto* Sub=FTSAVAudioCatalog::Find(Audio.Sub);
		const auto* Monitor=FTSAVAudioCatalog::Find(Audio.Monitor);
		const auto* Fill=FTSAVAudioCatalog::Find(Audio.Fill);
		const auto* Rack=FTSAVAudioCatalog::Find(Audio.Rack);
		if (!Main || (Audio.SubsPerSide && !Sub) || (Audio.Monitors && !Monitor) || (Audio.Fills && !Fill) || (Audio.RackUnits && !Rack))
			return Fail(Message,TEXT("Audio  |  Choose a listed cabinet for each active position."));
		const FVector ArraySize=MainFootprint(*Main,Audio);
		const FVector Subs=Audio.SubsPerSide ? FTSAVAudioCatalog::SizeCm(*Sub,Audio.SubsPerSide) : FVector::ZeroVector;
		if (Audio.bFlown && Audio.TopCm-ArraySize.Z<Subs.Z+15)
			return Fail(Message,TEXT("Audio  |  The flown array would hit the floor or subs. Raise the top or use fewer boxes."));
		Layout.WingCm=FMath::Max(Layout.WingCm, static_cast<float>(FMath::Max(ArraySize.Y,Subs.Y)+45));
		Layout.WallHeightCm=FMath::Max(Layout.WallHeightCm,static_cast<float>((Audio.bFlown ? Audio.TopCm : ArraySize.Z+Subs.Z)+60));
		Layout.AudioCount=2*(Audio.MainPerSide + Audio.SubsPerSide) + Audio.Monitors + Audio.Fills + Audio.RackUnits;
		return true;
	}
}

const TCHAR* FTSAVEventBuilder::FormatName(ETSAVEventPreset Preset, int32 Index)
{
	return Preset<=ETSAVEventPreset::Banquet && Index>=0 && Index<FormatCount
		? TSAVEvent::Formats[int32(Preset)][Index].Name : TEXT("Choose format");
}

int32 FTSAVEventBuilder::SeatsPerTable(ETSAVEventPiece Kind)
{
	switch (Kind)
	{
	case ETSAVEventPiece::Rounds: case ETSAVEventPiece::Communal: return 8;
	case ETSAVEventPiece::Cabaret: return 6;
	case ETSAVEventPiece::Classroom: return 1;
	default: return 0;
	}
}

namespace TSAVEvent
{
	static FTSAVStageSpec StageSpec(const FTSAVEventOptions& Options, const FTSAVEventLayout& Layout)
	{
		auto Spec = Options.Stage;
		Spec.Width = Layout.StageWidthCm;
		Spec.Depth = Layout.StageDepthCm;
		Spec.Height = Layout.StageHeightCm;
		return Spec;
	}

	// Reserve every front stair opening for access. Spread fills and wedges
	// across the remaining spans, keeping the equipment centers off the rails.
	static bool FrontPositions(const TArray<FTSAVStagePlan::FRun>& Stairs, float Width, float BoxWidth,
		int32 Count, TArray<float>& Result)
	{
		if (!Count) return true;
		const float Step=BoxWidth+8;
		TArray<FVector2f> Gaps;
		Gaps.Emplace(-Width*.5f,Width*.5f);
		for (const auto& S : Stairs)
		{
			if (S.Edge!=0) continue;
			const float Left=S.Offset-S.Length*.5f-6, Right=S.Offset+S.Length*.5f+6;
			for (int32 I=Gaps.Num()-1; I>=0; --I)
			{
				const auto Gap=Gaps[I];
				if (Gap.Y<=Left || Gap.X>=Right) continue;
				Gaps.RemoveAt(I);
				if (Gap.X<Left) Gaps.Emplace(Gap.X,Left);
				if (Gap.Y>Right) Gaps.Emplace(Right,Gap.Y);
			}
		}
		Gaps.Sort([](FVector2f A,FVector2f B){return A.X<B.X;});
		TArray<int32> Assigned;
		Assigned.Init(0,Gaps.Num());
		for (int32 N=0; N<Count; ++N)
		{
			int32 Best=INDEX_NONE;
			float Available=0;
			for (int32 I=0; I<Gaps.Num(); ++I)
			{
				const float Span=(Gaps[I].Y-Gaps[I].X)/(Assigned[I]+1);
				if (Span>=Step && Span>Available) { Best=I; Available=Span; }
			}
			if (Best==INDEX_NONE) return false;
			++Assigned[Best];
		}
		for (int32 I=0; I<Gaps.Num(); ++I)
			for (int32 J=0; J<Assigned[I]; ++J)
				Result.Add(FMath::Lerp(Gaps[I].X,Gaps[I].Y,(J+.5f)/Assigned[I]));
		return true;
	}

	static FTSAVF34Settings TrussSpec(const FTSAVEventOptions& Options)
	{
		if(Options.bAdvanced) return Options.Truss;
		// Reuse the standard two-pick preset for quick starts inside a measured room.
		return Options.RoomImport.HasRoomBounds() ? FTSAVDrapeSpec().HeaderRig : FTSAVF34Settings{};
	}

	static float LightingTrim(const FTSAVEventOptions& Options,const FTSAVEventLayout& Layout)
	{
		if(Options.bAdvanced)return Options.Rig.TrimCm;
		const float Default=Layout.StageHeightCm+540.f;
		return Options.RoomImport.HasRoomBounds()?FMath::Min(Default,Layout.WallHeightCm-95.f):Default;
	}

	static bool PlanBackdrop(const FTSAVEventOptions& Options, FTSAVEventLayout& L, const FBox& Face, FString& Message)
	{
		const auto& B=Options.Backdrop;
		if (!B.bEnabled) return true;
		// At yaw 180, local Min.X is the rearmost surface. Align the whole
		// cabinet envelope, including curved ends and any asymmetric openings.
		const FVector Size=Face.GetSize(), Center=Face.GetCenter();
		L.BackdropFaceWidthCm=Size.Y;
		L.BackdropFaceHeightCm=Size.Z;
		if (B.bFlown && !ATSAVBackdropWall::ValidateHeader(B.HeaderRig,Size.Y,Message)) return false;
		const double Edge=L.StageDepthCm*.5;
		const float Rear=Options.StageImport.Empty() ? FTSAVStagePlan::RearReach(Options.Stage) : 0.f;
		const double Landing=Rear>0 ? Rear+100. : 0.;
		const double Front=B.OnDeck() ? Edge-B.SetbackCm-Size.X : Edge+Landing+B.SetbackCm;
		const double Bottom=L.StageHeightCm+(B.OnDeck() ? 0 : B.BottomCm);
		const double Top=Bottom+Size.Z;
		const double HalfDepth=B.bUseFantekTowers ? FMath::Max(31.,Size.X*.5) : Size.X*.5;
		const double MidX=Front+HalfDepth;
		L.BackdropLocation=FVector(MidX+Center.X,Center.Y,Bottom-Face.Min.Z);
		for(auto& P:L.BackdropPath) P=FVector2D(L.BackdropLocation.X-P.X,L.BackdropLocation.Y-P.Y);
		const double Width=B.bUseFantekTowers ? FMath::Max(225.,Size.Y*.4+108.5) : 0.;
		double HalfSpan=FMath::Max(Width,Size.Y*.5+(B.bUseFantekTowers ? 25. : 0.));
		if(B.bFlown)
		{
			const double Span=ATSAVF34Rig::SizeCm(B.HeaderRig,Size.Y).Y;
			const double MotorReach=B.HeaderRig.Picks==1 ? 27. : Span*(.5-B.HeaderRig.EndInsetPercent*.01)+27.;
			HalfSpan=FMath::Max3(HalfSpan,Span*.5,MotorReach);
		}
		const double Back=B.bUseFantekTowers ? (Top+55.>800. ? 181. : 146.) : B.bFlown ? 25. : 0.;
		const double TopZ=B.bFlown ? Top+ATSAVBackdropWall::PickRiseCm+2. : B.bUseFantekTowers ? FMath::Max(205.,Top+95.) : Top;
		L.BackdropBounds=FBox(FVector(MidX-FMath::Max(HalfDepth,B.bFlown?25.:0.),-HalfSpan,B.bUseFantekTowers?0.:Bottom),
			FVector(MidX+FMath::Max(Size.X*.5,Back),HalfSpan,TopZ));
		L.UpstageCm=FMath::Max(L.UpstageCm,float(L.BackdropBounds.Max.X-Edge)+55.f);
		L.WallHeightCm=FMath::Max(L.WallHeightCm,float(TopZ)+35.f);
		if(Options.bVideo)
			L.WingCm=FMath::Max(L.WingCm,float(HalfSpan)-L.StageWidthCm*.5f+35.f+Options.Video.SideOffsetCm);
		++L.ScreenCount;
		return true;
	}

	// The same sections drive both arena preview and instanced geometry.
	static bool PlanAudience(const FTSAVEventOptions& Options, FTSAVEventLayout& Layout, float StageSpan, float RoomWidth, float RoomDepth, FString& Message)
	{
		const auto& Format = Formats[int32(Options.Preset)][Options.Format];
		Layout.Seating = Format.Kind;
		const int32 PerTable = FTSAVEventBuilder::SeatsPerTable(Format.Kind);
		const int32 Capacity = FMath::Max(1,PerTable);
		const int32 Units = (Options.Guests+Capacity-1)/Capacity;
		Layout.Tables = PerTable ? Units : 0;
		const auto Spacing = Pitch(Format.Kind);
		const auto& Rules = Options.Seating;
		if (Rules.bCustom && !Rules.bManual)
		{
			if (Rules.MaxAcross<1 || Rules.MaxAcross>FTSAVEventBuilder::MaxGuests ||
				Rules.RowsPerBlock<1 || Rules.RowsPerBlock>FTSAVEventBuilder::MaxGuests)
				return Fail(Message,TEXT("Room  |  Enter a block width and row count between 1 and 20,000."));
			if (!FMath::IsFinite(Rules.AisleWidthCm) || Rules.AisleWidthCm<1.f || Rules.AisleWidthCm>100000.f)
				return Fail(Message,TEXT("Room  |  Enter a positive aisle width that fits the venue."));
		}
		const int32 BankWidth = Rules.bCustom ? Rules.MaxAcross : (Capacity>1 ? 5 : 18);
		const int32 BankRows = Rules.bCustom ? Rules.RowsPerBlock : RowsPerBank;
		const float AisleCm = Rules.bCustom ? Rules.AisleWidthCm : CrossAisle;
		const float CenterCm = Rules.bCustom ? AisleCm : Format.CenterAisle;
		// Reserve a rear work area only in auto depth mode. Fixed rooms use the available floor.
		float CameraSpace=0;
		if (RoomDepth<=0 && Layout.CameraCount>0)
		{
			using V=FTSAVEventVideo;
			float Longest=0, Span=0;
			for (int32 I=0; I<Layout.CameraCount; ++I)
			{
				Span+=154;
				if (const auto* Side=Options.Video.OperatorStairs.Find(I))
				{
					const float Rise=Options.Video.CameraRisers.FindRef(I);
					if (!FMath::IsFinite(Rise) || Rise<15 || Rise>V::MaxRise) continue;
					const float Run=V::Tread*V::StairSteps(Rise);
					Longest=FMath::Max(Longest,V::RiserSide+(*Side==0 ? Run : 0));
					if (*Side) Span+=Run;
				}
			}
			const float Available=FMath::Max(154.f,(RoomWidth>0 ? RoomWidth : StageSpan)-150.f);
			CameraSpace=Longest+(FMath::CeilToInt(Span/Available)-1)*(154.f+Longest);
		}
		const float Clearances = CameraSpace + Layout.UpstageCm + Layout.ApronCm + (Options.HasVideo() ? RearClearance : 305.f) + Options.FOH.ExtraDepth()
			+ Options.ExtraRearCm + RearGap(Options);
		if (Rules.bManual)
		{
			Layout.Columns=Layout.Rows=Layout.Tables=0;
			Layout.RoomWidthCm=RoomWidth>0 ? RoomWidth : FMath::Max(StageSpan,2000.f);
			Layout.RoomDepthCm=RoomDepth>0 ? RoomDepth : Clearances+Layout.StageDepthCm+1200.f;
			if (Layout.RoomDepthCm<Clearances+Layout.StageDepthCm)
				return Fail(Message,TEXT("Allow more depth for the stage and production areas."));
			return true;
		}
		const auto WidthFor = [&](int32 Columns)
		{
			// Reserve both halves even with an odd guest count so the aisle stays on center.
			const int32 Places = Rules.bCustom && Columns>1 ? Columns+Columns%2 : Columns;
			const int32 Gaps = ((Places+1)/2-1)/BankWidth + FMath::Max(0,(Places/2-1)/BankWidth);
			return 2.f*FMath::Max(120.f,AisleCm) + Spacing.X*Places + (Places>1 ? CenterCm : 0) + Gaps*AisleCm;
		};
		const auto RequiredDepth = [&](int32 Rows)
		{
			return Clearances + Layout.StageDepthCm + Spacing.Y*Rows + (Rows-1)/BankRows*AisleCm;
		};
		const float LimitWidth = RoomWidth>0 ? RoomWidth : 100000.f;
		const float LimitDepth = RoomDepth>0 ? RoomDepth : 100000.f;
		int32 MaxColumns = FMath::Min(Units,FMath::FloorToInt(LimitWidth/Spacing.X));
		while (MaxColumns>0 && WidthFor(MaxColumns)>LimitWidth) --MaxColumns;
		if (!MaxColumns) return Fail(Message,TEXT("Room  |  The audience needs more width. Try automatic sizing."));
		const int32 Target = FMath::CeilToInt(FMath::Sqrt(Units*Spacing.Y*1.12f/Spacing.X));
		Layout.Columns = FMath::Clamp(Target,1,MaxColumns);
		Layout.Rows = (Units+Layout.Columns-1)/Layout.Columns;
		while (RequiredDepth(Layout.Rows)>LimitDepth && Layout.Columns<MaxColumns)
		{
			++Layout.Columns;
			Layout.Rows = (Units+Layout.Columns-1)/Layout.Columns;
		}
		if (Rules.bCustom && Layout.Columns%2 && Layout.Columns<MaxColumns)
		{
			++Layout.Columns;
			Layout.Rows = (Units+Layout.Columns-1)/Layout.Columns;
		}
		if (RequiredDepth(Layout.Rows)>LimitDepth)
			return Fail(Message,FString::Printf(TEXT("Room  |  Allow %s of depth, widen the venue or use Auto."),
				*TSAVUnits::Length(RequiredDepth(Layout.Rows))));
		Layout.RoomWidthCm = RoomWidth>0 ? RoomWidth :
			100.f*FMath::CeilToFloat(FMath::Max(StageSpan,WidthFor(Layout.Columns))/100.f);
		Layout.RoomDepthCm = RoomDepth>0 ? RoomDepth :
			100.f*FMath::CeilToFloat(RequiredDepth(Layout.Rows)/100.f);
		const float Front = -Layout.StageDepthCm*.5f-Layout.ApronCm;
		const int32 HalfRow = (Layout.Columns+1)/2;
		const int32 BanksPerSide = (HalfRow+BankWidth-1)/BankWidth;
		// Each saved scenery actor holds up to 1,500 guests. Tall blocks can use
		// adjacent actors without inserting an extra aisle at their shared edge.
		const int32 BatchRows = 1500/(FMath::Min(BankWidth,HalfRow)*Capacity);
		int32 Remaining = Options.Guests;
		for (int32 First=0; First<Layout.Rows;)
		{
			// Separate the partial final row or table, centered on the main aisle.
			const int32 Cols = FMath::Min(Layout.Columns,(Remaining+Capacity-1)/Capacity);
			const int32 Rows = FMath::Clamp(Remaining/(Layout.Columns*Capacity),1,FMath::Min(BatchRows,BankRows-First%BankRows));
			const float X = Front-(First+Rows*.5f)*Spacing.Y-(First/BankRows)*AisleCm;
			const int32 AlignedCols = Rules.bCustom ? Layout.Columns : Cols;
			const float Gap = AlignedCols>1 ? CenterCm*.5f : 0;
			const float Shift = !Rules.bCustom && Cols%2 ?
				(Spacing.X+(Cols>1 && (Cols/2)%BankWidth==0 ? AisleCm : 0))*.5f : (AlignedCols==1 ? Spacing.X*.5f : 0.f);
			for (int32 Side : {-1,1})
			{
				const int32 Half = (Cols+(Side<0 ? 1 : 0))/2;
				for (int32 Start=0, Bank=0; Start<Half; ++Bank)
				{
					// Balance the blocks on each side. Keep the same breaks in a short final row.
					const int32 End = Rules.bCustom ? ((Bank+1)*HalfRow+BanksPerSide-1)/BanksPerSide : Start+BankWidth;
					const int32 Span = FMath::Min(End,Half)-Start;
					const float Y = Shift+Side*(Gap+(Start+Span*.5f)*Spacing.X+Bank*AisleCm);
					const int32 Qty = FMath::Min(Remaining,Span*Rows*Capacity);
					Layout.Sections.Add(FTSAVAudienceSection{FVector(X,Y,0), Span*Spacing.X, Rows*Spacing.Y, Qty, Span, First+1});
					Remaining-=Qty;
					Start+=Span;
				}
			}
			First+=Rows;
		}
		return Remaining==0;
	}
}

const TArray<FTSAVEventBuilder::FLightOption>& FTSAVEventBuilder::LightOptions(bool bFloor)
{
	static TSAVEvent::FWizardCatalog Catalog;
	if (Catalog.Truss.IsEmpty())
		if (const auto* Source=Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad()))
			Catalog.Init(*Source);
	return bFloor ? Catalog.Floor : Catalog.Truss;
}

bool FTSAVEventBuilder::MoveConfidence(FTSAVEventOptions& Options,const FTSAVEventLayout& Layout,int32 Index,
	FVector2D WorldXY,FString* Reason)
{
	using namespace TSAVEvent;
	if (Reason) Reason->Reset();
	if (!Layout.ConfidencePositions.IsValidIndex(Index)) return false;
	FTSAVStagePlan Deck;
	FString Error;
	if (Options.StageImport.Empty() && !Deck.Build(StageSpec(Options,Layout),Error,TSAVUnits::Feet()))
	{
		if (Reason) *Reason=Error;
		return false;
	}
	if (!ConfidenceFits(Options,Layout,Deck,Index,WorldXY,Reason)) return false;
	Options.Video.ConfidenceMoves.Add(Index,WorldXY-StageLip(Layout));
	return true;
}

bool FTSAVEventBuilder::MoveCamera(FTSAVEventOptions& Options, const FTSAVEventLayout& Layout, int32 Index,
	FVector2D WorldXY, FString* Reason)
{
	using namespace TSAVEvent;
	if (Reason) Reason->Reset();
	const auto Floor=CameraFloor(Layout);
	if (!Options.HasVideo() || !Layout.CameraPositions.IsValidIndex(Index) || WorldXY.ContainsNaN() || !Floor.IsInsideOrOn(WorldXY))
	{
		if (Reason) *Reason=TEXT("Choose a camera position inside the room.");
		return false;
	}
	TArray<FBox2D> Occupied;
	for (int32 I=0; I<Layout.CameraPositions.Num(); ++I)
		if (I!=Index)
			for (const auto& Part:CameraParts(Options.Video,I))
				Occupied.Add(Part.ShiftBy(FVector2D(Layout.CameraPositions[I])));
	FTSAVStagePlan Deck;
	FString Error;
	if (Options.StageImport.Empty() && !Deck.Build(StageSpec(Options,Layout),Error,TSAVUnits::Feet()))
	{
		if (Reason) *Reason=Error;
		return false;
	}
	if (!CameraFits(Options,Layout,Deck,CameraParts(Options.Video,Index),WorldXY,Occupied,Reason)) return false;
	Options.Video.CameraMoves.Add(Index,WorldXY);
	return true;
}

bool FTSAVEventBuilder::MoveUplight(FTSAVEventOptions& Options, const FTSAVEventLayout& Layout, int32 Index,
	FVector2D WorldXY, bool bSnap, FString* Reason)
{
	using namespace TSAVEvent;
	if (Reason) Reason->Reset();
	if (!HasUplights(Options) || !Layout.Uplights.IsValidIndex(Index) || Index>=Options.Rig.UplightCount)
	{
		if (Reason) *Reason=TEXT("Choose an active perimeter light.");
		return false;
	}
	FTSAVStagePlan Deck;
	FString Error;
	if (Options.StageImport.Empty() && !Deck.Build(StageSpec(Options,Layout),Error,TSAVUnits::Feet()))
	{
		if (Reason) *Reason=Error;
		return false;
	}
	auto Candidate=Layout.Uplights[Index];
	if (!PlaceUplight(Options,Layout,Deck,WorldXY,bSnap,Candidate,Reason)) return false;
	for (int32 I=0; I<Layout.Uplights.Num(); ++I)
	{
		if (I==Index || FVector::DistSquared(Candidate.Position,Layout.Uplights[I].Position)>=FMath::Square(UplightSpacing)) continue;
		if (Reason) *Reason=FString::Printf(TEXT("Leave at least %s between lights."),*TSAVUnits::Length(UplightSpacing));
		return false;
	}
	const FBox2D Floor=UplightFloor(Layout);
	const FVector2D Span(UplightRun(Layout,Floor,Candidate.Position.Y),Floor.GetSize().Y);
	Options.Rig.UplightMoves.Add(Index,(FVector2D(Candidate.Position)-Floor.Min)/Span);
	return true;
}

int32 FTSAVEventBuilder::UplightModelCount() { return LightOptions(true).Num(); }
const TCHAR* FTSAVEventBuilder::UplightModelName(int32 Index)
{
	const auto& Options=LightOptions(true);
	return Options.IsValidIndex(Index) ? *Options[Index]->Name : TEXT("Choose uplight");
}

int32 FTSAVEventBuilder::LightModelCount() { return LightOptions(false).Num(); }
const TCHAR* FTSAVEventBuilder::LightModelName(int32 Index)
{
	const auto& Options=LightOptions(false);
	return Options.IsValidIndex(Index) ? *Options[Index]->Name : TEXT("Choose fixture");
}

bool FTSAVEventBuilder::Plan(const FTSAVEventOptions& Options, FTSAVEventLayout& Layout, FString& Message)
{
	using namespace TSAVEvent;
	Layout = {};
	if (static_cast<uint8>(Options.Preset) > static_cast<uint8>(ETSAVEventPreset::Banquet))
		return Fail(Message, TEXT("Choose an event type."));
	if (Options.Format<0 || Options.Format>=FormatCount) return Fail(Message,TEXT("Choose a seating format."));
	if (Options.Guests < 1 || Options.Guests > MaxGuests)
		return Fail(Message,TEXT("Enter a guest count from 1 to 20,000."));
	const bool HasVenue = !Options.RoomImport.Empty();
	const bool HasStage = !Options.StageImport.Empty();
	if (HasVenue && !Options.RoomImport.Valid()) return Fail(Message,TEXT("Models  |  Choose a valid venue or remove its model."));
	if (HasStage && !Options.StageImport.Valid()) return Fail(Message,TEXT("Models  |  Choose a valid stage or remove its model."));
	const FVector Interior=HasVenue?Options.RoomImport.LayoutSizeCm():FVector::ZeroVector;
	const float RoomWidth = HasVenue ? float(Interior.Y) : Options.RoomWidthCm;
	const float RoomDepth = HasVenue ? float(Interior.X) : Options.RoomDepthCm;
	const float StageWidth = HasStage ? float(Options.StageImport.SizeCm().Y) : Options.StageWidthCm;
	const float StageDepth = HasStage ? float(Options.StageImport.SizeCm().X) : Options.StageDepthCm;
	const auto Valid = [](float Value, float Min, float Max)
	{
		return Value == 0 || (FMath::IsFinite(Value) && Value >= Min && Value <= Max);
	};
	if ((HasVenue && (RoomWidth<=0 || RoomDepth<=0)) || (HasStage && (StageWidth<=0 || StageDepth<=0)))
		return Fail(Message,TEXT("Models  |  Check model orientation. Width and depth must both be positive."));
	if (!Valid(StageWidth,360,6000) || !Valid(StageDepth,240,3000))
		return Fail(Message,FString::Printf(TEXT("Stage  |  Use a stage %s to %s wide and %s to %s deep, or leave both dimensions blank."),
			*TSAVUnits::Length(360),*TSAVUnits::Length(6000),*TSAVUnits::Length(240),*TSAVUnits::Length(3000)));
	if (!Valid(RoomWidth, 1, 100000) || !Valid(RoomDepth, 1, 100000))
		return Fail(Message, FString::Printf(TEXT("Use positive room dimensions up to %s, or leave the dimensions on Auto."),
			*TSAVUnits::Length(100000)));

	const bool bConcert = Options.Preset == ETSAVEventPreset::Concert;
	const bool bBanquet = Options.Preset == ETSAVEventPreset::Banquet;
	const bool bWorship = Options.Preset == ETSAVEventPreset::Worship;
	const int32 SizeStep = Options.Guests>10000 ? 6 : Options.Guests>3000 ? 4 : Options.Guests>500 ? 2 : Options.Guests>200 ? 1 : 0;
	Layout.StageWidthCm = StageWidth>0 ? StageWidth : DeckUnit*((bConcert ? 10 : bWorship ? 8 : bBanquet ? 6 : 7)+2*SizeStep);
	Layout.StageDepthCm = StageDepth>0 ? StageDepth : DeckUnit*((bConcert ? 5 : bWorship ? 4 : 3)+SizeStep);
	Layout.StageHeightCm = bConcert ? 100 : bWorship ? 80 : 60;
	if (Options.DeckHeightCm) Layout.StageHeightCm=Options.DeckHeightCm;
	if (HasStage) Layout.StageHeightCm=Options.StageImport.SizeCm().Z;
	if (!FMath::IsFinite(Layout.StageHeightCm) || Layout.StageHeightCm < 1 || Layout.StageHeightCm > 500)
		return Fail(Message,FString::Printf(TEXT("Stage  |  Check the platform height and units. Maximum deck height is %s."),
			*TSAVUnits::Length(500)));
	Layout.WallHeightCm = Layout.StageHeightCm + 650;
	if (!FMath::IsFinite(Options.ExtraRearCm) || Options.ExtraRearCm < 0 || Options.ExtraRearCm > 5000 || Options.Desk > ETSAVDeskPosition::HouseRight)
			return Fail(Message,FString::Printf(TEXT("FOH  |  Reserve 0 to %s of extra space behind the desk."),
			*TSAVUnits::Length(5000)));
	if (Options.bAdvanced && !PlanProduction(Options,Layout,Message)) return false;
	if (Options.bVideo && (!FMath::IsFinite(Options.Video.SideOffsetCm) ||
		Options.Video.SideOffsetCm<0 || Options.Video.SideOffsetCm>5000))
		return Fail(Message,FString::Printf(TEXT("Video  |  Set the extra side gap between 0 and %s."),*TSAVUnits::Length(5000)));
	if (Options.HasVideo())
	{
		const auto& V=Options.Video;
		if (V.Cameras<1 || V.Cameras>FTSAVEventVideo::MaxFeeds)
			return Fail(Message,TEXT("Video  |  Choose 1 to 12 camera positions."));
		if (V.FeedCount()>FTSAVEventVideo::MaxFeeds)
			return Fail(Message,TEXT("Video  |  Maximum 12 cameras. Reduce positions or turn off a second PTZ head in Camera map & risers."));
		Layout.CameraCount=V.Cameras;
		if (Options.bVideo)
		{
			if (V.Placement>ETSAVWallPlacement::HouseRight)
				return Fail(Message,TEXT("Video  |  Choose both sides, house left or house right."));
			Layout.ScreenCount=V.Placement==ETSAVWallPlacement::Both ? 2 : 1;
		}
	}

	const bool bProjection=Options.bVideo && Options.Video.bProjection;
	if (bProjection)
	{
		const auto& P=Options.Video.Projection;
		const float Bottom=Options.Video.ProjectionBottomCm;
		if (!P.Valid() || !FMath::IsFinite(Bottom) || Bottom<13.f || Bottom>2000.f ||
			P.Width<61.f || P.Distance<60.f)
			return Fail(Message,FString::Printf(TEXT("Video  |  Check projection size and throw. Minimum image %s x %s, minimum throw %s. Set image bottom between %s and %s."),
				*TSAVUnits::Length(61),*TSAVUnits::Length(20),*TSAVUnits::Length(60),*TSAVUnits::Length(13),*TSAVUnits::Length(2000)));
		Layout.ScreenWidthCm=P.Width;
		Layout.ScreenHeightCm=P.Height;
		Layout.WallHeightCm=FMath::Max(Layout.WallHeightCm,Bottom+P.Height+45.f);
	}
	// Include the entire deployed tower base or screen frame in side clearance.
	const bool Towers = Options.bVideo && !bProjection && (!Options.bAdvanced || Options.Video.bUseFantekTowers);
	const auto Overhang = [Towers,bProjection,bFlown=Options.bAdvanced && Options.Video.bFlown](float Width)
	{
		if (bProjection) return 10.f;
		return Towers ? FMath::Max(25.f,FMath::Max(225.f,.4f*Width+108.5f)-.5f*Width) : bFlown ? 25.f : 0.f;
	};
	if (!HasStage)
	{
		Layout.SideStairsCm = FTSAVStagePlan::SideReach(Options.Stage);
		Layout.UpstageCm = FMath::Max(UpstageClearance,FTSAVStagePlan::RearReach(Options.Stage)+65);
		Layout.ApronCm = FMath::Max(FrontClearance,FTSAVStagePlan::FrontReach(Options.Stage)+(bConcert ? 140.f : 80.f));
	}
	if (Towers) Layout.UpstageCm=FMath::Max(Layout.UpstageCm,200.f-Layout.StageDepthCm*.5f);
	Layout.PAOffsetCm = Layout.SideStairsCm+Layout.WingCm*.5f;
	Layout.WingCm += Layout.SideStairsCm + (Options.bVideo ? Options.Video.SideOffsetCm : 0.f);
	const auto Margin = [&](float Width)
	{
		return Layout.WingCm+50.f+(Options.bVideo ? Width+2*Overhang(Width) : 0.f);
	};
	if (RoomWidth>0 && StageWidth==0)
		Layout.StageWidthCm=FMath::Clamp(RoomWidth-2*Margin((Options.bAdvanced || bProjection) ? Layout.ScreenWidthCm : 200.f),360.f,Layout.StageWidthCm);
	if (!Options.bAdvanced)
	{
		Layout.Lights = Options.bLighting ? 2 * FMath::Clamp(FMath::CeilToInt(Layout.StageWidthCm / (bConcert ? 165.f : 220.f)), 4, 12) : 0;
		if (HasUplights(Options))
		{
			if (Options.Rig.UplightCount<1 || Options.Rig.UplightCount>128 || Options.Rig.UplightColor<0 || Options.Rig.UplightColor>5)
				return Fail(Message,TEXT("Lighting  |  Choose a floor fixture, color and 1 to 128 uplights."));
			FTSAVEventRig Quick;
			Quick.Front=Quick.Rear=Layout.LightsOnTruss(Options,true);
			Quick.FrontModel=Quick.RearModel=0;
			Quick.bPerimeter=true;
			Quick.UplightModel=Options.Rig.UplightModel;
			Quick.UplightCount=Options.Rig.UplightCount;
			if (!PlanPatch(Quick,Layout,Message)) return false;
		}
		if (!bProjection)
		{
			const float SideSpace = .5f * (RoomWidth - Layout.StageWidthCm);
			Layout.ScreenWidthCm = !Options.bVideo ? 0 : RoomWidth > 0 && SideSpace < Margin(400.f) ? 200 : 400;
			Layout.ScreenHeightCm = Layout.ScreenWidthCm*9/16;
		}
	}
	else
	{
		float Need=0;
		if (Options.bLighting) Need=50.f*FMath::Max(Options.Rig.Front,Options.Rig.Rear);
		if (Options.bAudio)
		{
			if (Options.Audio.Fills) Need=FMath::Max(Need,285.f+Options.Audio.Fills*(float(FillSize(Options.Audio).Y)+6));
			if (Options.Audio.Monitors) Need=FMath::Max(Need,210.f+Options.Audio.Monitors*(static_cast<float>(FTSAVAudioCatalog::SizeCm(*FTSAVAudioCatalog::Find(Options.Audio.Monitor)).Y)+8));
		}
		if (StageWidth==0 && Layout.StageWidthCm<Need) Layout.StageWidthCm=DeckUnit*FMath::CeilToFloat(Need/DeckUnit);
		if (Layout.StageWidthCm<Need || Layout.StageWidthCm>6000)
			return Fail(Message,FString::Printf(TEXT("This rig needs %s of stage width. Widen the stage or reduce equipment counts."), *TSAVUnits::Length(Need)));
	}
	FBox BackdropFace(ForceInit);
	if (Options.Backdrop.bEnabled)
	{
		const auto& B=Options.Backdrop;
		if (!B.Validate(Message)) return false;
		BackdropFace=ATSAVLEDWall::MeasureWall(B,Layout.BackdropPath);
		if (!BackdropFace.IsValid || BackdropFace.Min.ContainsNaN() || BackdropFace.Max.ContainsNaN())
			return Fail(Message,TEXT("LED backdrop  |  Enable at least one cabinet in the full editor."));
		if (B.OnDeck())
		{
			const float Width=BackdropFace.GetSize().Y;
			const float Depth=BackdropFace.GetSize().X+B.SetbackCm;
			auto Grow=[](float& Size,float Need,float Limit)
			{
				if (Need>Size+.01f) Size=FMath::Min(Limit,DeckUnit*FMath::CeilToFloat(Need/DeckUnit));
			};
			if (StageWidth==0) Grow(Layout.StageWidthCm,Width,6000.f);
			if (StageDepth==0) Grow(Layout.StageDepthCm,Depth,3000.f);
			if (Width>Layout.StageWidthCm+.01f || Depth>Layout.StageDepthCm+.01f)
				return Fail(Message,FString::Printf(TEXT("LED backdrop  |  Needs %s wide and %s deep including inset. Use Fit stage width, reduce the bend or enlarge the deck."),
					*TSAVUnits::Length(Width),*TSAVUnits::Length(Depth)));
		}
	}
	FTSAVStagePlan Deck;
	if (!HasStage && !Deck.Build(StageSpec(Options,Layout),Message,TSAVUnits::Feet())) return false;
	if (Options.bAdvanced && Options.bAudio)
	{
		const auto& Audio=Options.Audio;
		const auto Fit=[&](const FString& Id,int32 Count,TArray<float>& Centers,bool bFill)
		{
			if (Count==0) return true;
			const auto Size=bFill ? FillSize(Audio) : FTSAVAudioCatalog::SizeCm(*FTSAVAudioCatalog::Find(Id));
			return FrontPositions(Deck.Stairs,Layout.StageWidthCm,float(Size.Y),Count,Centers);
		};
		if (!Fit(Audio.Fill,Audio.Fills,Layout.FillCenters,true) || !Fit(Audio.Monitor,Audio.Monitors,Layout.MonitorCenters,false))
			return Fail(Message,TEXT("Audio  |  The stairs block the fills or wedges. Move stairs, widen the stage or use fewer cabinets."));
		// Fills sit just inside the lip. Wedges face upstage and need an
		// independent row behind the fills, clear of the stair openings.
		if (Audio.Fills)
		{
			const auto FillBox=FillSize(Audio);
			Layout.MonitorInsetCm=static_cast<float>(FillBox.X)+12.f;
		}
		const double WedgeDepth=Audio.Monitors ? FTSAVAudioCatalog::SizeCm(*FTSAVAudioCatalog::Find(Audio.Monitor)).X : 0.;
		if (Layout.MonitorInsetCm+WedgeDepth>Layout.StageDepthCm)
			return Fail(Message,TEXT("Audio  |  Choose shallower fills or monitors, or increase the stage depth."));
	}
	if (Options.bAdvanced && Layout.Lights && Options.Rig.TrimCm < Layout.StageHeightCm+200)
		return Fail(Message,TEXT("Lighting  |  Increase the trim to leave more clearance above this stage."));

	if (!PlanBackdrop(Options,Layout,BackdropFace,Message)) return false;
	if (bProjection)
	{
		// Throw is measured to the lens. Keep the chassis (66 cm behind it)
		// and a service gap ahead of the first row or the upstage drape.
		const auto& P=Options.Video.Projection;
		const float Required=P.Distance+66.f+50.f-Layout.StageDepthCm*.5f;
		if (P.bRear) Layout.UpstageCm=FMath::Max(Layout.UpstageCm,Required+(Options.bDrape ? 75.f : 0.f));
		else Layout.ApronCm=FMath::Max(Layout.ApronCm,Required);
	}
	float MinStageSpan = Layout.StageWidthCm+2*Margin(Layout.ScreenWidthCm);
	if (Options.Backdrop.bEnabled)
		MinStageSpan=FMath::Max(MinStageSpan,float(Layout.BackdropBounds.GetSize().Y)+100.f);
	Layout.WingCm += Overhang(Layout.ScreenWidthCm);
	if (Layout.Lights)
	{
		const auto Rig = TrussSpec(Options);
		const float AutoWidth = Layout.StageWidthCm+140;
		if (!ATSAVF34Rig::Validate(Rig,AutoWidth,Message)) return false;
		const auto Extent = ATSAVF34Rig::SizeCm(Rig,AutoWidth);
		MinStageSpan=FMath::Max(MinStageSpan,float(Extent.Y)+100.f);
		const float Bend = FMath::Max(0.f,float(Extent.X)-29.f);
		Layout.FrontTrussX = -Layout.StageDepthCm*.5f-235-Bend*.5f;
		Layout.RearTrussX = Layout.StageDepthCm*.27f+Bend*.5f;
		if (!Options.bAdvanced || Options.Rig.Rear>0)
			Layout.UpstageCm=FMath::Max(Layout.UpstageCm,Bend+(Options.bDrape ? 145.f : 70.f)-Layout.StageDepthCm*.23f);
		if (!Options.bAdvanced || Options.Rig.Front>0)
			Layout.ApronCm=FMath::Max(Layout.ApronCm,235.f+Bend+50.f);
	}
	if (Options.bDrape)
	{
		auto Spec=Options.Drape;
		if (Spec.Width==0) Spec.Width=Layout.StageWidthCm;
		if (!Spec.Validate(Message)) return false;
		// Reserve space for floor plates behind the stage. A clear landing also
		// keeps the fabric away from any rear stair exit or curved truss.
		const float RearRun=HasStage ? 0.f : FTSAVStagePlan::RearReach(Options.Stage);
		const float ClothGap=HasUplights(Options) ? 90.f : 55.f;
		float Setback=FMath::Max(RearRun>0 ? RearRun+155.f : ClothGap,Layout.UpstageCm-75.f);
		if(Options.Backdrop.bEnabled)
			Setback=FMath::Max(Setback,float(Layout.BackdropBounds.Max.X)-Layout.StageDepthCm*.5f+ClothGap);
		// On a shallow stage a wide drape can extend across the rear tower legs.
		if (Towers && Spec.Width>Layout.StageWidthCm)
			Setback=FMath::Max(Setback,(HasUplights(Options) ? 285.f : 225.f)-Layout.StageDepthCm*.5f);
		Layout.DrapeX=Layout.StageDepthCm*.5f+Setback;
		Layout.DrapeWidth=Spec.Width;
		Layout.UpstageCm=FMath::Max(Layout.UpstageCm,Setback+75.f);
		Layout.WallHeightCm=FMath::Max(Layout.WallHeightCm,Spec.OverallTop()+35.f);
		const float RunWidth=Spec.bFlown ? float(ATSAVF34Rig::SizeCm(Spec.HeaderRig,Spec.HeaderWidthCm()).Y) : Spec.Width;
		MinStageSpan=FMath::Max(MinStageSpan,RunWidth+100.f);
	}
	{
		FTSAVStagePlan Platform;
		if (!Options.FOH.Plan(Platform,Message)) return false;
		// Keep a centered workstation centered even when it has a single stair flight.
		const float SideSpace=FMath::Max(Options.FOH.SideReach(true),Options.FOH.SideReach(false));
		const float PlatformSpan=Options.FOH.FootprintWidth()+2.f*(SideSpace+120.f);
		if (RoomWidth>0 && RoomWidth<PlatformSpan)
			return Fail(Message,FString::Printf(TEXT("FOH  |  Allow %s of room width for the workstation and side clearance. Reduce the table count, narrow the platform or use rear stairs."),
				*TSAVUnits::Length(PlatformSpan)));
		MinStageSpan=FMath::Max(MinStageSpan,PlatformSpan);
		Layout.WallHeightCm=FMath::Max(Layout.WallHeightCm,Options.FOH.Top()+225.f);
	}
	if (Options.RoomImport.HasRoomBounds())
	{
		Layout.WallHeightCm=float(Interior.Z);
		const auto TooHigh=[&](const TCHAR* Label,float Height)
		{
			return Fail(Message,FString::Printf(TEXT("%s needs %s. The selected ceiling is %s above the floor. Lower the equipment or check room surfaces."),
				Label,*TSAVUnits::Length(Height),*TSAVUnits::Length(Interior.Z)));
		};
		if (Layout.StageHeightCm+200>Interior.Z)return TooHigh(TEXT("Stage clearance"),Layout.StageHeightCm+200);
		if (Options.FOH.Top()+210>Interior.Z)return TooHigh(TEXT("FOH clearance"),Options.FOH.Top()+210);
		if (Layout.Lights)
		{
			const float Trim=LightingTrim(Options,Layout);
			const float Top=Trim+(TrussSpec(Options).Motor==TEXT("None")?15.f:85.f);
			if (Top>Interior.Z || Trim<Layout.StageHeightCm+200.f)
				return TooHigh(TEXT("Lighting truss"),FMath::Max(Top,Layout.StageHeightCm+295.f));
		}
		if (Options.bDrape && Options.Drape.OverallTop()>Interior.Z)
			return TooHigh(TEXT("Drape"),Options.Drape.OverallTop());
		if (Options.Backdrop.bEnabled && Layout.BackdropBounds.Max.Z>Interior.Z)
			return TooHigh(TEXT("LED backdrop and support"),float(Layout.BackdropBounds.Max.Z));
		if (Options.bAdvanced && Options.bAudio && Options.Audio.bFlown && Options.Audio.MainPerSide>0 &&
			Options.Audio.TopCm+FTSAVAudioCatalog::HoistRiseCm>Interior.Z)
			return TooHigh(TEXT("Flown PA and motor"),Options.Audio.TopCm+FTSAVAudioCatalog::HoistRiseCm);
		if (Options.bVideo)
		{
			const auto& Video=Options.Video;
			const float Top=Layout.ScreenHeightCm+(bProjection ? Video.ProjectionBottomCm+10.f : !Options.bAdvanced ? Layout.StageHeightCm+240.f :
				Video.bFlown ? Video.BottomCm+132.f : Video.bUseFantekTowers ? Video.BottomCm+95.f : 0.f);
			if (Top>Interior.Z)return TooHigh(bProjection ? TEXT("Projection screen") : TEXT("Video wall"),Top);
		}
	}
	if (MinStageSpan>100000 || (RoomWidth>0 && RoomWidth<MinStageSpan))
		return Fail(Message, FString::Printf(TEXT("Stage and equipment need %s of width. Widen the venue or reduce equipment."),
			*TSAVUnits::Length(MinStageSpan)));
	if (!PlanAudience(Options,Layout,MinStageSpan,RoomWidth,RoomDepth,Message)) return false;
	const float RearEdge = Layout.StageDepthCm * .5f + Layout.UpstageCm - Layout.RoomDepthCm;
	Layout.DeskX=RearEdge+170+Options.FOH.ExtraDepth()+Options.ExtraRearCm+RearGap(Options);
	if (Options.Desk!=ETSAVDeskPosition::Center)
	{
		const bool bLeft=Options.Desk==ETSAVDeskPosition::HouseLeft;
		const float SideInset=Options.FOH.FootprintWidth()*.5f+Options.FOH.SideReach(bLeft)+120.f;
		Layout.DeskY=(bLeft ? -1.f : 1.f)*FMath::Max(0.f,Layout.RoomWidthCm*.5f-FMath::Max(335.f,SideInset));
	}
	for (int32 I=0;I<Layout.CameraCount;++I)
	{
		const float Rise=Options.Video.CameraRisers.FindRef(I);
		const auto* Stairs=Options.Video.OperatorStairs.Find(I);
		const auto* PTZ=Options.Video.PTZHeads.Find(I);
		if (Stairs && (!Rise || *Stairs<0 || *Stairs>2))
			return Fail(Message,TEXT("Video  |  Operator decks need a camera riser and a free stair edge."));
		if (PTZ && (*PTZ<1 || *PTZ>2))
			return Fail(Message,TEXT("Video  |  Choose one or two PTZ cameras per pole."));
		if (!FMath::IsFinite(Rise) || (Rise!=0 && (Rise<15 || Rise>FTSAVEventVideo::MaxRise)))
			return Fail(Message,TEXT("Video  |  Choose a camera riser height between 6 and 48 inches."));
		if (Options.RoomImport.HasRoomBounds() && FTSAVEventVideo::CameraHeight+Rise+20>Layout.WallHeightCm)
			return Fail(Message,FString::Printf(TEXT("Video  |  Camera %d is above the ceiling. Lower the riser."),I+1));
	}
	if (!PlanConfidence(Options,Layout,Deck,Message) || !PlanFloorEquipment(Options,Layout,Deck,Message)) return false;
	if (!Layout.ConfidenceConflicts.IsEmpty()) return Fail(Message,TEXT("Video  |  ")+Layout.ConfidenceConflicts.CreateConstIterator().Value());
	if (!Layout.CameraError.IsEmpty()) return Fail(Message,Layout.CameraError);
	// Look diagonally from the operator side. Pull back enough to keep side desks
	// clear of the inspector and leave the stage in the upper third of the view.
	const bool bSideDesk=FMath::Abs(Layout.DeskY)>1;
	const float Distance=FMath::Max(Layout.RoomWidthCm*1.12f, Layout.RoomDepthCm*(bSideDesk ? 1.31f : 1.21f))*(Options.Guests>CompactThreshold?1.15f:1.f);
	const float CameraY=(bSideDesk ? FMath::Sign(Layout.DeskY)*.16f : -.10f)*Layout.RoomWidthCm;
	Layout.ViewLocation = FVector(FMath::Min(RearEdge - 60, -Distance),CameraY,Distance*.49f);
	Layout.ViewTarget = FVector(-Layout.RoomDepthCm * .30f, 0, Layout.StageHeightCm + 60);
	if (Options.RoomImport.HasRoomBounds())
	{
		// The roof and back wall of a real model obscure the cutaway camera.
		Layout.ViewLocation=FVector(RearEdge+100.,0.,FMath::Min(Interior.Z*.8,625.));
		Layout.ViewTarget=FVector(0,0,Layout.StageHeightCm+100);
	}
	Message = FString::Printf(TEXT("%d guests  |  %.1f x %s room  |  %.1f x %s stage"),
		Options.Guests, TSAVUnits::ToDisplay(Layout.RoomWidthCm), *TSAVUnits::Length(Layout.RoomDepthCm,1),
		TSAVUnits::ToDisplay(Layout.StageWidthCm), *TSAVUnits::Length(Layout.StageDepthCm,1));
	return true;
}

namespace TSAVEvent
{
	/** Nothing enters the undo stack until all devices, their routes and every scenery group are ready. */
	struct FAssembly
	{
		UWorld* World;
		FColor Accent;
		TArray<AActor*> Added;
		TMap<AActor*,int32> PinnedCameraParts;

		template<class T>
		T* Add(FVector Location, FRotator Rotation, const FString& Name, ETSAVObjectType Type)
		{
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			T* Actor = World->SpawnActor<T>(T::StaticClass(), FTransform(Rotation, Location), Spawn);
			if (!Actor) return nullptr;
			Added.Add(Actor);
			auto* Info = UTSAVSceneObjectComponent::EnsureForActor(Actor);
			if (!Info) return nullptr;
			Info->DisplayName = FText::FromString(Name);
			Info->ObjectType = Type;
			return Actor;
		}

		bool Decor(ETSAVEventPiece Kind, const FString& Name, FVector Location, float Width = 1, float Depth = 1,
			float Height = 1, int32 Count = 1, int32 Columns = 1, bool bCompact = false, bool bWashWalls = false,
			bool bConcertRoom = false)
		{
			const bool bRoom = Kind == EPiece::Room || Kind == EPiece::Outdoor;
			auto* Actor = Add<ATSAVEventScenery>(Location, FRotator::ZeroRotator, Name,
				bRoom ? ETSAVObjectType::Venue : ETSAVObjectType::Scenic);
			if (!Actor) return false;
			FTSAVEventPieceSettings Settings;
			Settings.Version = bCompact ? 2 : 1;
			Settings.bWashWalls=bWashWalls;
			Settings.bConcertRoom=bConcertRoom;
			Settings.Kind = Kind;
			Settings.Width = Width;
			Settings.Depth = Depth;
			Settings.Height = Height;
			Settings.Count = Count;
			Settings.Columns = Columns;
			Settings.Accent = Accent;
			if (bRoom) Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->bLocked = true;
			return Actor->Configure(Settings);
		}

		bool Scenic(ETSAVScenicKind Kind, const FString& Name, FVector Location, float Width, float Depth,
			float Height, int32 Columns = 1, int32 Rows = 1)
		{
			auto* Actor = Add<ATSAVSceneGenerator>(Location, FRotator(0, -90, 0), Name, ETSAVObjectType::Scenic);
			if (!Actor) return false;
			FTSAVScenicSettings Settings = ATSAVSceneGenerator::Preset(Kind);
			Settings.Width = Width;
			Settings.Depth = Depth;
			Settings.Height = Height;
			Settings.Columns = Columns;
			Settings.Rows = Rows;
			return Actor->Configure(Settings) && Actor->GetPartCount() > 0;
		}
	};

	static bool Audience(FAssembly& Assembly, const FTSAVEventOptions& Options, const FTSAVEventLayout& Layout)
	{
		const bool Standing = Layout.Seating==EPiece::Audience;
		const int32 Height = Standing ? 170 : Options.bSeatedGuests ? 135 : 1;
		const TCHAR* Format = FTSAVEventBuilder::FormatName(Options.Preset,Options.Format);
		for (const auto& Section : Layout.Sections)
		{
			const FString Name = FString::Printf(TEXT("%s | Row %d | %d %s"),Format,Section.FirstRow,
				Section.Guests,Standing ? TEXT("standing") : TEXT("seats"));
			if (!Assembly.Decor(Layout.Seating,Name,Section.Center,Section.Width,Section.Depth,Height,
				Section.Guests,Section.Columns,Options.Guests>CompactThreshold)) return false;
		}
		return true;
	}

	static bool Sound(FAssembly& Assembly, const FTSAVEventAudio& Audio, const FTSAVEventLayout& Layout)
	{
		const auto Place = [&](const FString& Id, const FString& Position, FVector At, int32 Qty=1, bool bMain=false, bool bReverse=false)
		{
			if (!Qty) return true;
			const auto* Model=FTSAVAudioCatalog::Find(Id);
			if (!Model) return false;
			const FString Title=FString::Printf(TEXT("%s | %s x %d"),*Position,*Model->Label(),Qty);
			const double Yaw=bMain ? (At.Y<0 ? -Audio.ToeInDeg : Audio.ToeInDeg) : bReverse ? 180. : 0.;
			auto* Actor=Assembly.Add<ATSAVAudioActor>(At,FRotator(0,Yaw,0),Title,ETSAVObjectType::Scenic);
			return Actor && Actor->Configure(Id,Qty,bMain ? Audio.SplayDeg : 0,bMain && Audio.bFlown,bMain ? Audio.EffectiveTiltDeg() : 0,
				bMain ? Audio.JointAnglesDeg : TArray<float>{},bMain && Audio.bTwoMotors ? 2 : 1,bMain ? Audio.ActivePick() : 0,
				Model->Kind==ETSAVAudioKind::Fill && Audio.bRotateFills);
		};
		const float W = Layout.StageWidthCm, D = Layout.StageDepthCm, H = Layout.StageHeightCm;
		const auto Subs=Audio.SubsPerSide ? FTSAVAudioCatalog::SizeCm(*FTSAVAudioCatalog::Find(Audio.Sub),Audio.SubsPerSide) : FVector::ZeroVector;
		for (int32 S : {-1,1})
		{
			const double Y = S*(W*.5+Layout.PAOffsetCm);
			const double X = -D*.5 + 40;
			if (!Place(Audio.Sub, S<0 ? TEXT("Left subs") : TEXT("Right subs"), FVector(X,Y,0),Audio.SubsPerSide) ||
				!Place(Audio.Main, S<0 ? TEXT("Left main") : TEXT("Right main"), FVector(X,Y,Audio.bFlown ? Audio.TopCm : Subs.Z),
					Audio.MainPerSide,true)) return false;
		}
		for (int32 I=0; I<Audio.Monitors; ++I)
		{
			const auto Size=FTSAVAudioCatalog::SizeCm(*FTSAVAudioCatalog::Find(Audio.Monitor));
			const double Y=Layout.MonitorCenters[I];
			if (!Place(Audio.Monitor,FString::Printf(TEXT("Wedge %02d"),I+1),FVector(-D*.5+Size.X*.5+Layout.MonitorInsetCm,Y,H),1,false,true)) return false;
		}
		for (int32 I=0; I<Audio.Fills; ++I)
		{
			const auto Size=FillSize(Audio);
			const double Y=Layout.FillCenters[I];
			if (!Place(Audio.Fill,FString::Printf(TEXT("Front fill %02d"),I+1),FVector(-D*.5+Size.X*.5+4,Y,H))) return false;
		}
		return Place(Audio.Rack,TEXT("Stage rack"),FVector(D*.5-26,W*.5+Layout.PAOffsetCm,0),Audio.RackUnits);
	}

	static bool Stage(FAssembly& Assembly, const FTSAVEventOptions& Options, const FTSAVEventLayout& Layout)
	{
		const float W = Layout.StageWidthCm, D = Layout.StageDepthCm, H = Layout.StageHeightCm;
		const bool bConcert = Options.Preset == ETSAVEventPreset::Concert;
		const bool bWorship = Options.Preset == ETSAVEventPreset::Worship;
		const float CenterX = D*.5f+Layout.UpstageCm-Layout.RoomDepthCm*.5f;
		if (!Options.RoomImport.Empty())
		{
			auto* Venue=Assembly.Add<ATSAVModel>(FVector(CenterX,0,0),FRotator::ZeroRotator,
				Options.RoomImport.Name,ETSAVObjectType::Venue);
			if (!Venue || !Venue->Configure(Options.RoomImport)) return false;
			Venue->FindComponentByClass<UTSAVSceneObjectComponent>()->bLocked=true;
		}
		else if (!Assembly.Decor(Options.bOutdoor ? EPiece::Outdoor : EPiece::Room,
			Options.bOutdoor ? TEXT("Venue | Outdoor site") : TEXT("Venue | Cutaway hall"),
			FVector(CenterX,0,Options.FloorSurfaceCm()),Layout.RoomWidthCm,Layout.RoomDepthCm,Layout.WallHeightCm,1,1,false,
			HasUplights(Options) && !Options.bOutdoor,bConcert && !Options.bOutdoor)) return false;
		if (Options.StageImport.Empty())
		{
			const auto Spec=StageSpec(Options,Layout);
			auto* Deck=Assembly.Add<ATSAVStage>(FVector::ZeroVector,FRotator::ZeroRotator,TEXT("Main stage"),ETSAVObjectType::Stage);
			if (!Deck || !Deck->Configure(Spec)) return false;
		}
		else
		{
			auto* Deck=Assembly.Add<ATSAVModel>(FVector::ZeroVector,FRotator::ZeroRotator,
				Options.StageImport.Name,ETSAVObjectType::Stage);
			if (!Deck || !Deck->Configure(Options.StageImport)) return false;
		}
		if (Options.bDrape)
		{
			auto Spec=Options.Drape;
			Spec.Width=Layout.DrapeWidth;
			auto* Drape=Assembly.Add<ATSAVDrape>(FVector(Layout.DrapeX,0,0),FRotator::ZeroRotator,
				Spec.bFlown ? TEXT("Upstage | Flown drape") : TEXT("Upstage | Pipe and drape"),ETSAVObjectType::Scenic);
			if (!Drape || !Drape->Configure(Spec)) return false;
		}
		for (int32 S : {-1, 1})
		{
			if (Options.bAudio && !Options.bAdvanced && !Assembly.Decor(EPiece::SoundStack,
				S<0 ? TEXT("Left PA and sub") : TEXT("Right PA and sub"),FVector(-D*.5+45,S*(W*.5+Layout.PAOffsetCm),0))) return false;
		}
		if (bConcert && !Assembly.Scenic(ETSAVScenicKind::Barrier, TEXT("Pit barrier"), FVector(-D*.5-Layout.ApronCm+65,0,0),
			W + 100, 65, 110, FMath::CeilToInt(W / 100))) return false;
		if (!bConcert && !Assembly.Decor(ETSAVEventPiece::Lectern, TEXT("Lectern and microphone"), FVector(-D * .22, 0, H))) return false;
		if ((bConcert || bWorship) && !Assembly.Decor(ETSAVEventPiece::Band, TEXT("Drums and vocal microphones"),
			FVector(D * .12, 0, H), W, D)) return false;

		const TCHAR* DeskName=Options.Desk==ETSAVDeskPosition::Center ? TEXT("FOH | Center") :
			Options.Desk==ETSAVDeskPosition::HouseLeft ? TEXT("FOH | House left") : TEXT("FOH | House right");
		auto* Desk=Assembly.Add<ATSAVEventScenery>(FVector(Layout.DeskX,Layout.DeskY,0),FRotator::ZeroRotator,DeskName,ETSAVObjectType::Scenic);
		FTSAVEventPieceSettings Workstation;
		Workstation.Kind=ETSAVEventPiece::ControlDesk;
		Workstation.Width=Options.FOH.TableSpan();Workstation.Depth=90;Workstation.Height=134;
		Workstation.Accent=Assembly.Accent;
		Workstation.Count=Options.HasVideo() ? 2 : 1;
		if (!Desk || !Desk->Configure(Workstation,Options.FOH)) return false;
		return Audience(Assembly, Options, Layout);
	}


	/** Work from the actual lens pose. Aiming the actor's forward axis would miss the
	    stage on models whose beam is horizontal at rest or whose head has a long offset. */
	static bool Focus(ATSAVDMXFixture* Light, const FVector& Target, const FLinearColor& Color, float Level, float Zoom)
	{
		auto* Beam = Light->GetBeamLightComponent();
		const float Travel = Light->TiltMaxDegrees - Light->TiltMinDegrees;
		if (!Beam) return false;
		const bool bMovable=FMath::Abs(Travel)>=45.f;
		const float Center = bMovable ? FMath::Clamp(-Light->TiltMinDegrees / Travel, 0.f, 1.f) : .5f;
		const float Span = bMovable ? FMath::Abs(90.f / Travel) : 0.f;
		float Tilt = Center;
		double Best = 180;
		auto Test = [&](float Candidate)
		{
			Candidate = FMath::Clamp(Candidate, 0.f, 1.f);
			Light->ApplyNormalizedDMX(.5f, Candidate, Level, Color, Zoom);
			const FVector Desired = Target - Beam->GetComponentLocation();
			const double Delta = Desired.Rotation().Yaw - Beam->GetForwardVector().Rotation().Yaw;
			Light->AddActorWorldRotation(FRotator(0, Delta, 0));
			const double Error = FMath::Abs((Target - Beam->GetComponentLocation()).Rotation().Pitch - Beam->GetForwardVector().Rotation().Pitch);
			if (Error < Best) { Best = Error; Tilt = Candidate; }
		};
		if (bMovable) for (int32 I = 0; I <= 6; ++I) Test(Center + Span * I / 6);
		for (float Step = Span / 12; Step > .0001f; Step *= .5f)
		{
			const float Prior = Tilt;
			Test(Prior + Step);
			Test(Prior - Step);
		}
		if (bMovable) { Test(Tilt); Test(Tilt); }
		else Light->ApplyNormalizedDMX(.5f,Tilt,Level,Color,Zoom);

		// Fixed units and heads outside their travel must aim by the mount.
		// Rotate the ray point at the target radius, accounting for off-centre lenses.
		const FVector Aim=Target-Light->GetActorLocation();
		const FVector Lens=Beam->GetComponentLocation()-Light->GetActorLocation();
		const FVector Axis=Beam->GetForwardVector();
		if (FVector::DotProduct((Aim-Lens).GetSafeNormal(),Axis)<.99999)
		{
			const double Projection=FVector::DotProduct(Lens,Axis);
			const double Distance=FMath::Sqrt(FMath::Max(0.,Aim.SizeSquared()-Lens.SizeSquared()+Projection*Projection))-Projection;
			const FVector AlongRay=(Lens+Axis*Distance).GetSafeNormal();
			Light->AddActorWorldRotation(FQuat::FindBetweenNormals(AlongRay,Aim.GetSafeNormal()));
		}
		Light->PreviewPan = .5f;
		Light->PreviewTilt = Tilt;
		Light->PreviewDimmer = Level;
		Light->PreviewColor = Color;
		return !Light->ProjectsBeam() || (Beam->Intensity > 0 && FVector::DotProduct((Target - Beam->GetComponentLocation()).GetSafeNormal(),
			Beam->GetForwardVector()) > .999);
	}

	static bool Lighting(FAssembly& Assembly, const FTSAVEventOptions& Options, const FTSAVEventLayout& Layout)
	{
		const auto* Catalog = Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
		if (!Catalog) return false;
		const float W = Layout.StageWidthCm, D = Layout.StageDepthCm, H = Layout.StageHeightCm;
		const auto& Rig=Options.Rig;
		const float Trim = LightingTrim(Options,Layout);
		int32 Universe = Options.bAdvanced ? Rig.StartUniverse : 1;
		int32 Address = Options.bAdvanced ? Rig.StartAddress : 1;
		auto PatchNext=[&](ATSAVDMXFixture* Light)
		{
			const auto* Patch = Light->GetFixturePatch();
			if (!Patch || !Patch->GetActiveMode()) return false;
			const int32 Channels = Patch->GetChannelSpan();
			if (!FTSAVVenuePatch::Skip(Light->GetWorld(),Channels,Universe,Address)) return false;
			// As in Add light, clone the profile patch without converting sparse or matrix modes.
			if (!Light->SetIndividualPatchAddress(Universe, Address)) return false;
			Address += Channels;
			return true;
		};
		for (int32 Row : {0, 1})
		{
			const bool bFront = Row == 0;
			const int32 PerTruss=Layout.LightsOnTruss(Options,bFront);
			if (!PerTruss) continue;
			const auto& Choices=FTSAVEventBuilder::LightOptions(false);
			const int32 Index=Options.bAdvanced ? (bFront ? Rig.FrontModel : Rig.RearModel) : 0;
			if (!Choices.IsValidIndex(Index)) return false;
			const auto& Model=*Choices[Index];
			const auto* Profile=Catalog->FindFixture(Model.Id);
			if (!Profile || !Profile->IsLightOption()) return false;
			const float X = bFront ? Layout.FrontTrussX : Layout.RearTrussX;
			auto* Pipe=Assembly.Add<ATSAVF34Rig>(FVector(X,0,Trim),FRotator::ZeroRotator,
				bFront ? TEXT("Front truss | Global F34") : TEXT("Upstage truss | Global F34"),ETSAVObjectType::Truss);
			if (!Pipe || !Pipe->Configure(TrussSpec(Options),W+140)) return false;
			for (int32 I = 0; I < PerTruss; ++I)
			{
				const float Fraction = (I + .5f) / PerTruss - .5f;
				const FString Name = FString::Printf(TEXT("%s %02d | %s"),bFront ? TEXT("Front") : TEXT("Back"), I + 1, *Model.Name);
				auto* Light = Assembly.Add<ATSAVDMXFixture>(Pipe->GetActorLocation()+Pipe->Point(Fraction+.5f)-FVector(0,0,18),
					FRotator::ZeroRotator, Name, ETSAVObjectType::Fixture);
				if (!Light || !Light->ApplyFixtureDefinition(*Profile)) return false;
				if (!PatchNext(Light)) return false;

				FLinearColor Color(1, .85f, .68f);
				if (!bFront || Options.Preset == ETSAVEventPreset::Concert)
				{
					switch (Options.Preset)
					{
					case ETSAVEventPreset::Conference: Color = FLinearColor(.05f, .50f, 1); break;
					case ETSAVEventPreset::Concert: Color = (Row + I) % 2 ? FLinearColor(.04f, .25f, 1) : FLinearColor(1, .04f, .37f); break;
					case ETSAVEventPreset::Worship: Color = FLinearColor(.18f, .3f, 1); break;
					case ETSAVEventPreset::Banquet: Color = FLinearColor(1, .39f, .09f); break;
					}
				}
				const FVector Target(bFront ? -D * .22 : D * .04, Fraction * W * .93, H + 5);
				if (Options.bAdvanced)
				{
					switch (Rig.Look)
					{
					case ETSAVEventLook::Daylight: Color=FLinearColor(1,1,1); break;
					case ETSAVEventLook::Amber: Color=bFront ? FLinearColor(1,.78f,.48f) : FLinearColor(1,.28f,.055f); break;
					case ETSAVEventLook::Indigo: Color=bFront ? FLinearColor(.65f,.75f,1) : FLinearColor(.32f,.05f,1); break;
					case ETSAVEventLook::CyanPink: Color=(Row+I)%2 ? FLinearColor(1,.034f,.23f) : FLinearColor(.03f,.63f,1); break;
					default: break;
					}
				}
				const float Level=(bFront ? .19f : .38f)*(Options.bAdvanced ? Rig.LevelPercent*.01f : 1.f);
				if (!Focus(Light, Target, Color, Level, bFront ? .35f : .54f)) return false;
			}
		}
		if (!Layout.Uplights.IsEmpty())
		{
			const auto& Choices=FTSAVEventBuilder::LightOptions(true);
			if (!Choices.IsValidIndex(Rig.UplightModel)) return false;
			const auto& Model=*Choices[Rig.UplightModel];
			const auto* Profile=Catalog->FindFixture(Model.Id);
			if (!Profile || !Profile->IsLightOption()) return false;
			const auto* Room=Options.RoomImport.HasRoomBounds() ? TSAVRoomBounds::Find(Assembly.World) : nullptr;
			for (int32 I=0; I<Layout.Uplights.Num(); ++I)
			{
				auto Point=Layout.Uplights[I];
				const bool bCurtain=Point.Outward.X>0 && FacesCloth(Layout,Point.Position.Y);
				if (Room && !bCurtain)
					Options.RoomImport.MapPerimeter(Layout.StageDepthCm*.5+Layout.UpstageCm-Layout.RoomDepthCm*.5,
						UplightInset,Point.Position,Point.Outward,Point.SurfaceTarget,Point.bManual);
				auto* Light=Assembly.Add<ATSAVDMXFixture>(Point.Position,Point.Outward.Rotation(),
					FString::Printf(TEXT("Uplight %03d | %s"),I+1,*Model.Name),ETSAVObjectType::Fixture);
				if (!Light || !Light->ApplyFixtureDefinition(*Profile) || !PatchNext(Light)) return false;
				Light->PreviewDimmer=.0045f*(Options.bAdvanced ? Rig.LevelPercent : 100);
				Light->PreviewColor=Point.Color;
				Light->ApplyNormalizedDMX(.5f,.45f,Light->PreviewDimmer,Point.Color,.48f);
				if (!Light->MountUplight(Point.Position+FVector(0,0,Options.FloorSurfaceCm()))) return false;
			}
		}
		return true;
	}

	static bool Video(FAssembly& Assembly, const FTSAVEventOptions& Options, const FTSAVEventLayout& Layout)
	{
		const float W = Layout.StageWidthCm, H = Layout.StageHeightCm;
		const auto& WallSpec=Options.Video;
		using V=FTSAVEventVideo;
		TArray<ATSAVCameraActor*> Cameras;
		Cameras.SetNumZeroed(WallSpec.FeedCount());
		auto ShotName=[](int32 Number,bool bPTZ) {
			const TCHAR* Shot=Number==1 ? TEXT("Stage") : Number==2 ? TEXT("Detail") :
				Number%2 ? TEXT("Left") : TEXT("Right");
			return FString::Printf(TEXT("CAM %d | %s%s"),Number,Shot,bPTZ ? TEXT(" PTZ") : TEXT(""));
		};
		for (int32 I = 0; I < Layout.CameraCount; ++I)
		{
			const auto& Center=Layout.CameraPositions[I];
			const int32 Heads=WallSpec.PTZHeads.FindRef(I);
			const FString Name=ShotName(I+1,Heads>0);
			const float Rise=WallSpec.CameraRisers.FindRef(I);
			const int32 RiserIndex=Assembly.Added.Num();
			if (Rise>0 && !Assembly.Decor(EPiece::CameraRiser,Name+TEXT(" riser"),FVector(Center.X,Center.Y,0),
				V::RiserSide,V::RiserSide,Rise)) return false;
			if (const int32* Side=WallSpec.OperatorStairs.Find(I))
				if (!Assembly.Decor(EPiece::OperatorDeck,Name+TEXT(" operator deck & stairs"),
					FVector(Center.X-V::RiserSide,Center.Y,0),V::RiserSide,V::RiserSide,Rise,1,*Side+1)) return false;
			const FVector Base(Center.X,Center.Y,Rise);
			if (Heads)
			{
				if (!Assembly.Decor(EPiece::CameraPole,Name+TEXT(" Schedule 40 pole"),Base,
					V::PlateSide,V::PlateSide,V::CameraHeight-20,Heads)) return false;
			}
			else if (!Assembly.Decor(EPiece::CameraStand,Name+TEXT(" tripod"),Base,1,1,V::CameraHeight-26)) return false;
			for (int32 Head=0; Head<FMath::Max(Heads,1); ++Head)
			{
				const int32 Shot=Head ? WallSpec.SecondaryNumber(I)-1 : I;
				const FVector Position=Center+FVector(0,Heads==2 ? (Head ? 19. : -19.) : 0.,0);
				const FVector Subject=Layout.CameraTarget(Shot);
				const FRotator Aim=(Subject-Position).Rotation();
				const FString Label=ShotName(Shot+1,Heads>0);
				auto* Camera=Assembly.Add<ATSAVCameraActor>(Position,FRotator(0,Aim.Yaw,0),Label,ETSAVObjectType::Camera);
				if (!Camera || !Cameras.IsValidIndex(Shot) || Cameras[Shot]) return false;
				if (Heads) Camera->SetPTZ(true);
				Camera->CameraLabel=FText::FromString(Label);
				Camera->TiltDegrees=Aim.Pitch;
				const float Distance=FVector::Dist(Subject,Position)-(Heads ? 14.f : 50.f);
				Camera->SetLens(Distance*(Heads ? 6.4f : 9.6f)/(Shot ? 315.f : W*.93f),2.8f,Distance);
				Cameras[Shot]=Camera;
			}
			if (Rise>0)
			{
				auto* Riser=CastChecked<ATSAVEventScenery>(Assembly.Added[RiserIndex]);
				auto Settings=Riser->GetSettings();
				for (int32 Part=RiserIndex+1; Part<Assembly.Added.Num(); ++Part)
					Settings.CameraParts.Add(Assembly.Added[Part]->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId);
				if (!Riser->Configure(Settings)) return false;
			}
			if (Options.RoomImport.HasRoomBounds() && Layout.MovedCameras.Contains(I))
				for (int32 Part=RiserIndex; Part<Assembly.Added.Num(); ++Part)
					Assembly.PinnedCameraParts.Add(Assembly.Added[Part],I);
		}
		if (Cameras.IsEmpty() || Cameras.Contains(nullptr)) return false;
		auto* Switcher = Assembly.Add<ATSAVVideoSwitcher>(FVector(Layout.DeskX-12,Layout.DeskY,82+Options.FOH.Top()), FRotator::ZeroRotator,
			TEXT("Video switcher"), ETSAVObjectType::Video);
		if (!Switcher) return false;
		Switcher->DiscoverSources();
		for (int32 I = 0; I < 2; ++I)
		{
			const auto* Input = Switcher->Inputs.FindByPredicate([&](const FTSAVVideoInput& Source)
			{
				return Source.Kind == ETSAVVideoInputKind::CameraFeed && Source.ProviderId == Cameras[I%Cameras.Num()]->CameraId;
			});
			if (!Input || !Switcher->SetBusInput(I ? TEXT("Preview") : TEXT("Program"), Input->InputId)) return false;
		}

		if (Options.Backdrop.bEnabled)
		{
			const auto& B=Options.Backdrop;
			const FGuid Still=Switcher->EnsureBackdropInput();
			if ((B.Output==TEXT("Aux 1") || B.Output==TEXT("Aux 2")) &&
				!Switcher->SetBusInput(B.Output,Still)) return false;
			auto* Wall=Assembly.Add<ATSAVBackdropWall>(Layout.BackdropLocation,FRotator(0,180,0),
				TEXT("Stage LED backdrop"), ETSAVObjectType::LED);
			if (!Wall) return false;
			B.ApplyTo(*Wall);
			Wall->RebuildPanelLayout();
			Wall->SetVideoRoute(Switcher,B.Output);
			if (!Wall->IsCanvasMappingValid() || Wall->PanelLinks.IsEmpty() || !Wall->GetDisplayedVideoTexture() ||
				Wall->GetDisplayedVideoTexture()!=Switcher->GetOutputTexture(B.Output)) return false;
		}
		for (int32 I=0; I<Layout.ConfidencePositions.Num(); ++I)
		{
			const FName Bus=Options.Video.ConfidenceBus(I);
			if (!Switcher->GetBusInputId(Bus).IsValid() && !Switcher->SetBusInput(Bus,Switcher->GetBusInputId(TEXT("Program")))) return false;
			auto* Monitor=Assembly.Add<ATSAVConfidenceMonitor>(Layout.ConfidencePositions[I],FRotator::ZeroRotator,
				FString::Printf(TEXT("Confidence %d"),I+1),ETSAVObjectType::Video);
			if (!Monitor || !Monitor->Configure(Options.Video.ConfidenceInches)) return false;
			Monitor->SetVideoRoute(Switcher,Bus);
			if (!Monitor->GetDisplayedVideoTexture() || Monitor->GetDisplayedVideoTexture()!=Switcher->GetOutputTexture(Bus)) return false;
		}
		if (!Options.bVideo) return true;
		for (int32 S : {-1, 1})
		{
			if ((WallSpec.Placement==ETSAVWallPlacement::HouseLeft && S>0) ||
				(WallSpec.Placement==ETSAVWallPlacement::HouseRight && S<0)) continue;
			const float ScreenW = Layout.ScreenWidthCm;
			const float CenterY = S * (W * .5f + Layout.WingCm + ScreenW * .5f);
			if (WallSpec.bProjection)
			{
				const FVector Center(0,CenterY,WallSpec.ProjectionBottomCm+Layout.ScreenHeightCm*.5f);
				// The projection tool uses -X as the audience side for front projection.
				auto* Display=Assembly.Add<ATSAVProjection>(Center,FRotator::ZeroRotator,
					S<0 ? TEXT("Left projection screen") : TEXT("Right projection screen"),ETSAVObjectType::Video);
				if (!Display || !Display->Configure(WallSpec.Projection)) return false;
				Display->SetVideoRoute(Switcher,TEXT("Program"));
				if (!Display->GetDisplayedVideoTexture() ||
					Display->GetDisplayedVideoTexture()!=Switcher->GetOutputTexture(TEXT("Program"))) return false;
				continue;
			}
			const FString Name = S < 0 ? TEXT("Left LED wall") : TEXT("Right LED wall");
			const float CenterZ = (Options.bAdvanced ? ((WallSpec.bUseFantekTowers || WallSpec.bFlown) ? WallSpec.BottomCm : 0) : H + 145) + Layout.ScreenHeightCm*.5f;
			auto* Wall = Assembly.Add<ATSAVLEDWall>(FVector(0, CenterY, CenterZ),
				FRotator(0, 180, 0), Name, ETSAVObjectType::LED);
			if (!Wall) return false;
			Wall->Columns = Options.bAdvanced ? WallSpec.Columns : 16;
			Wall->Rows = Options.bAdvanced ? WallSpec.Rows : 9;
			Wall->PanelWidthCm = Options.bAdvanced ? WallSpec.WidthMm*.1f : ScreenW / 16;
			Wall->PanelHeightCm = Options.bAdvanced ? WallSpec.HeightMm*.1f : ScreenW / 16;
			Wall->PanelResolutionX = Options.bAdvanced ? WallSpec.PixelsX : 80;
			Wall->PanelResolutionY = Options.bAdvanced ? WallSpec.PixelsY : 80;
			const auto Map=(S<0?WallSpec.LeftMap:WallSpec.RightMap).Draft(Wall->Columns,Wall->Rows,
				Wall->PanelResolutionX,Wall->PanelResolutionY);
			Wall->bUseCanvasMapping=Map.bUseCanvasMapping;
			Wall->CanvasResolution=Map.CanvasResolution;
			if (!Options.bAdvanced && (S<0?WallSpec.LeftMap:WallSpec.RightMap).Grid==FIntPoint::ZeroValue)
				Wall->CanvasResolution=Map.Resolution();
			Wall->CanvasPosition=Map.CanvasPosition;
			Wall->CabinetPixelOffsets=Map.CabinetPixelOffsets;
			Wall->CabinetDataLinks=Map.CabinetDataLinks;
			Wall->bUsePanelDefinition = false;
			Wall->bShowPanelSeams = Options.bAdvanced && WallSpec.bShowSeams;
			Wall->bBlackFlownTruss=WallSpec.bBlackFlownTruss;
			if (Options.bAdvanced)
			{
				Wall->PanelWatts=WallSpec.PanelWatts;
				Wall->PanelPowerFactor=WallSpec.PanelPowerFactor;
				Wall->CircuitVolts=WallSpec.CircuitVolts;
				Wall->PanelsPerCircuit=WallSpec.PanelsPerCircuit;
				Wall->bPanelPowerConfirmed=WallSpec.bPanelPowerConfirmed;
				Wall->bUseFantekTowers=WallSpec.bUseFantekTowers;
				Wall->bFlown=WallSpec.bFlown;
			}
			Wall->EmissiveStrength = 3.f;
			Wall->RebuildPanelLayout();
			Wall->SetVideoRoute(Switcher, TEXT("Program"));
			if (!Wall->IsCanvasMappingValid() || !Wall->GetDisplayedVideoTexture()
				|| Wall->GetDisplayedVideoTexture() != Cameras[0]->GetTSAVVideoTexture()) return false;
		}
		return true;
	}
}

static bool AssembleEvent(UWorld* World,const FTSAVEventOptions& Options,FTSAVEventLayout& Layout,FString& Message,bool bUpdate)
{
	using namespace TSAVEvent;
	if (!FTSAVEventBuilder::Plan(Options, Layout, Message)) return false;
	auto* Game = World ? World->GetGameInstance() : nullptr;
	auto* History = Game ? Game->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
	auto* Project=Game ? Game->GetSubsystem<UTSAVProjectSubsystem>() : nullptr;
	if (!History || !Project) return Fail(Message, TEXT("The event workspace is still loading. Try again in a moment."));
	FTSAVEventEdit Edit;
	if (bUpdate && !Edit.Read(World)) return Fail(Message,TEXT("Reopen Edit Show to load the current layout."));
	if (!bUpdate) for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->FindComponentByClass<UTSAVSceneObjectComponent>())
			return Fail(Message, TEXT("This project already contains objects. Save it and start a new project, or undo the last build."));
	}

	FAssembly Assembly{World, FColor(18, 123, 152), {}, {}};
	switch (Options.Preset)
	{
	case ETSAVEventPreset::Concert: Assembly.Accent = FColor(189, 37, 109); break;
	case ETSAVEventPreset::Worship: Assembly.Accent = FColor(66, 91, 177); break;
	case ETSAVEventPreset::Banquet: Assembly.Accent = FColor(179, 114, 43); break;
	default: break;
	}
	bool bCommitted = false;
	ON_SCOPE_EXIT
	{
		if (!bCommitted)
		{
			for (int32 I = Assembly.Added.Num() - 1; I >= 0; --I)
				if (IsValid(Assembly.Added[I])) Assembly.Added[I]->Destroy();
		}
	};
	if (!Stage(Assembly, Options, Layout))
		return Fail(Message, TEXT("The venue or seating could not be built. No partial layout was kept."));
	if (Options.bAudio && Options.bAdvanced && !Sound(Assembly,Options.Audio,Layout))
		return Fail(Message,TEXT("Some speakers could not be placed. Review the cabinet selection and array settings."));
	if (Options.bLighting && !Lighting(Assembly, Options, Layout))
		return Fail(Message, TEXT("The lighting rig could not be loaded, patched or focused. Check the fixture catalog or turn off lighting."));
	if (Options.HasVideo() && !Video(Assembly, Options, Layout))
		return Fail(Message, TEXT("The live camera feeds could not be routed. Check the screen settings or turn off video."));
	if (Options.RoomImport.HasRoomBounds())
	{
		// During an edit the old venue is still live. Fit against the staged venue.
		auto* Venue=Cast<ATSAVModel>(Assembly.Added[0]);
		TArray<AActor*> Moved;
		TArray<FTransform> Previous;
		if(!Venue || !TSAVRoomBounds::FitContents(*Venue,Assembly.Added,Moved,Previous,Message))return false;
		// Mesh bounds may be wider than the schematic. Never slide a head, stand or deck away from its pin.
		for (int32 I=0; I<Moved.Num(); ++I)
			if (Moved[I]->IsA<ATSAVConfidenceMonitor>() && FVector::Dist2D(Moved[I]->GetActorLocation(),Previous[I].GetLocation())>.1)
				return Fail(Message,TEXT("A confidence monitor touches a wall. Move it farther inside the room in Monitor map."));
			else if (const int32* Index=Assembly.PinnedCameraParts.Find(Moved[I]); Index &&
				FVector::Dist2D(Moved[I]->GetActorLocation(),Previous[I].GetLocation())>.1)
				return Fail(Message,FString::Printf(TEXT("Camera %d touches a selected wall. Move the pin farther inside the room in Camera map & risers."),*Index+1));
		UTSAVCeilingChains::RefreshWorld(World);
	}
	FString Setup;
	if (!Edit.Prepare(Options,Assembly.Added,Setup,Message)) return false;
	TFunction<void(bool)> ToggleCables;
	TArray<AActor*> Retiring;
	Edit.Live.GenerateValueArray(Retiring);
	auto* Cable=Game->GetSubsystem<UTSAVCableSubsystem>();
	if (bUpdate)
	{
		if (!Cable || !Cable->UpdatePreRun(Assembly.Added,Retiring,Options,Layout,ToggleCables))
			return Fail(Message,TEXT("Check the existing wall processor capacity and cable plan. Your current show is unchanged."));
	}
	else if (Options.bPreRunCables && (!Cable || !Cable->PreRun(Assembly.Added,Options,Layout,ToggleCables)))
		return Fail(Message, TEXT("Cable plan could not be saved. Check the project or turn off Pre-run cables."));
	auto Toggle=[Doc=TWeakObjectPtr<UTSAVProjectSubsystem>(Project),Old=Project->EventSetup,Setup,ToggleCables](bool bForward)
	{
		if (!Doc.IsValid()) return;
		if (ToggleCables) ToggleCables(bForward);
		Doc->EventSetup=bForward ? Setup : Old;
		Doc->OnProjectChanged.Broadcast();
	};
	Project->EventSetup=Setup;
	if (bUpdate)
	{
		History->CommitEventEdit(Retiring,Assembly.Added,Toggle);
		Project->OnProjectChanged.Broadcast();
	}
	else if (!History->CommitSpawnedActors(Assembly.Added,FText::FromString(TEXT("Build event")),Toggle))
	{
		Toggle(false);
		return Fail(Message, TEXT("The edit could not be recorded. No partial layout was kept."));
	}
	bCommitted = true;
	return true;
}

bool FTSAVEventBuilder::Build(UWorld* World,const FTSAVEventOptions& Options,FTSAVEventLayout& Layout,FString& Message)
{
	return AssembleEvent(World,Options,Layout,Message,false);
}

bool FTSAVEventBuilder::Update(UWorld* World,const FTSAVEventOptions& Options,FTSAVEventLayout& Layout,FString& Message)
{
	return AssembleEvent(World,Options,Layout,Message,true);
}
