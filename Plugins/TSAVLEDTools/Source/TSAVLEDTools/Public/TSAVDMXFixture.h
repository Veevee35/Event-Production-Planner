// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DMXTypes.h"
#include "GameFramework/Actor.h"
#include "TSAVDMXFixtureCatalog.h"
#include "TSAVStateSerializable.h"
#include "TSAVFixtureOptics.h"

#include "TSAVDMXFixture.generated.h"

class UDMXComponent;
class UDMXEntityFixturePatch;
class UDMXImportGDTF;
class USceneComponent;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class FJsonObject;
struct FDMXFixtureMode;

/** An inclusive byte interval on the fixture's primary gobo wheel. Artwork travels with the show. */
struct TSAVLEDTOOLS_API FTSAVCustomGobo
{
	int32 First = 0, Last = 0;
	FString Name, SVG;
	FGuid ArtworkId=FGuid::NewGuid();
	static bool Decode(const FJsonObject& Object, TArray<FTSAVCustomGobo>& Out, FString& Error);
	static void Encode(FJsonObject& Object, const TArray<FTSAVCustomGobo>& Slots);
	static bool Replace(TArray<FTSAVCustomGobo>& Slots, const FTSAVCustomGobo& Entry, FString& Error);
};

enum class ETSAVLightLane : uint8 { Pan, Tilt, Zoom, Intensity, Color, Gobo, Count };

// Values 0 through 5 are shared by all lanes and are already in saved shows.
namespace TSAVColorWave
{
	enum : int32 { Flick = 6, DoubleFlick, Decay, Crossfade, Steps, Shuffle, Count };
	constexpr bool UsesAccent(int32 Wave) { return Wave >= Flick && Wave <= Crossfade; }
	constexpr bool UsesWidth(int32 Wave) { return Wave >= Flick && Wave <= Decay; }
}

/** A local preview layer. Stored separately from the cue/programmer values. */
USTRUCT()
struct TSAVLEDTOOLS_API FTSAVLightMotion
{
	GENERATED_BODY()
	UPROPERTY() int32 Wave = 0; // Off, sine, triangle, pulse, up, down, then TSAVColorWave
	UPROPERTY() float Seconds = 4.f;
	UPROPERTY() float Depth = .4f;
	UPROPERTY() float Phase = 0.f;
	// Each chased member plays one cycle on its beat. Older shows default to simultaneous playback.
	UPROPERTY() int32 ChaseCount = 1;
	UPROPERTY() int32 ChaseIndex = 0;
	// Timed accent against each light's own base color. Width is a fraction of one beat.
	UPROPERTY() FLinearColor Accent = FLinearColor(.015f,.82f,1.f);
	UPROPERTY() float Width = .2f;

	bool IsValidWave(int32 Lane) const
	{
		if (Wave < 0 || Wave >= TSAVColorWave::Count) return false;
		if (Wave < TSAVColorWave::Flick) return true;
		return Lane == static_cast<int32>(ETSAVLightLane::Color) &&
			Width >= 0.f && Width <= 1.f && Accent == Accent.GetClamped();
	}
};

/** Transient targets and local wave phases, independent of the editable fixture definition. */
struct FTSAVFixturePlayback
{
	FDMXNormalizedAttributeValueMap Attributes;
	TArray<FTSAVLightMotion> Effects;
	double Time=0;
	double Starts[static_cast<int32>(ETSAVLightLane::Count)]{};
	float Pan=0, Tilt=0, Dimmer=0, Zoom=0;
	FLinearColor Color=FLinearColor::White;
};

/**
 * Reusable, articulated DMX fixture assembled by the GDTF DMX Fixture Builder.
 *
 * The component hierarchy is Base -> Pan/Yoke -> Tilt/Head -> Lens/Beam. A
 * generated DMX fixture patch supplies normalized GDTF attributes to the actor.
 */
UCLASS(Blueprintable, meta = (DisplayName = "GDTF DMX Fixture"))
class TSAVLEDTOOLS_API ATSAVDMXFixture final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()

