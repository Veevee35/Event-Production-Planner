// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Rigging/TSAVF34.h"
#include "TSAVStateSerializable.h"
#include "TSAVDrape.generated.h"

class FJsonValue;
class UBoxComponent;
class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;

/** Dimensions in centimeters. Height is the cloth drop. A positive floor gap only applies to flown cloth. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVDrapeSpec
{
    GENERATED_BODY()

    FTSAVDrapeSpec();
    UPROPERTY() int32 Version=3;
    UPROPERTY() float Width=609.6f;
    UPROPERTY() float Height=365.76f;
    UPROPERTY() float Clearance=0;
    UPROPERTY() bool bFlown=false;
    UPROPERTY() FColor Color=FColor(22,23,29);
    UPROPERTY() float MaxSpan=304.8f;
    UPROPERTY() FTSAVF34Settings HeaderRig;
    UPROPERTY() bool bAutoMotorSpacing=true;

    /** Fit to the assembled F34 span, including its rounded-up end sections. */
    void FitHeaderMotors(float StageWidthCm=0.f);

    float Bottom() const {return bFlown?Clearance:0.f;}
    float Top() const {return Bottom()+Height;}
    // The front lower chord passes through the suspension loops at Top() - 3 cm.
    FVector HeaderCenter() const {return FVector(12,0,Top()+9.f);}
    float HeaderWidthCm() const {return FMath::Max(75.f,Width);}
    float OverallTop() const {return Top()+(bFlown?95.f:0.f);}
    bool Validate(FString& Error) const;
    int32 Bays() const;
    FString ColorName() const;
};

/** Local origin at the center of the floor footprint. +X upstage and +Y audience right. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVDrape final : public AActor, public ITSAVStateSerializable
{
    GENERATED_BODY()

public:
    ATSAVDrape();
    const FTSAVDrapeSpec& GetSpec() const {return Spec;}
    bool Configure(const FTSAVDrapeSpec& Value);
    void GetMotorPositions(TArray<FVector>& OutWorldCm) const;
    void AppendCeilingPicks(TArray<FVector>& Out) const { HeaderAssembly.AppendCeilingPicks(GetActorTransform(),Out); }
    void AppendPlannerDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const FString& Id, const FString& Title) const;
    virtual FString CaptureTSAVState() const override;
    virtual bool RestoreTSAVState(const FString& State) override;
#if WITH_EDITOR
    virtual void PostEditUndo() override;
#endif
private:
    UPROPERTY() FTSAVDrapeSpec Spec;
    UPROPERTY() FTSAVF34Assembly HeaderAssembly;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Fabric;
    UPROPERTY() TObjectPtr<UBoxComponent> SelectionBounds;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rails;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Posts;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Bases;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fittings;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> HangingLoops;
};
