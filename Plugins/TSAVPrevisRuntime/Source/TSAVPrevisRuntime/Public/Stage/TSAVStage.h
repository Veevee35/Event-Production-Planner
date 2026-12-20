// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVStage.generated.h"

class UInstancedStaticMeshComponent;

/** Independent of the new-event form. Measurements in cm. Edges are front, house left, house right, rear.
 *  Positions are percentages of the usable travel of the flight along that edge. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVStageSpec
{
	GENERATED_BODY()
	UPROPERTY() int32 Version = 1;
	UPROPERTY() float Width = 975.36f;
	UPROPERTY() float Depth = 487.68f;
	UPROPERTY() float Height = 80;
	UPROPERTY() int32 Deck = 0;
	UPROPERTY() bool bRotate = false;
	UPROPERTY() bool bFront = true;
	UPROPERTY() bool bLeft = true;
	UPROPERTY() bool bRight = true;
	UPROPERTY() bool bBack = false;
	UPROPERTY() int32 StairCount = 2;
	UPROPERTY() int32 Steps = 4;
	UPROPERTY() float StairWidth = 121.92f;
	UPROPERTY() bool bRails = true;
	UPROPERTY() int32 EdgeA = 0;
	UPROPERTY() int32 EdgeB = 0;
	UPROPERTY() int32 EdgeC = 1;
	UPROPERTY() int32 EdgeD = 2;
	UPROPERTY() float PercentA = 0;
	UPROPERTY() float PercentB = 100;
	UPROPERTY() float PercentC = 50;
	UPROPERTY() float PercentD = 50;
	int32 Edge(int32 Index) const { return Index==0 ? EdgeA : Index==1 ? EdgeB : Index==2 ? EdgeC : EdgeD; }
	float Percent(int32 Index) const { return Index==0 ? PercentA : Index==1 ? PercentB : Index==2 ? PercentC : PercentD; }
	bool HasSkirt(int32 EdgeIndex) const { return EdgeIndex==0 ? bFront : EdgeIndex==1 ? bLeft : EdgeIndex==2 ? bRight : bBack; }
};

struct FTSAVStageItem
{
	FString Key;
	FString Label;
	int32 Qty = 0;
};

struct TSAVPREVISRUNTIME_API FTSAVStagePlan
{
	struct FDeck
	{
		float X, Y, Width, Depth;
		int32 Legs;
	};
	struct FRun
	{
		int32 Edge;
		float Offset, Length;
	};
	TArray<FDeck> Decks;
	TArray<FRun> Skirts;
	TArray<FRun> Stairs;
	/** The FOH platform uses the same step, support and rail geometry as the main stage. */
	struct FStairMeshes
	{
		TArray<FTransform> Treads, Supports, Nosing, Rails;
	};
	FStairMeshes StairMeshes(const FTSAVStageSpec& Spec, const FVector& Offset) const;
	TArray<FTSAVStageItem> Items;
	int32 Legs = 0;
	int32 CustomDecks = 0;
	float SkirtCm = 0;
	static constexpr float TreadCm = 32;
	static constexpr float Foot = 30.48f;
	static constexpr int32 DeckTypes = 6;
	static FVector2D DeckSize(int32 Index);
	static float FrontReach(const FTSAVStageSpec& Spec);
	static float SideReach(const FTSAVStageSpec& Spec);
	static float RearReach(const FTSAVStageSpec& Spec);
	static bool Validate(const FTSAVStageSpec& Spec, FString& Error);
	bool Build(const FTSAVStageSpec& Spec, FString& Error, bool bDisplayFeet=false);
	/** Includes legacy generator stages. Returned transform uses the legacy axes (local +Y upstage). */
	static bool FindLargest(UWorld* World, FTransform& OutOrigin, FVector& OutDimensions);
};

/** A single selectable, serializable assembly. Origin at floor center, +X upstage, +Y house right. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVStage final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()
public:
	ATSAVStage();
	const FTSAVStageSpec& GetSpec() const { return Spec; }
	TArray<FTSAVStageItem> GetItems() const;
	bool Configure(const FTSAVStageSpec& NewSpec);
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;
#if WITH_EDITOR
	virtual void PostEditUndo() override;
#endif
private:
	UPROPERTY() FTSAVStageSpec Spec;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> StageMeshes;
};
