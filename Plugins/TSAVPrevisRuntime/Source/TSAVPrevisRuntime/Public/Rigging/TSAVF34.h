// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVF34.generated.h"

class UInstancedStaticMeshComponent;
class FJsonValue;

/** Catalog counts and SI quantities persist with the assembly. Automation uses stage
 * width only at placement. Subsequent restores use the recorded TargetM. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVF34Settings
{
	GENERATED_BODY()

	// A 1,000 m auto-fit drape can require 83 motors at 40 ft spacing.
	static constexpr int32 MaxPicks = 128;
	UPROPERTY() int32 Version = 1;
	UPROPERTY() FString SKU = TEXT("AUTO");
	UPROPERTY() float TargetM = 10;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() bool bBlack = false;
	UPROPERTY() FString Motor = TEXT("None");
	UPROPERTY() int32 Picks = 2;
	UPROPERTY() float EndInsetPercent = 10;
	UPROPERTY() float BodyKg = 0;
	UPROPERTY() float WLLKg = 0;
	UPROPERTY() float ChainKgPerM = 0;
	UPROPERTY() float ChainM = 12;
	UPROPERTY() float ExtraKg = 0;
};

struct FTSAVF34Part
{
	const TCHAR* SKU;
	float LengthCm; // straight length, or outside diameter for curved sections
	float MassKg;
	int32 ArcDeg = 0;
	bool bCorner = false;
	bool bThreeWay = false;
	int32 MaxCount() const { return bCorner ? 1 : ArcDeg ? 360 / ArcDeg : 128; }
	FString Label() const;
};

struct FTSAVF34Motor
{
	const TCHAR* Model;
	float BodyKg;
	float ChainKgPerM;
	float WLLKg;
};

struct TSAVPREVISRUNTIME_API FTSAVF34Catalog
{
	static TConstArrayView<FTSAVF34Part> Parts();
	static TConstArrayView<FTSAVF34Motor> Motors();
	static const FTSAVF34Part* Find(const FString& SKU);
	static FString Summary(const FTSAVF34Settings& Settings, float AutoWidthCm);
	/** Top view in assembly coordinates, +Y right, +X up. */
	static void Diagram(const FTSAVF34Settings& Settings, float AutoWidthCm,
		TArray<FVector2f>& Line, TArray<FVector2f>& Picks);
};

/** Shared by stand-alone runs and integrated headers. The actor owning the
 * assembly owns every mesh and remains the single selection and undo target. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVF34Assembly
{
	GENERATED_BODY()
	void Create(AActor& Owner, USceneComponent* Parent = nullptr);
	void Clear();
	/** World positions on the upper eyes. Computed from the same geometry as the displayed motors. */
	void AppendCeilingPicks(const FTransform& World,TArray<FVector>& Out) const;
	bool Configure(const FTSAVF34Settings& S, float AutoWidthCm, FVector Offset=FVector::ZeroVector);
	static void MotorPositions(const FTSAVF34Settings& S, const FTransform& World, TArray<FVector>& OutWorldCm);
	static void AppendPlannerDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const FString& Id, const FString& Title,
		const FTSAVF34Settings& Settings, const FTransform& World, TSharedPtr<class FJsonObject> ExistingParent=nullptr);
private:
	UPROPERTY(Transient) TArray<FVector> UpperEyes;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Tubes;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Connectors;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cases;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Stripes;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drives;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Hooks;
};

/** Local +Y runs along straight sections. Circular paths start at the negative
 * angle and sweep around +Z. All stations use physical centerline length. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVF34Rig final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()
public:
	ATSAVF34Rig();
	static bool Validate(const FTSAVF34Settings& S, float AutoWidthCm, FString& Error);
	static FVector SizeCm(const FTSAVF34Settings& S, float AutoWidthCm);
	bool Configure(const FTSAVF34Settings& S, float AutoWidthCm = 0);
	const FTSAVF34Settings& GetSettings() const { return Settings; }
	void AppendCeilingPicks(TArray<FVector>& Out) const { Assembly.AppendCeilingPicks(GetActorTransform(),Out); }
	FVector Point(float Fraction01) const;
	void AppendPlannerDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const FString& Id, const FString& Title) const;
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;
private:
	UPROPERTY() FTSAVF34Settings Settings;
	UPROPERTY() FTSAVF34Assembly Assembly;
};
