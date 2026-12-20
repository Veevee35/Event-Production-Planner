// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVAudio.generated.h"

class UProceduralMeshComponent;

enum class ETSAVAudioKind : uint8 { Array, Sub, Monitor, Fill, Amp, Processor };

/** Net cabinet dimensions and mass. Channels means amplifier output count only.
 * Built-in amplification / powered electronics do not imply a known mains load.
 * Remote DC boxes are powered by a separate supply. Do not count them twice. */
struct TSAVPREVISRUNTIME_API FTSAVAudioModel
{
	FString Id;
	FString Brand;
	FString Model;
	ETSAVAudioKind Kind = ETSAVAudioKind::Fill;
	float WidthCm = 0;
	float HeightCm = 0;
	float DepthCm = 0;
	float MassKg = 0;
	bool bPowered = false;
	bool bEstimated = false;
	int32 Channels = 0;
	FString Source;
	bool bRemoteDC = false;
	FString Label() const { return Brand + TEXT(" ") + Model; }
};

/** Nominal reference geometry only. No prediction of SPL, array compatibility,
 * safe hanging limits, motor loads, or amplifier capacity. */
struct TSAVPREVISRUNTIME_API FTSAVAudioCatalog
{
	static const TArray<FTSAVAudioModel>& All();
	static const FTSAVAudioModel* Find(const FString& Id);
	static FVector SizeCm(const FTSAVAudioModel& Model, int32 Count = 1, float SplayDeg = 0,
		bool bFlown = false, float TiltDeg = 0, const TArray<float>& JointAnglesDeg = {});
	// One relative angle per seam from the uppermost cabinet downwards.
	// An empty list requests a uniform layout using SplayDeg.
	static bool Valid(int32 Count, float SplayDeg, float TiltDeg, const TArray<float>& JointAnglesDeg = {});
};

USTRUCT()
struct FTSAVAudioState
{
	GENERATED_BODY()

	UPROPERTY() int32 Version = 2;
	UPROPERTY() FString ModelId;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() bool bFlown = false;
	UPROPERTY() float SplayDeg = 0;
	UPROPERTY() float TiltDeg = 0;
	UPROPERTY() TArray<float> JointAnglesDeg;
};

/** One independently selectable PA stack, hang, wedge or rack.
 * Faces -X, positive tilt aims down. Ground pivot is bottom center, flown is top center. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVAudioActor final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()

public:
	ATSAVAudioActor();
	bool Configure(const FString& Id, int32 Count = 1, float SplayDeg = 0,
		bool bFlown = false, float TiltDeg = 0, const TArray<float>& JointAnglesDeg = {});
	const FTSAVAudioModel* GetModel() const { return FTSAVAudioCatalog::Find(AudioState.ModelId); }
	int32 GetCount() const { return AudioState.Count; }
	float GetSplayDeg() const { return AudioState.SplayDeg; }
	const TArray<float>& GetJointAnglesDeg() const { return AudioState.JointAnglesDeg; }
	float GetTiltDeg() const { return AudioState.TiltDeg; }
	bool IsFlown() const { return AudioState.bFlown; }
	void AppendCeilingPicks(TArray<FVector>& Out) const;
	/** Front centers and rotations in world space, in the same order as the geometry. */
	FVector GetCabinetFaces(TArray<FTransform>& Out) const;
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;

private:
	UPROPERTY() FTSAVAudioState AudioState;
	UPROPERTY(Transient) double EyeSpacingCm=0.;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Geometry;
};
