// Copyright TSAV. All Rights Reserved.

#include "TSAVDMXFixture.h"

#include "Components/SceneComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Game/DMXComponent.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXImportGDTF.h"
#include "Library/DMXLibrary.h"
#include "EngineUtils.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "IO/DMXPortManager.h"
#include "IO/DMXInputPort.h"
#include "IO/DMXOutputPort.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVDMXFixture)

namespace
{
	// Some vendor profiles contain several logical functions on the same
	// channel. Keep strict validation for user-supplied modes. For an exact
	// match to a shipped definition, use the trusted library mode itself.
	bool RecoverCatalogMode(const FJsonObject& Properties, FDMXFixtureMode& Mode, int32& Footprint)
	{
		FString Id;
		if (!Properties.TryGetStringField(TEXT("FixtureDefinitionId"), Id) || Id.IsEmpty() || Id == TEXT("None")) return false;
		const auto* Catalog = Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
		const auto* Definition = Catalog ? Catalog->FindFixture(FName(*Id)) : nullptr;
		auto* Library = Definition ? Definition->DMXLibrary.LoadSynchronous() : nullptr;
		const auto* Patch = Library ? Cast<UDMXEntityFixturePatch>(Library->FindEntity(Definition->FixturePatchId)) : nullptr;
		const auto* Source = Patch ? Patch->GetActiveMode() : nullptr;
		if (!Source || Source->ModeName != Mode.ModeName || Source->Functions.Num() != Mode.Functions.Num()
			|| Source->bFixtureMatrixEnabled || Mode.bFixtureMatrixEnabled || Source->ChannelSpan != Mode.ChannelSpan) return false;
		for (int32 Index = 0; Index < Source->Functions.Num(); ++Index)
		{
			const auto& Expected = Source->Functions[Index];
			const auto& Saved = Mode.Functions[Index];
			if (Saved.Attribute.Name != Expected.Attribute.Name || Saved.Channel != Expected.Channel ||
				Saved.DataType != Expected.DataType || Saved.bUseLSBMode != Expected.bUseLSBMode ||
				Saved.DefaultValue != Expected.DefaultValue) return false;
		}
		Mode = *Source;
		Footprint = FMath::Max(Mode.ChannelSpan, Patch->GetChannelSpan());
		return Footprint >= 1 && Footprint <= 512;
	}

	bool IsValidSavedMode(const FDMXFixtureMode& Mode)
	{
		if (Mode.ChannelSpan<1 || Mode.ChannelSpan>512) return false;
		TSet<int32> Channels; TSet<FName> Attributes;
		for (const auto& Function : Mode.Functions) {
			if (Function.Attribute.Name.IsNone() || Attributes.Contains(Function.Attribute.Name) || static_cast<uint8>(Function.DataType)>3
				|| Function.Channel<1 || Function.Channel>512 || Function.GetLastChannel()>Mode.ChannelSpan) return false;
			Attributes.Add(Function.Attribute.Name);
			for (int32 C=Function.Channel; C<=Function.GetLastChannel(); ++C) { if (Channels.Contains(C)) return false; Channels.Add(C); }
		}
		if (Mode.bFixtureMatrixEnabled) {
			const auto& Matrix=Mode.FixtureMatrixConfig;
			if (Matrix.XCells<1 || Matrix.XCells>512 || Matrix.YCells<1 || Matrix.YCells>512 || Matrix.XCells*Matrix.YCells>512
				|| Matrix.FirstCellChannel<1 || Matrix.FirstCellChannel>512 || Matrix.CellAttributes.IsEmpty()
				|| !StaticEnum<EDMXPixelMappingDistribution>()->IsValidEnumValue(static_cast<int64>(Matrix.PixelMappingDistribution))) return false;
			int32 CellSpan=0; Attributes.Reset();
			for (const auto& Attribute : Matrix.CellAttributes) {
				if (Attribute.Attribute.Name.IsNone() || Attributes.Contains(Attribute.Attribute.Name) || static_cast<uint8>(Attribute.DataType)>3) return false;
				Attributes.Add(Attribute.Attribute.Name); CellSpan+=Attribute.GetNumChannels();
				if (CellSpan>512) return false;
			}
			const int32 LastChannel=Matrix.FirstCellChannel+Matrix.XCells*Matrix.YCells*CellSpan-1;
			if (LastChannel>Mode.ChannelSpan) return false;
			for (int32 C=Matrix.FirstCellChannel; C<=LastChannel; ++C) if (Channels.Contains(C)) return false;
		}
		return true;
	}
}

ATSAVDMXFixture::ATSAVDMXFixture()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bAllowTickBeforeBeginPlay = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	ModelRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Model Root"));
	ModelRoot->SetupAttachment(SceneRoot);

	BaseVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Base Mesh"));
	BaseVisual->SetupAttachment(ModelRoot);

	PanPivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pan Pivot"));
	PanPivot->SetupAttachment(ModelRoot);

	YokeVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Yoke Mesh"));
	YokeVisual->SetupAttachment(PanPivot);

	TiltPivot = CreateDefaultSubobject<USceneComponent>(TEXT("Tilt Pivot"));
	TiltPivot->SetupAttachment(PanPivot);

	HeadVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Head Mesh"));
	HeadVisual->SetupAttachment(TiltPivot);

	LensRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Lens Root"));
	LensRoot->SetupAttachment(TiltPivot);

	LensVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Lens Mesh"));
	LensVisual->SetupAttachment(TiltPivot);
	EmitterFaces = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Emitter Faces"));
	EmitterFaces->SetupAttachment(TiltPivot);
	EmitterFaces->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	EmitterFaces->SetCastShadow(false);

	BeamLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("Beam Light"));
	BeamLight->SetupAttachment(LensRoot);
	BeamLight->SetMobility(EComponentMobility::Movable);
	BeamLight->SetCastShadows(false);
	BeamLight->SetUseInverseSquaredFalloff(true);
	BeamLight->SetIntensityUnits(ELightUnits::Lumens);

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Housing(
		TEXT("/TSAVLEDTools/Materials/M_TSAV_LEDCanvasFrame.M_TSAV_LEDCanvasFrame"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Lens(
		TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	HousingMaterial = Housing.Object;
	LensMaterial = Lens.Object;

	DMXComponent = CreateDefaultSubobject<UDMXComponent>(TEXT("DMX"));
	DMXComponent->SetReceiveDMXFromPatch(true);
	DMXComponent->OnFixturePatchReceived.AddDynamic(this, &ATSAVDMXFixture::OnFixturePatchReceived);

	BaseVisual->SetMobility(EComponentMobility::Movable);
	YokeVisual->SetMobility(EComponentMobility::Movable);
	HeadVisual->SetMobility(EComponentMobility::Movable);
	LensVisual->SetMobility(EComponentMobility::Movable);
	// Fixtures need editor/runtime hit testing, but never simulate physics. Query
	// collision avoids Chaos mass generation for intentionally flat GDTF parts.
	for (UStaticMeshComponent* Part : { BaseVisual.Get(), YokeVisual.Get(), HeadVisual.Get(), LensVisual.Get() })
	{
		Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Part->SetCollisionResponseToAllChannels(ECR_Ignore);
		Part->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Part->SetGenerateOverlapEvents(false);
	}

	TargetPanDegrees = FMath::Lerp(PanMinDegrees, PanMaxDegrees, 0.5f);
	TargetTiltDegrees = FMath::Lerp(TiltMinDegrees, TiltMaxDegrees, 0.5f);
}

void ATSAVDMXFixture::BeginPlay()
{
	Super::BeginPlay();
	ApplyModelSetup();
	DMXComponent->SetReceiveDMXFromPatch(true);
}

void ATSAVDMXFixture::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyModelSetup();
	ApplyMotionAndBeam(0.0f, true);
}

void ATSAVDMXFixture::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ApplyMotionAndBeam(DeltaSeconds, false);
}

bool ATSAVDMXFixture::ShouldTickIfViewportsOnly() const
{
	return true;
}

#if WITH_EDITOR
void ATSAVDMXFixture::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ApplyModelSetup();
}
#endif

void ATSAVDMXFixture::ApplyPreviewValues()
{
	SetTargetsFromNormalized(
		FMath::Clamp(PreviewPan, 0.0f, 1.0f),
		FMath::Clamp(PreviewTilt, 0.0f, 1.0f),
		FMath::Clamp(PreviewDimmer, 0.0f, 1.0f),
		PreviewColor,
		0.0f);
	ApplyMotionAndBeam(0.0f, true);
}

void ATSAVDMXFixture::SetFixturePatch(UDMXEntityFixturePatch* FixturePatch)
{
	if (FixturePatch != IndividualPatch) IndividualPatch = nullptr;
	if (DMXComponent)
	{
		DMXComponent->SetFixturePatch(FixturePatch);
		DMXComponent->SetReceiveDMXFromPatch(true);
	}
}

