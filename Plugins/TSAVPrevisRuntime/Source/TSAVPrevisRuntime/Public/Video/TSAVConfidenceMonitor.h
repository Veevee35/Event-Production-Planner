// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVConfidenceMonitor.generated.h"

class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;
class UWidgetComponent;

/** Floor-mounted 16:9 return display. The footprint centre is the origin, +X faces the presenter. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVConfidenceMonitor : public ATSAVMediaSurfaceActor
{
    GENERATED_BODY()
public:
    ATSAVConfidenceMonitor();
    virtual void OnConstruction(const FTransform& Transform) override;
    bool Configure(float InDiagonalInches);
    float GetDiagonalInches() const { return DiagonalInches; }
    static FVector SizeCm(float InDiagonalInches);
    FVector CableWorld() const;
    virtual FString CaptureTSAVState() const override;
    virtual bool RestoreTSAVState(const FString& State) override;

	// Session-only overlay. Never serialize a private message or route it to a video bus.
	void StartSpeaker(int32 Seconds);
	void PauseSpeaker();
	void ExtendSpeaker(int32 Seconds);
	void PromptSpeaker(const FString& Message);
	void ClearSpeaker();
	FString SpeakerClock() const;
	const FString& SpeakerPrompt() const { return Prompt; }
	bool SpeakerRunning() const { return bTiming; }
	bool IsOverrun() const { return RemainingSeconds()<0.; }
	bool SpeakerActive() const { return bHasTimer || !Prompt.IsEmpty(); }
#if !UE_BUILD_SHIPPING
	bool VerifySpeaker();
#endif

protected:
    virtual FIntPoint GetNativePixelResolution() const override { return FIntPoint(1920, 1080); }
    virtual void OnDisplayMaterialUpdated(UMaterialInterface* Material) override;

private:
	UPROPERTY(Transient) TObjectPtr<UWidgetComponent> SpeakerOverlay;
	FString Prompt;
	double Deadline=0., HeldSeconds=0.;
	bool bHasTimer=false, bTiming=false;
	double RemainingSeconds() const;
	void RefreshSpeaker();
    UPROPERTY() float DiagonalInches = 55.f;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Glass;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Chassis;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Trim;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Stand;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Pivot;
};
