// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"

#include "TSAVSelectionSubsystem.generated.h"

class AActor;
class APlayerController;

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVSelectionSet
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Event Production Planner|Selection")
	TArray<TObjectPtr<AActor>> Actors;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTSAVSelectionChanged, AActor*, PrimarySelection);

/** Local-player-owned selection service independent of Unreal Editor selection. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVSelectionSubsystem final : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Selection")
	bool SelectFromScreenPosition(APlayerController* PlayerController, FVector2D ScreenPosition, float TraceDistance = 1000000.0f, bool bAddToSelection = false);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Selection")
	bool SelectActor(AActor* Actor, bool bAddToSelection = false);

	/** Pick without mutating the user's selection, also used by live cable routing. */
	static bool Pick(APlayerController* Controller, FVector2D ScreenPosition, AActor*& OutActor,
		FVector& OutPoint, float Distance = 1000000.f, bool bAllowLocked = false);
	/** Box uses fixture housings, never light beams or attenuation ranges. */
	static TArray<AActor*> LightsInBox(APlayerController* Player, FVector2D A, FVector2D B);
	void SelectLights(const TArray<AActor*>& Hits, bool bAdd, bool bToggle);
	bool ActivateTab(AActor* Actor);
	bool IsSelected(AActor* Actor) const { return IsValid(Actor) && Selection.Actors.Contains(Actor); }
	int32 NumSelected() const;
	TArray<AActor*> GetSelectedActors() const;
	void ReplaceSelection(const TArray<AActor*>& Actors);
	void PruneInvalid();

	/** Outliner selection may inspect locked/hidden objects so users can unlock or reveal them. */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Selection")
	bool SelectActorFromOutliner(AActor* Actor);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Selection")
	void ClearSelection();

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Selection")
	AActor* GetPrimarySelection() const;

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Selection")
	FTSAVSelectionSet GetSelectionSet() const { return Selection; }

	UPROPERTY(BlueprintAssignable, Category = "Event Production Planner|Selection")
	FTSAVSelectionChanged OnSelectionChanged;

private:
	bool Inspect(AActor* Actor, bool bKeepGroup);
	static bool IsActorSelectable(const AActor* Actor);
	static void NotifySelectionState(AActor* Actor, bool bSelected);

	UPROPERTY(Transient)
	FTSAVSelectionSet Selection;
};