bool ATSAVDMXFixture::SetIndividualPatchAddress(const int32 Universe, const int32 Address)
{
	UDMXEntityFixturePatch* Patch = GetFixturePatch();
	UDMXLibrary* Library = Patch ? Patch->GetParentLibrary() : nullptr;
	const int32 Span = Patch ? Patch->GetChannelSpan() : 0;
	if (!Library || !Patch->GetActiveMode() || !Patch->GetFixtureType()
		|| Universe < 1 || Universe > 63999 || Address < 1 || Span < 1 || Address + Span - 1 > 512) return false;
	bool bNeedsOwnPatch = Patch != IndividualPatch;
	if (GetWorld())
	{
		for (TActorIterator<ATSAVDMXFixture> It(GetWorld()); It; ++It)
		{
			if (*It != this && It->GetFixturePatch() == Patch) { bNeedsOwnPatch = true; break; }
		}
	}
	Modify();
	DMXComponent->Modify();
	Library->Modify();
	if (bNeedsOwnPatch)
	{
		FDMXEntityFixturePatchConstructionParams Params;
		Params.FixtureTypeRef = FDMXEntityFixtureTypeRef(Patch->GetFixtureType());
		Params.ActiveMode = Patch->GetActiveModeIndex();
		Params.UniverseID = Universe;
		Params.StartingAddress = Address;
		IndividualPatch = UDMXEntityFixturePatch::CreateFixturePatchInLibrary(Params, TEXT("Scene Fixture"));
		if (!IndividualPatch) return false;
		SetFixturePatch(IndividualPatch);
	}
	else
	{
		Patch->Modify();
		Patch->SetUniverseID(Universe);
		Patch->SetStartingChannel(Address);
	}
	MarkPackageDirty();
	Library->MarkPackageDirty();
	return GetFixturePatch()->GetUniverseID() == Universe && GetFixturePatch()->GetStartingChannel() == Address;
}

bool ATSAVDMXFixture::ApplyFixtureDefinition(const FTSAVDMXFixtureDefinition& Definition, const bool bApplyDefaultPatch)
{
	// Reusing a preview actor must never carry a blackout, subtractive filter
	// or other previous fixture's controls into the next catalog selection.
	LastAttributeValues.Map.Reset();
	PreviewEffects.Reset();
	FloorBeamOffset = FRotator::ZeroRotator;
	bFixedFloorAim = false;
	bPerimeterMount = false;
	OpticsTime = 0;
	FixtureDefinitionId = Definition.DefinitionId;
	GDTFSource = Definition.GDTFSource.LoadSynchronous();
	GDTFModeName = Definition.GDTFModeName;
	BaseMesh = Definition.BaseMesh.LoadSynchronous();
	YokeMesh = Definition.YokeMesh.LoadSynchronous();
	HeadMesh = Definition.HeadMesh.LoadSynchronous();
	LensMesh = Definition.LensMesh.LoadSynchronous();
	FixtureScale = FMath::Max(Definition.FixtureScale, 0.001f);
	ModelRotation = Definition.ModelRotation;
	auto SafeModelScale = [](const FVector& Scale)
	{
		return FVector(
			FMath::Clamp(FMath::Abs(Scale.X), 0.001, 1000.0),
			FMath::Clamp(FMath::Abs(Scale.Y), 0.001, 1000.0),
			FMath::Clamp(FMath::Abs(Scale.Z), 0.001, 1000.0));
	};
	BaseMeshScale = SafeModelScale(Definition.BaseMeshScale);
	YokeMeshScale = SafeModelScale(Definition.YokeMeshScale);
	HeadMeshScale = SafeModelScale(Definition.HeadMeshScale);
	LensMeshScale = SafeModelScale(Definition.LensMeshScale);
	BaseMeshOffset = Definition.BaseMeshOffset;
	YokeMeshOffset = Definition.YokeMeshOffset;
	HeadMeshOffset = Definition.HeadMeshOffset;
	PanPivotOffset = Definition.PanPivotOffset;
	TiltPivotOffset = Definition.TiltPivotOffset;
	PanPivotRotation = Definition.PanPivotRotation;
	TiltPivotRotation = Definition.TiltPivotRotation;
	PanMinDegrees = Definition.PanMinDegrees;
	PanMaxDegrees = Definition.PanMaxDegrees;
	TiltMinDegrees = Definition.TiltMinDegrees;
	TiltMaxDegrees = Definition.TiltMaxDegrees;
	PanSpeedDegreesPerSecond = FMath::Max(Definition.PanSpeedDegreesPerSecond, 0.0f);
	TiltSpeedDegreesPerSecond = FMath::Max(Definition.TiltSpeedDegreesPerSecond, 0.0f);
	LensOffset = Definition.LensOffset;
	LensMeshRotation = Definition.LensMeshRotation;
	BeamRotation = Definition.BeamRotation;
	MaximumIntensityLumens = FMath::Max(Definition.MaximumIntensityLumens, 0.0f);
	MinimumBeamAngleDegrees = Definition.MinimumBeamAngleDegrees;
	MaximumBeamAngleDegrees = Definition.MaximumBeamAngleDegrees;
	AttenuationRadiusCm = FMath::Max(Definition.AttenuationRadiusCm, 1.0f);

	UDMXEntityFixturePatch* DefaultPatch = nullptr;
	if (UDMXLibrary* Library = Definition.DMXLibrary.LoadSynchronous())
	{
		DefaultPatch = Cast<UDMXEntityFixturePatch>(Library->FindEntity(Definition.FixturePatchId));
	}
	if (bApplyDefaultPatch)
	{
		SetFixturePatch(DefaultPatch);
	}

	if (GDTFSource && GDTFSource->GetPathName().StartsWith(TEXT("/Game/DMX/GDTF_Fixtures/")))
	{
		ResolveCatalogGeometry(DefaultPatch ? DefaultPatch->GetActiveMode() : nullptr);
	}
	ApplyModelSetup();
	ApplyPreviewValues();
	if (!Definition.SupplementSource.IsEmpty()) return bShowReady && DefaultPatch;
	return GDTFSource != nullptr && (BaseMesh != nullptr || YokeMesh != nullptr || HeadMesh != nullptr || LensMesh != nullptr);
}

