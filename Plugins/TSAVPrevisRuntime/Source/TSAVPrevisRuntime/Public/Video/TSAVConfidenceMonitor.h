// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVConfidenceMonitor.generated.h"

class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;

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

protected:
    virtual FIntPoint GetNativePixelResolution() const override { return FIntPoint(1920, 1080); }
    virtual void OnDisplayMaterialUpdated(UMaterialInterface* Material) override;

private:
    UPROPERTY() float DiagonalInches = 55.f;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Glass;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Chassis;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Trim;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Stand;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Pivot;
};