public:
	ATSAVDMXFixture();

	TArray<FTSAVCustomGobo> CustomGobos;
	const FTSAVCustomGobo* FindCustomGobo(float Normalized) const;
	UPROPERTY(SaveGame) FLinearColor CalibrationGain = FLinearColor::White;

	/** Stable generated-catalog identifier for this fixture option. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Fixture|Definition")
	FName FixtureDefinitionId;

	/** Original GDTF used to create the DMX fixture type and patch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Definition")
	TObjectPtr<UDMXImportGDTF> GDTFSource;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Definition")
	FString GDTFModeName;

	/** Original standard profile bytes retained for MVR round trips. */
	UPROPERTY(SaveGame) FString ExchangeGDTFBase64;
	UPROPERTY(SaveGame) FString ExchangeGDTFName;
	UPROPERTY(SaveGame) FGuid ExchangeProfileId;
	bool SetStandaloneMode(const FDMXFixtureMode& Mode, int32 Universe, int32 Address);

	/** Optional separate meshes. A single full-fixture model can be assigned as Head Mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	TObjectPtr<UStaticMesh> BaseMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	TObjectPtr<UStaticMesh> YokeMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	TObjectPtr<UStaticMesh> HeadMesh;

	/** Optional lens/beam geometry from the GDTF model. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	TObjectPtr<UStaticMesh> LensMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model", meta = (ClampMin = "0.001", UIMin = "0.01", UIMax = "10.0"))
	float FixtureScale = 1.0f;

	/** Corrects the imported model's forward/up axes before pan and tilt are applied. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FRotator ModelRotation = FRotator::ZeroRotator;

	/** Per-part scales derived from the authoritative dimensions in the GDTF model table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector BaseMeshScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector YokeMeshScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector HeadMeshScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector LensMeshScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector BaseMeshOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector YokeMeshOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Model")
	FVector HeadMeshOffset = FVector::ZeroVector;

	/** Position of the pan/yoke pivot relative to the fixture base, in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	FVector PanPivotOffset = FVector::ZeroVector;

	/** Position of the tilt/head pivot relative to the pan pivot, in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	FVector TiltPivotOffset = FVector::ZeroVector;

	/** Rest orientation of the GDTF pan geometry before DMX motion is applied. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	FRotator PanPivotRotation = FRotator::ZeroRotator;

	/** Rest orientation of the GDTF tilt geometry before DMX motion is applied. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	FRotator TiltPivotRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	float PanMinDegrees = -270.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	float PanMaxDegrees = 270.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	float TiltMinDegrees = -135.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	float TiltMaxDegrees = 135.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	float PanOffsetDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	float TiltOffsetDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	bool bInvertPan = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion")
	bool bInvertTilt = false;

	/** Maximum pan travel per second. Set to zero to snap directly to the DMX value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion", meta = (ClampMin = "0.0"))
	float PanSpeedDegreesPerSecond = 360.0f;

	/** Maximum tilt travel per second. Set to zero to snap directly to the DMX value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Motion", meta = (ClampMin = "0.0"))
	float TiltSpeedDegreesPerSecond = 360.0f;

	/** Lens/beam origin relative to the head pivot, in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam")
	FVector LensOffset = FVector(20.0f, 0.0f, 0.0f);

	/** Orientation of the physical lens model from the GDTF beam geometry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam")
	FRotator LensMeshRotation = FRotator::ZeroRotator;

	/** Corrects beam direction. Unreal spot lights point along local +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam")
	FRotator BeamRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam", meta = (ClampMin = "0.0"))
	float MaximumIntensityLumens = 50000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam", meta = (ClampMin = "1.0", ClampMax = "89.0"))
	float MinimumBeamAngleDegrees = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam", meta = (ClampMin = "1.0", ClampMax = "89.0"))
	float MaximumBeamAngleDegrees = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam", meta = (ClampMin = "1.0"))
	float AttenuationRadiusCm = 3000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Optics")
	FTSAVFixtureOptics Optics;

	/** Set optical animation time for deterministic show previews. */
	void SetOpticsTime(float Seconds);
	FTSAVFixturePlayback CapturePlayback() const;
	void RestorePlayback(FTSAVFixturePlayback&& Snapshot);
	/** The stored look never includes an incidental sample of the running effect. */
	UPROPERTY(SaveGame) TArray<FTSAVLightMotion> PreviewEffects;
	float GetPreviewChannel(FName Attribute) const;
	bool SolvePreviewAim(const FVector& WorldTarget, float& OutPan, float& OutTilt, double& OutError, bool bDirectionOnly=false) const;
	/** Mount facing the assigned wall. Every perimeter fixture shares the same local controls. */
	bool MountUplight(const FVector& FloorCenter);
	bool IsPerimeterMount() const { return bPerimeterMount; }
	bool HasFixedFloorAim() const { return bFixedFloorAim || !FloorBeamOffset.IsNearlyZero(); }
	bool AimFloorBeam(const FVector& WorldTarget);
	void RefreshPreview() { ApplyMotionAndBeam(0.f, true); }
	int32 GetActivePrismBeamCount() const;
	int32 GetRepeatedLensCount() const { return RepeatedLensCount; }
	bool IsShowAccessory() const {return bAccessory;}
	bool ProjectsBeam() const {return !bAccessory && !bPixelsOnly;}
	FIntPoint GetMatrixDimensions() const;
	static FName MatrixAttributeKey(FIntPoint Cell, FName Attribute);
	static bool ParseMatrixAttributeKey(FName Key, FIntPoint& Cell, FName& Attribute);
	bool SetMatrixCellAttributes(FIntPoint Cell, const TMap<FName,float>& Attributes);
	USpotLightComponent* GetMatrixCellLight(FIntPoint Cell) const;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event Production Planner|Fixture|Matrix") FVector2D CellSpacingCm = FVector2D(10,10);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Beam")
	FLinearColor DefaultLightColor = FLinearColor::White;

	/** Attribute overrides. Common GDTF aliases are detected automatically. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName PanAttribute = TEXT("Pan");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName TiltAttribute = TEXT("Tilt");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName DimmerAttribute = TEXT("Dimmer");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName RedAttribute = TEXT("ColorAdd_R");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName GreenAttribute = TEXT("ColorAdd_G");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName BlueAttribute = TEXT("ColorAdd_B");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|DMX Attributes")
	FName ZoomAttribute = TEXT("Zoom");

	/** Convenient editor test values. Incoming DMX takes control as soon as it arrives. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Preview", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PreviewPan = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Preview", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PreviewTilt = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Preview", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PreviewDimmer = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Fixture|Preview")
	FLinearColor PreviewColor = FLinearColor::White;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Event Production Planner|Fixture|Preview")
	void ApplyPreviewValues();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Fixture|DMX")
	void SetFixturePatch(UDMXEntityFixturePatch* FixturePatch);

	/** Creates a separate patch for this placed fixture before changing its address. */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Fixture|DMX")
	bool SetIndividualPatchAddress(int32 Universe, int32 Address);

	/** Apply partial programmer input without resetting attributes absent from the update. */
	void ApplyAttributeValues(const FDMXNormalizedAttributeValueMap& Values, bool bSnap = false);
	/** Shared by the programmer, network input, matrix cells and project snapshots. */
	static FString CanonicalizeAttribute(FName AttributeName);
	FDMXNormalizedAttributeValueMap GetAttributeValues() const;
	/** Current frame, including local waves. Snapshots always use the unmodulated GetAttributeValues(). */
	FDMXNormalizedAttributeValueMap GetLiveDMXValues() const;
	/** Start a single lane on the beat without restarting unrelated lamps or effects. */
	void RestartMotion(int32 Lane, int32 Beat=0);
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;

	/** Applies a generated catalog option, including model, articulation, beam, and default DMX patch. */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Fixture|Definition")
	bool ApplyFixtureDefinition(const FTSAVDMXFixtureDefinition& Definition, bool bApplyDefaultPatch = true);

	/** Direct normalized input used by runtime tools and deterministic fixture validation. */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Fixture|DMX")
	void ApplyNormalizedDMX(float Pan, float Tilt, float Dimmer, FLinearColor Color, float Zoom, bool bSnap = true);

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Fixture|DMX")
	UDMXEntityFixturePatch* GetFixturePatch() const;

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Fixture|Components")
	USpotLightComponent* GetBeamLightComponent() const { return BeamLight; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Fixture|Status")
	float CurrentPanDegrees = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Fixture|Status")
	float CurrentTiltDegrees = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Fixture|Status")
	float LastDimmerValue = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<UDMXComponent> DMXComponent;

protected:
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UPROPERTY(Instanced)
	TObjectPtr<UDMXLibrary> RestoredPatchLibrary;
	FDMXNormalizedAttributeValueMap LastAttributeValues;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> OpticalMaterial;
	FGuid ActiveArtworkId;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> ActiveGoboMask;
	UPROPERTY() TObjectPtr<UMaterialInterface> HousingMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> LensMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DynamicLens;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> EmitterFaces;
	int32 RepeatedLensCount = 0;
	void BuildEmitterFaces();
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> ShowParts;
	FName LoadedShowId;
	bool LoadShowParts();
	bool bShowReady = false;
	bool bAccessory = false;
	bool bPixelsOnly = false;
	const FJsonObject* FindCatalogLayout() const;
	void AlignFallbackParts();
	UPROPERTY(Transient) TArray<TObjectPtr<USpotLightComponent>> PrismLights;
	UPROPERTY(Transient) TArray<TObjectPtr<USpotLightComponent>> MatrixLights;
	double OpticsTime = 0;
	double MotionStart[static_cast<int32>(ETSAVLightLane::Count)]{};
	float PreviewGoboOverride = -1.f;
	void ModulatePreview(double Time);
	void SampleMotion(double Time, float& Pan, float& Tilt, float& Zoom, float& Dimmer, FLinearColor& Color, float& Gobo) const;
	/** Library-owned patch reference, serialized with the actor and tracked by Undo. */
	UPROPERTY()
	TObjectPtr<UDMXEntityFixturePatch> IndividualPatch;

	UFUNCTION()
	void OnFixturePatchReceived(UDMXEntityFixturePatch* FixturePatch, const FDMXNormalizedAttributeValueMap& ValuePerAttribute);

	void ApplyModelSetup();
	/** Perimeter controls are in the mount's frame, independent of the physical DMX profile. */
	UPROPERTY(SaveGame) bool bPerimeterMount = false;
	FQuat FloorLensRest = FQuat::Identity;
	void PerimeterPose(float Pan, float Tilt, FQuat& PanPose, FQuat& TiltPose, FQuat& LensPose) const;
	float AxisDegrees(float Value, bool bTilt) const;
	float AxisValue(float Degrees, bool bTilt) const;
	/** Legacy optical offsets remain readable for previously aimed fixed fixtures. */
	UPROPERTY(SaveGame) FRotator FloorBeamOffset = FRotator::ZeroRotator;
	UPROPERTY(SaveGame) bool bFixedFloorAim = false;
	FVector FloorLensCenter(const FQuat& Aim, double* OutFace=nullptr) const;
	void ApplyFloorOptics(const FQuat& Aim, bool bBuildRim=true);
	void ResolveCatalogGeometry(const FDMXFixtureMode* Mode);
	void UpdateLensColor();
	void ApplyMotionAndBeam(float DeltaSeconds, bool bSnap);
	void ApplyOptics(float DeltaSeconds, float OuterAngle);
	bool ApplyMatrixOptics();
	float OpticsAttribute(FName Attribute, float Default) const;
	void SetTargetsFromNormalized(float Pan, float Tilt, float Dimmer, const FLinearColor& Color, float Zoom);
	static bool FindAttributeValue(const FDMXNormalizedAttributeValueMap& Values, FName PreferredName, const TArray<FString>& Aliases, float& OutValue);

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<USceneComponent> ModelRoot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<UStaticMeshComponent> BaseVisual;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<USceneComponent> PanPivot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<UStaticMeshComponent> YokeVisual;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<USceneComponent> TiltPivot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<UStaticMeshComponent> HeadVisual;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<USceneComponent> LensRoot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<UStaticMeshComponent> LensVisual;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Fixture|Components")
	TObjectPtr<USpotLightComponent> BeamLight;

	float TargetPanDegrees = 0.0f;
	float TargetTiltDegrees = 0.0f;
	float TargetDimmer = 0.0f;
	float TargetZoom = 0.0f;
	FLinearColor TargetColor = FLinearColor::White;
};