void ATSAVDMXFixture::ResolveCatalogGeometry(const FDMXFixtureMode* Mode)
{
	bool bHasPivot = false;
	// Some legacy imports lost nested axis transforms and clamped huge
	// authoring-unit corrections to 0.001. Use this profile's own dimensions.
	if (const auto* Layout = FindCatalogLayout())
	{
		const auto ReadVector = [Layout](const TCHAR* Key, FVector& Out)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Layout->TryGetArrayField(Key, Values) || Values->Num() != 3) return false;
			FVector Value;
			for (int32 I = 0; I < 3; ++I)
				if (!(*Values)[I]->TryGetNumber(Value[I]) || !FMath::IsFinite(Value[I]) || FMath::Abs(Value[I]) > 500) return false;
			Out = Value;
			return true;
		};
		const auto FitPart = [&ReadVector](const TCHAR* Key, UStaticMesh* Mesh, FVector& Scale)
		{
			FVector Desired;
			if (!Mesh || !ReadVector(Key, Desired) || Desired.GetMin() <= 0) return;
			const FVector Raw = Mesh->GetBoundingBox().GetSize();
			if (Raw.GetMin() <= UE_SMALL_NUMBER) return;
			if (Scale.GetMin() <= .001001 || Mesh->GetPathName().StartsWith(TEXT("/DMXFixtures/")))
				Scale = Desired / Raw;
		};
		FVector HeadSize;
		// Some imports chose a thin trim ring or one LED in place of a
		// moving housing. Use the head envelope only where one is described.
		if (ReadVector(TEXT("head"), HeadSize) && HeadSize.GetMin() > 1 &&
			(!HeadMesh || HeadMesh->GetBoundingBox().GetSize().Z * HeadMeshScale.Z < HeadSize.Z * .1))
		{
			if (auto* Housing = LoadObject<UStaticMesh>(nullptr,
				TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Head.SM_MovingHead_Head")))
			{
				HeadMesh = Housing;
				HeadMeshOffset = FVector::ZeroVector;
			}
		}
		FVector DiffuserSize;
		if (ReadVector(TEXT("diffuser"), DiffuserSize) && DiffuserSize.GetMin() > 0)
		{
			if (auto* Globe = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
			{
				LensMesh = Globe;
				const double Diameter = FMath::Min(DiffuserSize.X, DiffuserSize.Y);
				LensMeshScale = FVector(Diameter) / Globe->GetBoundingBox().GetSize();
				LensOffset = FVector(0, 0, -DiffuserSize.Z + Diameter * .5);
				LensMeshRotation = FRotator::ZeroRotator;
				BeamRotation = FRotator(-90, 0, 0);
				if (auto* Socket = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
				{
					const double Length = DiffuserSize.Z - Diameter * .8;
					BaseMesh = Socket;
					BaseMeshScale = FVector(Diameter * .55, Diameter * .55, Length) / Socket->GetBoundingBox().GetSize();
					BaseMeshOffset = FVector(0, 0, -Length * .5);
				}
			}
		}
		// A few legacy imports selected the moving body as the stationary
		// base, and assigned the yoke to the moving head instead.
		if (BaseMesh && HeadMesh && BaseMesh->GetName().Equals(TEXT("Body"), ESearchCase::IgnoreCase)
			&& HeadMesh->GetName().Equals(TEXT("Yoke"), ESearchCase::IgnoreCase) && Layout->HasField(TEXT("headPivot")))
		{
			YokeMesh = HeadMesh;
			YokeMeshScale = HeadMeshScale;
			YokeMeshOffset = FVector::ZeroVector;
			HeadMesh = BaseMesh;
			HeadMeshScale = BaseMeshScale;
			HeadMeshOffset = FVector::ZeroVector;
			BaseMesh = nullptr;
		}
		FitPart(TEXT("base"), BaseMesh, BaseMeshScale);
		FitPart(TEXT("yoke"), YokeMesh, YokeMeshScale);
		FitPart(TEXT("head"), HeadMesh, HeadMeshScale);
		// Some unit conversions shrink the original geometry below the
		// renderer's transform tolerance. Preserve the measured envelope
		// with renderable parts rather than leaving only the lens visible.
		if (BaseMesh && HeadMesh && YokeMesh && BaseMeshScale.GetMax() < .0001 &&
			HeadMeshScale.GetMax() < .001 && YokeMeshScale.GetMax() < .001)
		{
			auto* Body = LoadObject<UStaticMesh>(nullptr, TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Base.SM_MovingHead_Base"));
			auto* Arm = LoadObject<UStaticMesh>(nullptr, TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Yoke.SM_MovingHead_Yoke"));
			auto* Head = LoadObject<UStaticMesh>(nullptr, TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Head.SM_MovingHead_Head"));
			if (Body && Arm && Head)
			{
				BaseMesh = Body;
				YokeMesh = Arm;
				HeadMesh = Head;
				FitPart(TEXT("base"), BaseMesh, BaseMeshScale);
				FitPart(TEXT("yoke"), YokeMesh, YokeMeshScale);
				FitPart(TEXT("head"), HeadMesh, HeadMeshScale);
			}
		}
		// A yoke alone, or an unrenderable STEP shell, cannot support
		// an array. Use the enclosing body size from the profile.
		if (!HeadMesh && Layout->HasField(TEXT("lenses")) && Layout->HasField(TEXT("base")) &&
			((!BaseMesh && YokeMesh) || (BaseMesh && BaseMesh->GetName().EndsWith(TEXT("_STEP"))) || Layout->HasField(TEXT("pixelStrip"))))
		{
			const bool bStrip = Layout->HasField(TEXT("pixelStrip"));
			if (auto* Body = LoadObject<UStaticMesh>(nullptr, bStrip ? TEXT("/Engine/BasicShapes/Cube.Cube") :
				TEXT("/DMXFixtures/LightFixtures/Meshes/SM_Static_Base.SM_Static_Base")))
			{
				BaseMesh = Body;
				FVector Envelope;
				if (bStrip && ReadVector(TEXT("base"), Envelope))
				{
					BaseMeshScale = Envelope / Body->GetBoundingBox().GetSize();
					BaseMeshOffset = FVector(0, 0, -Envelope.Z * .5);
				}
				else FitPart(TEXT("base"), BaseMesh, BaseMeshScale);
			}
		}
		ReadVector(TEXT("yokePivot"), PanPivotOffset);
		bHasPivot = ReadVector(TEXT("headPivot"), TiltPivotOffset);
		if (bHasPivot && HeadMesh && HeadMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/")))
			ReadVector(TEXT("beam"), LensOffset);
		// Only light-emitting profiles can supply this field. Do not
		// invent a lens on accessory or controller definitions.
		FVector Aperture;
		if (!LensMesh && !Layout->HasField(TEXT("lenses")) && ReadVector(TEXT("aperture"), Aperture) && Aperture.GetMin() > 0)
		{
			if (auto* Glass = LoadObject<UStaticMesh>(nullptr,
				TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Lens.SM_MovingHead_Lens")))
			{
				const FVector Raw = Glass->GetBoundingBox().GetSize();
				if (Raw.GetMin() > UE_SMALL_NUMBER)
				{
					LensMesh = Glass;
					LensMeshScale = Aperture / Raw;
				}
			}
		}
	}
	// Earlier generated catalogs filled absent axes with generic moving-head
	// travel and put all fixed heads 40 cm away from the mounting point.
	if (Mode)
	{
		const auto HasAxis = [Mode](FName Axis)
		{
			return Mode->Functions.ContainsByPredicate([Axis](const FDMXFixtureFunction& Function)
			{
				return Function.Attribute.Name == Axis;
			});
		};
		if (!HasAxis(TEXT("Pan")))
		{
			PanMinDegrees = PanMaxDegrees = 0;
		}
		else if (PanMinDegrees == 0 && PanMaxDegrees == 1)
		{
			// Normalized placeholder in profiles without a physical range.
			PanMinDegrees = -270;
			PanMaxDegrees = 270;
		}
		if (!HasAxis(TEXT("Tilt")))
		{
			TiltMinDegrees = TiltMaxDegrees = 0;
			if (TiltPivotOffset.Equals(FVector(0, 0, 40))) TiltPivotOffset = FVector::ZeroVector;
			if (!HasAxis(TEXT("Pan")) && BaseMesh && !YokeMesh && HeadMesh &&
				HeadMesh->GetName() == TEXT("SM_MovingHead_Head") && !bHasPivot)
				HeadMesh = nullptr;
		}
		else if (TiltMinDegrees == 0 && TiltMaxDegrees == 1)
		{
			TiltMinDegrees = -135;
			TiltMaxDegrees = 135;
		}
	}
	// Invalid or missing source XML can leave the old upward default
	// pivot on an otherwise downward-facing stock moving assembly.
	if (!bHasPivot && TiltPivotOffset.Z > 0 && HeadMesh && HeadMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/"))
		&& (LensOffset.Z < 0 || TiltPivotOffset.Equals(FVector(0, 0, 40))))
	{
		TiltPivotOffset.Z = !YokeMesh && BaseMesh ? -BaseMesh->GetBoundingBox().GetSize().Z * BaseMeshScale.Z : -TiltPivotOffset.Z;
	}

	// The builder converts the mesh AND geometry transforms to XYZ. In that
	// frame a GDTF Beam emits down local Z. Old definitions used the parser's
	// intermediate -Y instead, casting the beam sideways through the housing.
	const FVector OldDirection = LensMeshRotation.RotateVector(-FVector::RightVector);
	const bool bDefaultEmitter = BeamRotation.IsNearlyZero() && LensOffset.Equals(FVector(20,0,0));
	if (BeamRotation.Vector().Equals(OldDirection, 0.001) || bDefaultEmitter)
	{
		BeamRotation = LensMeshRotation.RotateVector(-FVector::UpVector).Rotation();
	}
	if (BaseMesh && !HeadMesh && BaseMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/")))
	{
		const FVector Size = BaseMesh->GetBoundingBox().GetSize() * BaseMeshScale;
		// A beam exported in world coordinates can be several housing widths
		// off the mounting point. Keep legitimate off-centre apertures.
		if (FMath::Abs(LensOffset.X) > Size.X * 1.5 || FMath::Abs(LensOffset.Y) > Size.Y * 1.5)
			LensOffset.X = LensOffset.Y = 0;
	}
	if (HeadMesh && LensMesh && LensMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/")) &&
		FMath::Abs(BeamRotation.Vector().Y) > .95)
	{
		// For lateral projection optics keep the face on the correct side
		// even if the file describes its position in an ancestor's frame.
		const FBox Bounds = HeadMesh->GetBoundingBox();
		const bool bSubstitute = HeadMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/"));
		const double Center = HeadMeshOffset.Y + (bSubstitute ? 0 : Bounds.GetCenter().Y * HeadMeshScale.Y);
		const double Radius = Bounds.GetExtent().Y * HeadMeshScale.Y;
		if (FMath::Abs(LensOffset.Y - Center) > Radius + .5)
			LensOffset.Y = Center + FMath::Sign(LensOffset.Y - Center) * (Radius + .1);
	}
	if (PanPivotOffset.IsNearlyZero() && TiltPivotOffset.IsNearlyZero() && HeadMesh && YokeMesh &&
		!FMath::IsNearlyEqual(TiltMinDegrees, TiltMaxDegrees) && LensOffset.Z < 0)
	{
		// A few generic head assemblies specify only an absolute lens position.
		const double HalfHead = HeadMesh->GetBoundingBox().GetExtent().Z * HeadMeshScale.Z;
		if (-LensOffset.Z > 2 * HalfHead)
		{
			TiltPivotOffset.Z = LensOffset.Z + HalfHead;
			LensOffset.Z = -HalfHead;
		}
	}

	// Some profiles use geometry references or omit their beam position. Place
	// the virtual emitter at the front face, preserving explicit lens positions.
	if (bDefaultEmitter || (LensOffset.IsNearlyZero() && (!LensMesh || LensMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/")))))
	{
		const UStaticMesh* Body = HeadMesh ? HeadMesh.Get() : BaseMesh.Get();
		if (Body)
		{
			const FVector Scale = HeadMesh ? HeadMeshScale : BaseMeshScale;
			const FVector Offset = HeadMesh ? HeadMeshOffset : BaseMeshOffset - PanPivotOffset - TiltPivotOffset;
			const FBox Bounds = Body->GetBoundingBox();
			const FVector Axis = BeamRotation.Vector();
			const FVector HalfSize = Bounds.GetExtent() * Scale.GetAbs();
			LensOffset = Offset + Bounds.GetCenter() * Scale + Axis * FVector::DotProduct(Axis.GetAbs(), HalfSize);
		}
		else if (bDefaultEmitter)
		{
			LensOffset = FVector::ZeroVector;
		}
	}
}

void ATSAVDMXFixture::ApplyNormalizedDMX(
	const float Pan,
	const float Tilt,
	const float Dimmer,
	const FLinearColor Color,
	const float Zoom,
	const bool bSnap)
{
	SetTargetsFromNormalized(Pan, Tilt, Dimmer, Color, Zoom);
	ApplyMotionAndBeam(0.0f, bSnap);
}

UDMXEntityFixturePatch* ATSAVDMXFixture::GetFixturePatch() const
{
	return DMXComponent ? DMXComponent->GetFixturePatch() : nullptr;
}

void ATSAVDMXFixture::OnFixturePatchReceived(UDMXEntityFixturePatch* FixturePatch, const FDMXNormalizedAttributeValueMap& ValuePerAttribute)
{
	FDMXNormalizedAttributeValueMap Input=ValuePerAttribute;
	const FIntPoint Dimensions=GetMatrixDimensions();
	if (FixturePatch) for (int32 Y=0; Y<Dimensions.Y; ++Y) for (int32 X=0; X<Dimensions.X; ++X) {
		TMap<FDMXAttributeName,float> CellValues;
		if (FixturePatch->GetNormalizedMatrixCellValues(FIntPoint(X,Y),CellValues))
			for (const auto& Pair : CellValues) Input.Map.Add(FDMXAttributeName(MatrixAttributeKey(FIntPoint(X,Y),Pair.Key.Name)),Pair.Value);
	}
	ApplyAttributeValues(Input);
}

FTSAVFixturePlayback ATSAVDMXFixture::CapturePlayback() const
{
	FTSAVFixturePlayback Result;
	Result.Attributes=LastAttributeValues;
	Result.Effects=PreviewEffects;
	Result.Time=OpticsTime;
	FMemory::Memcpy(Result.Starts,MotionStart,sizeof(MotionStart));
	Result.Pan=TargetPanDegrees; Result.Tilt=TargetTiltDegrees;
	Result.Dimmer=TargetDimmer; Result.Zoom=TargetZoom; Result.Color=TargetColor;
	return Result;
}

void ATSAVDMXFixture::RestorePlayback(FTSAVFixturePlayback&& Snapshot)
{
	// Replace the entire map so attributes introduced only in the preview disappear.
	LastAttributeValues=MoveTemp(Snapshot.Attributes);
	PreviewEffects=MoveTemp(Snapshot.Effects);
	OpticsTime=Snapshot.Time;
	FMemory::Memcpy(MotionStart,Snapshot.Starts,sizeof(MotionStart));
	TargetPanDegrees=Snapshot.Pan; TargetTiltDegrees=Snapshot.Tilt;
	TargetDimmer=Snapshot.Dimmer; TargetZoom=Snapshot.Zoom; TargetColor=Snapshot.Color;
	ApplyMotionAndBeam(0.f,true);
}

void ATSAVDMXFixture::ApplyAttributeValues(const FDMXNormalizedAttributeValueMap& ValuePerAttribute, const bool bSnap)
{
	for (const auto& Pair : ValuePerAttribute.Map)
		if (FMath::IsFinite(Pair.Value)) LastAttributeValues.Map.Add(FDMXAttributeName(FName(*CanonicalizeAttribute(Pair.Key.Name))), FMath::Clamp(Pair.Value, 0.0f, 1.0f));
	float PanValue = AxisValue(TargetPanDegrees,false);
	float TiltValue = AxisValue(TargetTiltDegrees,true);
	float DimmerValue = TargetDimmer;
	float ZoomValue = TargetZoom;
	float RedValue = TargetColor.R;
	float GreenValue = TargetColor.G;
	float BlueValue = TargetColor.B;

	FindAttributeValue(ValuePerAttribute, PanAttribute, { TEXT("pan") }, PanValue);
	FindAttributeValue(ValuePerAttribute, TiltAttribute, { TEXT("tilt") }, TiltValue);
	FindAttributeValue(ValuePerAttribute, DimmerAttribute, { TEXT("dimmer"), TEXT("intensity"), TEXT("masterdimmer") }, DimmerValue);
	FindAttributeValue(ValuePerAttribute, ZoomAttribute, { TEXT("zoom"), TEXT("beamangle") }, ZoomValue);

	const bool bHasRed = FindAttributeValue(ValuePerAttribute, RedAttribute, { TEXT("coloraddr"), TEXT("colorrgbred"), TEXT("red") }, RedValue);
	const bool bHasGreen = FindAttributeValue(ValuePerAttribute, GreenAttribute, { TEXT("coloraddg"), TEXT("colorrgbgreen"), TEXT("green") }, GreenValue);
	const bool bHasBlue = FindAttributeValue(ValuePerAttribute, BlueAttribute, { TEXT("coloraddb"), TEXT("colorrgbblue"), TEXT("blue") }, BlueValue);
	const FLinearColor Color = bHasRed || bHasGreen || bHasBlue ? FLinearColor(RedValue, GreenValue, BlueValue) : TargetColor;

	SetTargetsFromNormalized(PanValue, TiltValue, DimmerValue, Color, ZoomValue);
	ApplyMotionAndBeam(0.0f, bSnap);
}

FDMXNormalizedAttributeValueMap ATSAVDMXFixture::GetAttributeValues() const
{
	FDMXNormalizedAttributeValueMap Result = LastAttributeValues;
	if (const auto* Patch = GetFixturePatch()) if (const auto* Mode = Patch->GetActiveMode()) for (const auto& Function : Mode->Functions)
	{
		const FDMXAttributeName Name(FName(*CanonicalizeAttribute(Function.Attribute.Name)));
		if (!Name.Name.IsNone() && !Result.Map.Contains(Name)) {
			const uint64 Maximum = Function.GetNumChannels() >= 4 ? MAX_uint32 : (1ULL << (8*Function.GetNumChannels()))-1;
			Result.Map.Add(Name,FMath::Clamp(static_cast<float>(static_cast<double>(Function.DefaultValue)/Maximum),0.0f,1.0f));
		}
	}
	for (FName Name : {TEXT("Shutter"),TEXT("Strobe"),TEXT("Iris"),TEXT("Frost"),TEXT("ColorWheel"),TEXT("Cyan"),TEXT("Magenta"),TEXT("Yellow"),TEXT("CTO"),TEXT("Gobo"),TEXT("GoboRotation"),TEXT("GoboSpin"),TEXT("Prism"),TEXT("PrismRotation"),TEXT("BladeTop"),TEXT("BladeBottom"),TEXT("BladeLeft"),TEXT("BladeRight"),TEXT("ColorAdd_W"),TEXT("ColorAdd_A")})
		Result.Map.Add(FDMXAttributeName(Name),OpticsAttribute(Name,Name==TEXT("Shutter") || Name==TEXT("Iris") ? 1.0f : Name==TEXT("GoboSpin") ? 0.5f : 0.0f));
	Result.Map.Add(FDMXAttributeName(TEXT("Focus")), OpticsAttribute(TEXT("Focus"), 1.f));
	Result.Map.Add(FDMXAttributeName(PanAttribute), GetPreviewChannel(TEXT("Pan")));
	Result.Map.Add(FDMXAttributeName(TiltAttribute), GetPreviewChannel(TEXT("Tilt")));
	Result.Map.Add(FDMXAttributeName(DimmerAttribute), TargetDimmer);
	Result.Map.Add(FDMXAttributeName(RedAttribute), TargetColor.R);
	Result.Map.Add(FDMXAttributeName(GreenAttribute), TargetColor.G);
	Result.Map.Add(FDMXAttributeName(BlueAttribute), TargetColor.B);
	Result.Map.Add(FDMXAttributeName(ZoomAttribute), TargetZoom);
	const FIntPoint Dimensions=GetMatrixDimensions();
	if (Dimensions.X>0) for (int32 Y=0; Y<Dimensions.Y; ++Y) for (int32 X=0; X<Dimensions.X; ++X) {
		const FIntPoint Cell(X,Y);
		for (const auto& Entry : GetFixturePatch()->GetActiveMode()->FixtureMatrixConfig.CellAttributes) {
			const FDMXAttributeName Key(MatrixAttributeKey(Cell,Entry.Attribute.Name));
			const uint64 Max=Entry.GetNumChannels()>=4 ? MAX_uint32 : (1ULL<<(8*Entry.GetNumChannels()))-1;
			if (!Result.Map.Contains(Key)) Result.Map.Add(Key,FMath::Clamp(static_cast<float>(static_cast<double>(Entry.DefaultValue)/Max),0.0f,1.0f));
		}
		for (FName Attribute : {TEXT("Dimmer"),TEXT("Red"),TEXT("Green"),TEXT("Blue")}) {
			const FDMXAttributeName Key(MatrixAttributeKey(Cell,Attribute)); if (!Result.Map.Contains(Key)) Result.Map.Add(Key,1.0f);
		}
	}
	// Cached aliases must reflect the latest target, including direct normalized updates.
	for (auto& Pair : Result.Map)
	{
		const FString Key = CanonicalizeAttribute(Pair.Key.Name);
		if (Key == TEXT("pan")) Pair.Value = Result.Map[FDMXAttributeName(PanAttribute)];
		else if (Key == TEXT("tilt")) Pair.Value = Result.Map[FDMXAttributeName(TiltAttribute)];
		else if (Key == TEXT("dimmer") || Key == TEXT("intensity") || Key == TEXT("masterdimmer")) Pair.Value = TargetDimmer;
		else if (Key == TEXT("red") || Key == TEXT("coloraddr") || Key == TEXT("colorrgbred")) Pair.Value = TargetColor.R;
		else if (Key == TEXT("green") || Key == TEXT("coloraddg") || Key == TEXT("colorrgbgreen")) Pair.Value = TargetColor.G;
		else if (Key == TEXT("blue") || Key == TEXT("coloraddb") || Key == TEXT("colorrgbblue")) Pair.Value = TargetColor.B;
		else if (Key == TEXT("zoom") || Key == TEXT("beamangle")) Pair.Value = TargetZoom;
	}
	return Result;
}

FString ATSAVDMXFixture::CaptureTSAVState() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), 1);
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	// Persist this class's editable configuration, excluding component/status references.
	for (TFieldIterator<FProperty> It(StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (!It->HasAnyPropertyFlags(CPF_Edit | CPF_SaveGame) || It->HasAnyPropertyFlags(CPF_EditConst | CPF_Transient)) continue;
		FString Value;
		It->ExportText_InContainer(0, Value, this, this, const_cast<ATSAVDMXFixture*>(this), PPF_None);
		Properties->SetStringField(It->GetName(), Value);
	}
	Root->SetObjectField(TEXT("properties"), Properties);
	if (!CustomGobos.IsEmpty()) FTSAVCustomGobo::Encode(*Root,CustomGobos);
	TSharedRef<FJsonObject> Attributes = MakeShared<FJsonObject>();
	for (const auto& Pair : GetAttributeValues().Map) Attributes->SetNumberField(Pair.Key.Name.ToString(), Pair.Value);
	Root->SetObjectField(TEXT("attributes"), Attributes);
	if (UDMXEntityFixturePatch* Patch = GetFixturePatch())
	{
		if (const FDMXFixtureMode* Mode = Patch->GetActiveMode())
		{
			FString ModeJson;
			FJsonObjectConverter::UStructToJsonObjectString(*Mode, ModeJson);
			Root->SetStringField(TEXT("mode"), ModeJson);
			Root->SetNumberField(TEXT("universe"), Patch->GetUniverseID());
			Root->SetNumberField(TEXT("address"), Patch->GetStartingChannel());
		}
	}
	FString Result;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
	return Result;
}

bool ATSAVDMXFixture::SetStandaloneMode(const FDMXFixtureMode& Mode, int32 Universe, int32 Address)
{
	if (!IsValidSavedMode(Mode) || Universe<1 || Universe>63999 || Address<1 || Address>512 || Address+Mode.ChannelSpan-1>512) return false;
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(CaptureTSAVState()),Root)) return false;
	FString ModeJson; FJsonObjectConverter::UStructToJsonObjectString(Mode,ModeJson);
	Root->SetStringField(TEXT("mode"),ModeJson); Root->SetNumberField(TEXT("universe"),Universe); Root->SetNumberField(TEXT("address"),Address);
	FString Json; FJsonSerializer::Serialize(Root.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));
	return RestoreTSAVState(Json);
}

bool ATSAVDMXFixture::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State), Root) || !Root) return false;
	int32 Version = 0;
	if (!Root->TryGetNumberField(TEXT("version"), Version) || Version != 1) return false;
	FString ModeJson;
	FDMXFixtureMode Mode;
	int32 Universe = 1, Address = 1;
	const bool bHasMode = Root->TryGetStringField(TEXT("mode"), ModeJson);
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!Root->TryGetObjectField(TEXT("properties"), Properties)) return false;
	TArray<FTSAVCustomGobo> Wheel;
	FString WheelError;
	if (Root->HasField(TEXT("customGobos")) && !FTSAVCustomGobo::Decode(*Root,Wheel,WheelError)) return false;
	if (bHasMode)
	{
		if (!FJsonObjectConverter::JsonObjectStringToUStruct(ModeJson, &Mode)
			|| !Root->TryGetNumberField(TEXT("universe"), Universe) || !Root->TryGetNumberField(TEXT("address"), Address)
			|| Universe < 1 || Universe > 63999 || Address < 1 || Address > 512) return false;
		int32 Footprint = Mode.ChannelSpan;
		if (!IsValidSavedMode(Mode) && !RecoverCatalogMode(**Properties, Mode, Footprint)) return false;
		if (Address + Footprint - 1 > 512) return false;
	}
	// Validate property text in isolated value buffers before modifying this actor.
	for (const auto& Pair : (*Properties)->Values)
	{
		FProperty* Property = FindFProperty<FProperty>(StaticClass(), *Pair.Key);
		if (!Property || Property->GetOwnerStruct() != StaticClass() || !Property->HasAnyPropertyFlags(CPF_Edit | CPF_SaveGame)
			|| Property->HasAnyPropertyFlags(CPF_EditConst | CPF_Transient)) return false;
		FString Text;
		if (!Pair.Value->TryGetString(Text)) return false;
		void* Value = FMemory::Malloc(Property->GetSize(), Property->GetMinAlignment());
		Property->InitializeValue(Value);
		const bool bValid = Property->ImportText_Direct(*Text, Value, this, PPF_None) != nullptr;
		Property->DestroyValue(Value);
		FMemory::Free(Value);
		if (!bValid) return false;
	}
	FDMXNormalizedAttributeValueMap Attributes;
	const TSharedPtr<FJsonObject>* AttributeJson = nullptr;
	if (Root->TryGetObjectField(TEXT("attributes"), AttributeJson))
	{
		for (const auto& Pair : (*AttributeJson)->Values)
		{
			double Value;
			if (!Pair.Value->TryGetNumber(Value) || !FMath::IsFinite(Value) || Value < 0.0 || Value > 1.0) return false;
			Attributes.Map.Add(FDMXAttributeName(FName(*Pair.Key)), Value);
		}
	}
	CustomGobos = MoveTemp(Wheel);
	CalibrationGain = FLinearColor::White;
	PreviewEffects.Reset();
	FloorBeamOffset = FRotator::ZeroRotator;
	bFixedFloorAim = false;
	bPerimeterMount = false;
	for (const auto& Pair : (*Properties)->Values)
		FindFProperty<FProperty>(StaticClass(), *Pair.Key)->ImportText_InContainer(*Pair.Value->AsString(), this, this, PPF_None);
	// 5.9.4 assigned the same displayed home to each floor fixture but baked a
	// different wall-target correction into its profile. Keep stored channels.
	if (!(*Properties)->HasField(TEXT("bPerimeterMount")) &&
		(bFixedFloorAim || (PreviewPan==.5f && PreviewTilt==.45f && (PanOffsetDegrees!=0.f || TiltOffsetDegrees!=0.f))))
	{
		bPerimeterMount=true;
		PanOffsetDegrees=TiltOffsetDegrees=0.f;
		FloorBeamOffset=FRotator::ZeroRotator;
	}
	if (bHasMode)
	{
		RestoredPatchLibrary = NewObject<UDMXLibrary>(this, NAME_None, RF_Transactional);
		// The property exists at runtime; UE's convenience name accessor is editor-only.
		auto* PortProperty = FindFProperty<FStructProperty>(UDMXLibrary::StaticClass(), TEXT("PortReferences"));
		if (PortProperty)
		{
			auto* Ports = PortProperty->ContainerPtrToValuePtr<FDMXLibraryPortReferences>(RestoredPatchLibrary);
			for (const auto& Port : FDMXPortManager::Get().GetInputPorts()) Ports->InputPortReferences.Emplace(Port->GetPortGuid(), true);
			for (const auto& Port : FDMXPortManager::Get().GetOutputPorts()) Ports->OutputPortReferences.Emplace(Port->GetPortGuid(), true);
			RestoredPatchLibrary->UpdatePorts();
		}
		FDMXEntityFixtureTypeConstructionParams TypeParams;
		TypeParams.ParentDMXLibrary = RestoredPatchLibrary;
		TypeParams.Modes.Add(Mode);
		UDMXEntityFixtureType* Type = UDMXEntityFixtureType::CreateFixtureTypeInLibrary(TypeParams, TEXT("Saved Mode"), false);
		FDMXEntityFixturePatchConstructionParams PatchParams;
		PatchParams.FixtureTypeRef = FDMXEntityFixtureTypeRef(Type);
		PatchParams.UniverseID = Universe;
		PatchParams.StartingAddress = Address;
		IndividualPatch = UDMXEntityFixturePatch::CreateFixturePatchInLibrary(PatchParams, TEXT("Saved Fixture"), false);
		SetFixturePatch(IndividualPatch);
		if (!IndividualPatch) return false;
	}
	else SetFixturePatch(nullptr);
	LastAttributeValues.Map.Reset();
	ApplyModelSetup();
	if(FixtureDefinitionId.ToString().StartsWith(TEXT("SX_")) && !bShowReady) return false;
	ApplyAttributeValues(Attributes, true);
	return true;
}

bool ATSAVDMXFixture::MountUplight(const FVector& FloorCenter)
{
	if (!BeamLight || FloorCenter.ContainsNaN()) return false;

	// GDTF hanging profiles have the head below their mounting plane. Invert
	// the model once, keeping the actor's yaw aligned with its assigned wall.
	const double PivotZ = TiltPivot->GetComponentLocation().Z - ModelRoot->GetComponentLocation().Z;
	const double LensZ = LensRoot->GetComponentLocation().Z - ModelRoot->GetComponentLocation().Z;
	if ((FMath::Abs(PivotZ) > 1.0 ? PivotZ : LensZ) < 0)
	{
		ModelRotation = (FQuat(FVector::ForwardVector, UE_DOUBLE_PI) * ModelRotation.Quaternion()).Rotator();
		ModelRoot->SetRelativeRotation(ModelRotation);
	}

	// The actor's yaw already faces its wall. Use the same travel for every
	// uplight, including fixed PARs with no hardware pan or tilt channels.
	bPerimeterMount=true;
	bFixedFloorAim=FMath::IsNearlyEqual(TiltMinDegrees,TiltMaxDegrees);
	PreviewPan=.50f;
	PreviewTilt=.45f;
	ApplyNormalizedDMX(PreviewPan,PreviewTilt,TargetDimmer,TargetColor,TargetZoom);

	// Seat the level housing in the actual starting pose.
	FBox Housing(ForceInit), Base(ForceInit);
	TInlineComponentArray<UPrimitiveComponent*> Parts(this);
	for (const auto* Part : Parts)
	{
		if (!Part->IsVisible() || Part->bHiddenInGame) continue;
		const auto* Mesh = Cast<UStaticMeshComponent>(Part);
		if (!(Mesh && Mesh->GetStaticMesh()) && !Part->ComponentHasTag(TEXT("ShowFixture"))) continue;
		const FBox Box = Part->CalcBounds(Part->GetComponentTransform()).GetBox();
		Housing += Box;
		if (Part->GetAttachParent() == ModelRoot) Base += Box;
	}
	if (!Housing.IsValid) return false;
	const FVector Center = Base.IsValid ? Base.GetCenter() : Housing.GetCenter();
	AddActorWorldOffset(FloorCenter - FVector(Center.X, Center.Y, Housing.Min.Z));

	return true;
}

void ATSAVDMXFixture::PerimeterPose(float Pan, float Tilt, FQuat& PanPose, FQuat& TiltPose, FQuat& LensPose) const
{
	const FQuat Model=ModelRotation.Quaternion();
	PanPose=PanPivotRotation.Quaternion();
	TiltPose=TiltPivotRotation.Quaternion();
	LensPose=FloorLensRest;
	const double Yaw=FMath::DegreesToRadians(double(Pan));
	const FVector Direction=FQuat(FVector::UpVector,Yaw).RotateVector(
		FQuat(FVector::RightVector,FMath::DegreesToRadians(double(Tilt))).RotateVector(FVector::UpVector));
	if (bFixedFloorAim)
	{
		const FVector Local=(Model*PanPose*TiltPose).UnrotateVector(Direction);
		LensPose=FQuat::FindBetweenNormals(FloorLensRest.GetForwardVector(),Local)*FloorLensRest;
		return;
	}
	// Turn the yoke so its hinge lies across the wash, then tip the complete
	// head. Imported rigs may have a reversed Z axis or a different rest pose.
	const FVector Axis=FMath::Abs(BeamRotation.Vector().X)>.999 ? -FVector::RightVector : FVector::ForwardVector;
	const FVector Hinge=(Model*PanPose*TiltPose).RotateVector(Axis);
	const double Swivel=Yaw+UE_DOUBLE_PI*.5-FMath::Atan2(Hinge.Y,Hinge.X);
	PanPose=Model.Inverse()*FQuat(FVector::UpVector,Swivel)*Model*PanPose;
	const FVector Local=(Model*PanPose).UnrotateVector(Direction);
	TiltPose=FQuat::FindBetweenNormals((TiltPose*LensPose).GetForwardVector(),Local)*TiltPose;
}

FVector ATSAVDMXFixture::FloorLensCenter(const FQuat& Aim, double* OutFace) const
{
	// Floor PAR profiles use a stock disk recessed in a solid housing. Tip
	// the glass with the beam about the rim, not the mesh's distant pivot.
	if (!BaseMesh || HeadMesh || !LensMesh || RepeatedLensCount ||
		!LensMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Lens.")) ||
		FMath::Abs(FloorLensRest.GetForwardVector().Z)<.99) return LensRoot->GetRelativeLocation();
	const FTransform Body = BaseVisual->GetComponentTransform().GetRelativeTransform(TiltPivot->GetComponentTransform());
	const FBox Box = BaseVisual->CalcBounds(Body).GetBox();
	const double Sign = FMath::Sign(FloorLensRest.GetForwardVector().Z);
	const double Radius = (LensMesh->GetBoundingBox().GetExtent()*LensMeshScale).GetAbsMax();
	const double Face = Sign>0 ? Box.Max.Z : Box.Min.Z;
	if (OutFace) *OutFace=Face;
	FVector Center = LensOffset;
	Center.Z = Face + Sign*(.08 + Radius*Aim.GetForwardVector().Size2D());
	return Center;
}

void ATSAVDMXFixture::ApplyFloorOptics(const FQuat& Aim, bool bBuildRim)
{
	LensRoot->SetRelativeRotation(Aim);
	double Face=TNumericLimits<double>::Max();
	const FVector Center=FloorLensCenter(Aim,&Face);
	if (Face==TNumericLimits<double>::Max()) return;
	const FQuat Glass = Aim * FloorLensRest.Inverse() * LensMeshRotation.Quaternion();
	const FBox Disk = LensMesh->GetBoundingBox();
	const double Sign = FMath::Sign(FloorLensRest.GetForwardVector().Z);
	const double Radius = (Disk.GetExtent()*LensMeshScale).GetAbsMax();
	LensRoot->SetRelativeLocation(Center);
	LensVisual->SetRelativeLocationAndRotation(Center-Glass.RotateVector(Disk.GetCenter()*LensMeshScale), Glass);
	if (!bBuildRim || !HousingMaterial) return;

	// A dark bezel connects the raised edge of the glass to the level can.
	// Reuse the otherwise empty aperture mesh on these single-lens models.
	constexpr int32 Segments=32;
	TArray<FVector> Points, Normals;
	TArray<int32> Triangles;
	const FVector Lip(Center.X,Center.Y,Face-Sign*.5);
	for (int32 I=0; I<Segments; ++I)
	{
		const double Angle=-Sign*2.*UE_DOUBLE_PI*I/Segments;
		const FVector Radial(FMath::Cos(Angle),FMath::Sin(Angle),0);
		const FVector Edge=Glass.RotateVector(Radial);
		Points.Add(Lip+Radial*(Radius+.25));
		Points.Add(Center+Edge*(Radius+.22));
		Points.Add(Center+Edge*(Radius*.94)+Aim.GetForwardVector()*.06);
		Normals.Add(Radial);
		Normals.Add((Edge+Aim.GetForwardVector()).GetSafeNormal());
		Normals.Add(Aim.GetForwardVector());
		const int32 A=3*I, B=3*((I+1)%Segments);
		Triangles.Append({A,B,B+1,A,B+1,A+1,A+1,B+1,B+2,A+1,B+2,A+2});
	}
	EmitterFaces->CreateMeshSection_LinearColor(0,Points,Triangles,Normals,TArray<FVector2D>(),TArray<FLinearColor>(),TArray<FProcMeshTangent>(),false);
	EmitterFaces->SetMaterial(0,HousingMaterial);
}

bool ATSAVDMXFixture::AimFloorBeam(const FVector& WorldTarget)
{
	if (!HasFixedFloorAim() || WorldTarget.ContainsNaN() || WorldTarget.Equals(BeamLight->GetComponentLocation(),.01)) return false;
	const FQuat Rest = LensRoot->GetRelativeRotation().Quaternion() * FloorBeamOffset.Quaternion().Inverse();
	const FVector Target = TiltPivot->GetComponentTransform().InverseTransformPosition(WorldTarget);
	// The aperture moves a little as it tilts. Refine from its new center.
	for (int32 Pass=0; Pass<6; ++Pass)
	{
		const FVector Direction = (Target-LensRoot->GetRelativeLocation()).GetSafeNormal();
		if (Direction.IsNearlyZero()) break;
		FloorBeamOffset = FQuat::FindBetweenNormals(FVector::ForwardVector, Rest.UnrotateVector(Direction)).Rotator();
		ApplyFloorOptics(Rest*FloorBeamOffset.Quaternion(),false);
		if ((Target-LensRoot->GetRelativeLocation()).GetSafeNormal().Equals(Direction,1.e-6)) break;
	}
	ApplyFloorOptics(Rest*FloorBeamOffset.Quaternion());
	return true;
}

void ATSAVDMXFixture::ApplyModelSetup()
{
	if (!ModelRoot)
	{
		return;
	}

	ModelRoot->SetRelativeScale3D(FVector(FMath::Max(FixtureScale, 0.001f)));
	ModelRoot->SetRelativeRotation(ModelRotation);
	BaseVisual->SetStaticMesh(BaseMesh);
	YokeVisual->SetStaticMesh(YokeMesh);
	HeadVisual->SetStaticMesh(HeadMesh);
	LensVisual->SetStaticMesh(LensMesh);
	BaseVisual->SetRelativeScale3D(BaseMeshScale);
	YokeVisual->SetRelativeScale3D(YokeMeshScale);
	HeadVisual->SetRelativeScale3D(HeadMeshScale);
	LensVisual->SetRelativeScale3D(LensMeshScale);
	BaseVisual->SetRelativeLocation(BaseMeshOffset);
	YokeVisual->SetRelativeLocation(YokeMeshOffset);
	HeadVisual->SetRelativeLocation(HeadMeshOffset);
	PanPivot->SetRelativeLocation(PanPivotOffset);
	TiltPivot->SetRelativeLocation(TiltPivotOffset);
	// The engine's generic lens is a thin disk still in the moving head's
	// coordinate system. Scaling its thickness also scales the distance to
	// that old pivot (metres on some profiles). Align the actual disk center
	// to the GDTF emitter without changing an authored model's own pivot.
	FVector LensCenter = FVector::ZeroVector;
	if (LensMesh && !FixtureDefinitionId.IsNone())
	{
		const FBox LensBounds = LensMesh->GetBoundingBox();
		const FVector Offset = LensBounds.GetCenter() * LensMeshScale;
		if (LensMesh->GetPathName().StartsWith(TEXT("/DMXFixtures/LightFixtures/Meshes/SM_MovingHead_Lens.")) ||
			Offset.GetAbsMax() > 2 * (LensBounds.GetSize() * LensMeshScale).GetAbsMax())
			LensCenter = LensMeshRotation.RotateVector(Offset);
	}
	LensVisual->SetRelativeLocation(LensOffset - LensCenter);
	LensVisual->SetRelativeRotation(LensMeshRotation);
	LensRoot->SetRelativeLocation(LensOffset);
	LensRoot->SetRelativeRotation(BeamRotation);

	// Keep authored finishes. Legacy 3DS conversions may have no material at
	// all, in which case the engine renders the checkerboard default surface.
	for (UStaticMeshComponent* Part : { BaseVisual.Get(), YokeVisual.Get(), HeadVisual.Get() })
	{
		for (int32 Index = 0; Index < Part->GetNumMaterials(); ++Index)
		{
			UMaterialInterface* Material = Part->GetMaterial(Index);
			if (Material == HousingMaterial)
			{
				Part->SetMaterial(Index, nullptr);
				Material = Part->GetMaterial(Index);
			}
			const bool bSocket = Part == BaseVisual.Get() && BaseMesh && LensMesh &&
				BaseMesh->GetName() == TEXT("Cylinder") && LensMesh->GetName() == TEXT("Sphere");
			const bool bStrip = Part == BaseVisual.Get() && BaseMesh && BaseMesh->GetName() == TEXT("Cube") && !FixtureDefinitionId.IsNone();
			if (HousingMaterial && (bSocket || bStrip || !Material || Material == UMaterial::GetDefaultMaterial(MD_Surface)))
			{
				Part->SetMaterial(Index, HousingMaterial);
			}
		}
	}
	BuildEmitterFaces();
	AlignFallbackParts();
	LensVisual->SetVisibility(RepeatedLensCount == 0);
	bShowReady=LoadShowParts();
	// Restore after the matrix and fallback loaders have registered the lens.
	FloorLensRest=LensRoot->GetRelativeRotation().Quaternion();
	if (!bPerimeterMount && HasFixedFloorAim()) ApplyFloorOptics(FloorLensRest*FloorBeamOffset.Quaternion());
	if (LensMaterial && !FixtureDefinitionId.IsNone() &&
		(RepeatedLensCount > 0 || (LensMesh && LensVisual->GetNumMaterials() == 1)))
	{
		if (!DynamicLens) DynamicLens = UMaterialInstanceDynamic::Create(LensMaterial, this);
		if (RepeatedLensCount > 0) EmitterFaces->SetMaterial(0, DynamicLens);
		else LensVisual->SetMaterial(0, DynamicLens);
	}
	else if (DynamicLens && !bShowReady)
	{
		LensVisual->SetMaterial(0, nullptr);
		DynamicLens = nullptr;
	}

	BeamLight->SetIntensityUnits(ELightUnits::Lumens);
	BeamLight->SetAttenuationRadius(FMath::Max(AttenuationRadiusCm, 1.0f));
	BeamLight->SetInnerConeAngle(FMath::Max(1.0f, MinimumBeamAngleDegrees * 0.7f));
	BeamLight->SetOuterConeAngle(FMath::Clamp(MaximumBeamAngleDegrees, 1.0f, 89.0f));
}

void ATSAVDMXFixture::AlignFallbackParts()
{
	// The stock engine models stand upright and have pivots belonging to
	// their original assembly. GDTF parts hang below the mounting origin.
	// Orient and center only those substitute parts, leaving authored mesh
	// transforms untouched.
	if (FixtureDefinitionId.IsNone()) return;
	const auto Stock = [](UStaticMesh* Mesh)
	{
		return Mesh && Mesh->GetPathName().StartsWith(TEXT("/DMXFixtures/LightFixtures/Meshes/"));
	};
	const FQuat Down(FVector::ForwardVector, UE_DOUBLE_PI);
	const auto Align = [](UStaticMeshComponent* Part, const FVector& Center, const FVector& Scale, const FQuat& Orientation)
	{
		Part->SetRelativeScale3D(Scale);
		Part->SetRelativeRotation(Orientation);
		Part->SetRelativeLocation(Center - Orientation.RotateVector(Part->GetStaticMesh()->GetBoundingBox().GetCenter() * Scale));
	};
	FVector Emitter = LensRoot->GetRelativeLocation();
	if (Stock(HeadMesh) && LensMesh && !RepeatedLensCount)
	{
		// A zero beam transform places the origin inside a substitute
		// solid. Put both the light and its glass just outside that face.
		const FVector Axis = LensRoot->GetRelativeRotation().Vector();
		const int32 Face = FMath::Abs(Axis.Z) > .9 ? 2 : FMath::Abs(Axis.Y) > .9 ? 1 : 0;
		const double Radius = HeadMesh->GetBoundingBox().GetExtent()[Face] * HeadMeshScale[Face];
		if (FMath::Abs(Axis[Face]) > .9 && FMath::Abs(Emitter[Face]) < Radius * .5)
		{
			const double Direction = FMath::Abs(Emitter[Face]) > .5 ? FMath::Sign(Emitter[Face]) : FMath::Sign(Axis[Face]);
			FVector Shift = FVector::ZeroVector;
			Shift[Face] = Direction * (Radius + .24) - Emitter[Face];
			Emitter += Shift;
			LensVisual->SetRelativeLocation(LensVisual->GetRelativeLocation() + Shift);
			LensRoot->SetRelativeLocation(Emitter);
		}
	}
	const FQuat PanRest = PanPivotRotation.Quaternion();
	const FVector HeadPivot = PanPivotOffset + PanRest.RotateVector(TiltPivotOffset);
	const bool bFixed = FMath::IsNearlyEqual(PanMinDegrees, PanMaxDegrees) && FMath::IsNearlyEqual(TiltMinDegrees, TiltMaxDegrees);
	const bool bPanel = RepeatedLensCount > 0 && (bFixed || !HeadMesh);
	const bool bUpright = HeadPivot.Z > 1 || (FMath::Abs(HeadPivot.Z) <= 1 && Emitter.Z > 1);
	const double Sign = bUpright ? 1.0 : -1.0;
	const FQuat Mount = bUpright ? FQuat::Identity : Down;
	const FBox ArrayBox = RepeatedLensCount ? EmitterFaces->CalcBounds(FTransform::Identity).GetBox() : FBox(ForceInit);
	if (ArrayBox.IsValid && HeadMesh && !Stock(HeadMesh) && !BaseMesh && YokeMesh && bFixed)
	{
		const double Face = HeadMeshOffset.Z + HeadMesh->GetBoundingBox().Min.Z * HeadMeshScale.Z;
		if (Face > ArrayBox.Min.Z + 1)
			HeadVisual->SetRelativeLocation(HeadMeshOffset + FVector(0, 0, ArrayBox.Min.Z + .15 - Face));
	}
	// On fixed arrays an imported "body" can be a child of the hanging
	// bracket. Restore the missing translation from its own aperture plane,
	// keeping any attached trim registered to the same body.
	if (bFixed && ArrayBox.IsValid && BaseMesh && YokeMesh && !Stock(BaseMesh) &&
		BaseMesh->GetName().EndsWith(TEXT("Body"), ESearchCase::IgnoreCase))
	{
		const double Front = BaseMeshOffset.Z + BaseMesh->GetBoundingBox().Min.Z * BaseMeshScale.Z;
		const double Delta = HeadPivot.Z + ArrayBox.Min.Z + .1 - Front;
		if (Delta < -1)
		{
			const FVector Offset(0, 0, Delta);
			BaseVisual->SetRelativeLocation(BaseMeshOffset + Offset);
			if (HeadMesh && !Stock(HeadMesh)) HeadVisual->SetRelativeLocation(HeadMeshOffset + Offset);
		}
	}
	const auto FitArray = [&](const FVector& Size)
	{
		FVector Extent;
		if (ArrayBox.IsValid) Extent = ArrayBox.GetSize();
		else if (Stock(LensMesh) && FMath::Abs(BeamRotation.Vector().Z) > .95)
			Extent = LensMesh->GetBoundingBox().GetSize() * LensMeshScale;
		else return Size;
		return FVector(FMath::Max(Size.X, Extent.X + .5), FMath::Max(Size.Y, Extent.Y + .5), Size.Z);
	};
	double BaseDepth = 0;
	if (BaseMesh)
	{
		const FVector Raw = BaseMesh->GetBoundingBox().GetSize();
		if (Raw.GetMin() > UE_SMALL_NUMBER && Stock(BaseMesh))
		{
			const FVector Size = (bPanel || (bFixed && !HeadMesh)) ? FitArray(Raw * BaseMeshScale) : Raw * BaseMeshScale;
			FVector Center(0, 0, Sign * Size.Z * .5);
			// A solid substitute base must stop behind the pivot. Real
			// fixtures frequently use an open frame surrounding the head.
			if (Stock(HeadMesh) && (!HeadPivot.IsNearlyZero() || !ArrayBox.IsValid) && FMath::Abs(HeadPivot.Z) < Size.Z)
				Center.Z = HeadPivot.Z - Sign * Size.Z * .5;
			if (bPanel || (bFixed && !HeadMesh))
			{
				// The beam may lie on a side of a wall-washer or the top
				// of a floor unit. Preserve its lateral position on that face.
				const FVector Axis = LensRoot->GetRelativeRotation().Vector().GetAbs();
				Center = HeadPivot;
				const int32 Face = Axis.Z >= .9 ? 2 : Axis.Y >= .9 ? 1 : 0;
				const double Direction = Emitter[Face] > 0 ? 1.0 : -1.0;
				Center[Face] += Emitter[Face] - Direction * (Size[Face] * .5 + .25);
				if (ArrayBox.IsValid)
				{
					Center.X += ArrayBox.GetCenter().X;
					Center.Y += ArrayBox.GetCenter().Y;
				}
			}
			Align(BaseVisual, Center + BaseMeshOffset, Size / Raw, Mount);
		}
		BaseDepth = Raw.Z * BaseMeshScale.Z;
	}
	if (Stock(YokeMesh))
	{
		const FVector Raw = YokeMesh->GetBoundingBox().GetSize();
		FVector Size = Raw * YokeMeshScale;
		const double Clearance = FMath::Abs(HeadPivot.Z) - BaseDepth;
		if (Clearance > 0 && Raw.Z > UE_SMALL_NUMBER)
			Size.Z = FMath::Max(Size.Z, Clearance + 1);
		const double Z = Sign * (Clearance > 0 ? (FMath::Abs(HeadPivot.Z) + BaseDepth) * .5 :
			Stock(HeadMesh) && BaseMesh && !bPanel && (!HeadPivot.IsNearlyZero() || !ArrayBox.IsValid) ? FMath::Abs(HeadPivot.Z) - Size.Z * .35 : Size.Z * .5);
		if (Raw.GetMin() > UE_SMALL_NUMBER)
			Align(YokeVisual, PanRest.UnrotateVector(FVector(0, 0, Z) - PanPivotOffset) + YokeMeshOffset, Size / Raw, PanRest.Inverse() * Mount);
	}
	if (Stock(HeadMesh))
	{
		const FVector Raw = HeadMesh->GetBoundingBox().GetSize();
		if (Raw.GetMin() > UE_SMALL_NUMBER)
		{
			const FVector Size = FitArray(Raw * HeadMeshScale);
			const bool bPositive = Emitter.Z > 0;
			const double Center = FMath::Abs(Emitter.Z) > Size.Z * .25
				? Emitter.Z + (bPositive ? -1.0 : 1.0) * (Size.Z * .5 + (ArrayBox.IsValid ? .5 : .24)) : 0;
			Align(HeadVisual, FVector(0, 0, Center) + HeadMeshOffset, Size / Raw, bPositive ? FQuat::Identity : Down);
		}
	}
}

void ATSAVDMXFixture::UpdateLensColor()
{
	if (!DynamicLens) return;
	// Each prism facet or matrix cell carries a fraction of the output. Sum
	// them here so a split beam does not cause the physical lens to go dark.
	FLinearColor Radiance = BeamLight->GetLightColor() * BeamLight->Intensity;
	for (const auto& Light : PrismLights)
		if (Light && Light->IsVisible()) Radiance += Light->GetLightColor() * Light->Intensity;
	for (const auto& Light : MatrixLights)
		if (Light && Light->IsVisible()) Radiance += Light->GetLightColor() * Light->Intensity;
	Radiance *= 12.0f / FMath::Max(1.0f, MaximumIntensityLumens);
	Radiance.A = 1;
	DynamicLens->SetVectorParameterValue(TEXT("Color"), Radiance);
}

void ATSAVDMXFixture::ApplyMotionAndBeam(float DeltaSeconds, bool bSnap)
{
	// Apply motion only to the rendered sample. Restore targets before a cue,
	// snapshot or another DMX packet reads the underlying static look.
	const float PanBase = TargetPanDegrees, TiltBase = TargetTiltDegrees;
	const float ZoomBase = TargetZoom, DimmerBase = TargetDimmer;
	const FLinearColor ColorBase = TargetColor;
	if (!PreviewEffects.IsEmpty()) ModulatePreview(OpticsTime + DeltaSeconds);
	const bool bSnapPan = bSnap || PanSpeedDegreesPerSecond <= 0.0f;
	const bool bSnapTilt = bSnap || TiltSpeedDegreesPerSecond <= 0.0f;
	CurrentPanDegrees = bSnapPan
		? TargetPanDegrees
		: FMath::FInterpConstantTo(CurrentPanDegrees, TargetPanDegrees, DeltaSeconds, PanSpeedDegreesPerSecond);
	CurrentTiltDegrees = bSnapTilt
		? TargetTiltDegrees
		: FMath::FInterpConstantTo(CurrentTiltDegrees, TargetTiltDegrees, DeltaSeconds, TiltSpeedDegreesPerSecond);

	if (bPerimeterMount)
	{
		FQuat PanPose,TiltPose,Aim;
		PerimeterPose(CurrentPanDegrees,CurrentTiltDegrees,PanPose,TiltPose,Aim);
		PanPivot->SetRelativeRotation(PanPose);
		TiltPivot->SetRelativeRotation(TiltPose);
		// Also seat the disk on a restored vertical look, where its raw lens
		// rotation may already equal the requested beam direction.
		if (bFixedFloorAim && (bSnap || !LensRoot->GetRelativeRotation().Quaternion().Equals(Aim,1.e-8)))
			ApplyFloorOptics(Aim);
	}
	else
	{
		const FQuat PanMotion(FVector::UpVector, FMath::DegreesToRadians(CurrentPanDegrees));
		// Generic / manual profiles face +X, so a roll around X would leave the
		// beam stationary. GDTF heads normally face -Z and hinge around X.
		const FVector TiltAxis = FMath::Abs(BeamRotation.Vector().X) > 0.999
			? -FVector::RightVector : FVector::ForwardVector;
		const FQuat TiltMotion(TiltAxis, FMath::DegreesToRadians(CurrentTiltDegrees));
		PanPivot->SetRelativeRotation(PanPivotRotation.Quaternion() * PanMotion);
		TiltPivot->SetRelativeRotation(TiltPivotRotation.Quaternion() * TiltMotion);
	}

	const float NarrowAngle = FMath::Clamp(MinimumBeamAngleDegrees, 1.0f, 89.0f);
	const float WideAngle = FMath::Clamp(FMath::Max(MaximumBeamAngleDegrees, NarrowAngle), 1.0f, 89.0f);
	const float OuterAngle = FMath::Lerp(WideAngle, NarrowAngle, FMath::Clamp(TargetZoom, 0.0f, 1.0f));
	if (!Optics.bEnabled)
	{
		BeamLight->SetOuterConeAngle(OuterAngle);
		BeamLight->SetInnerConeAngle(OuterAngle * 0.72f);
		BeamLight->SetIntensity(FMath::Max(MaximumIntensityLumens, 0.0f) * TargetDimmer);
		BeamLight->SetLightColor(TargetColor.GetClamped());
	}
	LastDimmerValue = TargetDimmer;
	ApplyOptics(DeltaSeconds, OuterAngle);
	// Surface-only pixels retain emissive color. A bracket or media controller
	// must not turn into a spotlight when applied to a show.
	if(!ProjectsBeam())
	{
		BeamLight->SetVisibility(false);
		for(auto& Light:PrismLights)if(Light) Light->SetVisibility(false);
		for(auto& Light:MatrixLights)if(Light) Light->SetVisibility(false);
	}
	if(!bAccessory)UpdateLensColor();
	TargetPanDegrees = PanBase;
	TargetTiltDegrees = TiltBase;
	TargetZoom = ZoomBase;
	TargetDimmer = DimmerBase;
	TargetColor = ColorBase;
	PreviewGoboOverride = -1.f;
}

void ATSAVDMXFixture::SetTargetsFromNormalized(float Pan, float Tilt, float Dimmer, const FLinearColor& Color, float Zoom)
{
	TargetPanDegrees = AxisDegrees(Pan,false);
	TargetTiltDegrees = AxisDegrees(Tilt,true);
	TargetDimmer = FMath::Clamp(Dimmer, 0.0f, 1.0f);
	TargetColor = Color.GetClamped();
	TargetZoom = FMath::Clamp(Zoom, 0.0f, 1.0f);
}

bool ATSAVDMXFixture::FindAttributeValue(const FDMXNormalizedAttributeValueMap& Values, FName PreferredName, const TArray<FString>& Aliases, float& OutValue)
{
	if (!PreferredName.IsNone())
	{
		if (const float* ExactValue = Values.Map.Find(FDMXAttributeName(PreferredName)); ExactValue && FMath::IsFinite(*ExactValue))
		{
			OutValue = *ExactValue;
			return true;
		}
	}

	for (const TPair<FDMXAttributeName, float>& Pair : Values.Map)
	{
		if (!FMath::IsFinite(Pair.Value)) continue;
		const FString Candidate = CanonicalizeAttribute(Pair.Key.Name);
		for (const FString& Alias : Aliases)
		{
			// PanRotate, DimmerMode and ColorAdd_RY are independent attributes.
			if (Candidate == Alias)
			{
				OutValue = Pair.Value;
				return true;
			}
		}
	}

	return false;
}

FString ATSAVDMXFixture::CanonicalizeAttribute(FName AttributeName)
{
	FString Result = AttributeName.ToString().ToLower();
	Result.ReplaceInline(TEXT("_"), TEXT(""));
	Result.ReplaceInline(TEXT("-"), TEXT(""));
	Result.ReplaceInline(TEXT(" "), TEXT(""));
	const int32 CellSeparator=Result.Find(TEXT("]."));
	if (Result.StartsWith(TEXT("cell[")) && CellSeparator!=INDEX_NONE) return Result.Left(CellSeparator+2)+CanonicalizeAttribute(FName(*Result.Mid(CellSeparator+2)));
	if (Result==TEXT("intensity") || Result==TEXT("masterdimmer")) return TEXT("dimmer");
	if (Result==TEXT("coloraddr") || Result==TEXT("colorrgbred")) return TEXT("red");
	if (Result==TEXT("coloraddg") || Result==TEXT("colorrgbgreen")) return TEXT("green");
	if (Result==TEXT("coloraddb") || Result==TEXT("colorrgbblue")) return TEXT("blue");
	if (Result==TEXT("beamangle")) return TEXT("zoom");
	if (Result==TEXT("focus1")) return TEXT("focus");
	if (Result==TEXT("color1")) return TEXT("colorwheel");
	if (Result==TEXT("gobo1")) return TEXT("gobo");
	if (Result==TEXT("gobo1pos")) return TEXT("goborotation");
	if (Result==TEXT("gobo1posrotate")) return TEXT("gobospin");
	if (Result==TEXT("prism1")) return TEXT("prism");
	if (Result==TEXT("prism1pos")) return TEXT("prismrotation");
	if (Result==TEXT("blade1a")) return TEXT("bladetop");
	if (Result==TEXT("blade2a")) return TEXT("bladeright");
	if (Result==TEXT("blade3a")) return TEXT("bladebottom");
	if (Result==TEXT("blade4a")) return TEXT("bladeleft");
	if (Result==TEXT("shutter1")) return TEXT("shutter");
	if (Result==TEXT("shutter1strobe") || Result==TEXT("stroberate")) return TEXT("strobe");
	if (Result==TEXT("frost1")) return TEXT("frost");
	if (Result==TEXT("colorsubc") || Result==TEXT("coloursubc")) return TEXT("cyan");
	if (Result==TEXT("colorsubm")) return TEXT("magenta");
	if (Result==TEXT("colorsuby")) return TEXT("yellow");
	return Result;
}
