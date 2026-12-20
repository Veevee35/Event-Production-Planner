// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVProjection.generated.h"

USTRUCT()
struct FTSAVProjectionSpec
{
    GENERATED_BODY()
    UPROPERTY() float Width = 365.76f;
    UPROPERTY() float Height = 213.36f;
    UPROPERTY() float Distance = 548.64f;
    UPROPERTY() float Side = 0;
    UPROPERTY() float Rise = 0;
    UPROPERTY() bool bRear = false;
    UPROPERTY() bool bGuide = true;
    UPROPERTY() bool bLegs = true;
    UPROPERTY() FString Projector = TEXT("Projector");
    UPROPERTY() FString Media;

    bool Valid() const;
    FIntPoint Resolution() const {return FIntPoint(1920,FMath::Clamp(FMath::RoundToInt(1920.f*Height/FMath::Max(1.f,Width)),1,16384));}
    FVector Lens() const {return FVector(bRear ? Distance : -Distance, Side, Rise);}
};

/** Screen centre is the datum. Distances refer to the lens, never the chassis. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVProjection : public ATSAVMediaSurfaceActor
{
    GENERATED_BODY()
public:
    ATSAVProjection();
    virtual void OnConstruction(const FTransform& Transform) override;
    bool Configure(const FTSAVProjectionSpec& Value);
    virtual FString CaptureTSAVState() const override;
    virtual bool RestoreTSAVState(const FString& State) override;
    FVector LensWorld() const {return GetActorTransform().TransformPosition(Spec.Lens());}
    const FTSAVProjectionSpec& GetSpec() const {return Spec;}
protected:
    virtual FIntPoint GetNativePixelResolution() const override;
    virtual void OnDisplayMaterialUpdated(UMaterialInterface* Material) override;
private:
    UPROPERTY() FTSAVProjectionSpec Spec;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
};
