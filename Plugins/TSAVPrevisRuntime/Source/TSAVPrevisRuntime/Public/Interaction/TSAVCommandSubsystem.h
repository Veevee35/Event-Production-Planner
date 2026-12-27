// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/TSAVTypes.h"
#include "Stage/TSAVStageSupport.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "TSAVCommandSubsystem.generated.h"

class AActor;
class UWorld;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTSAVCommandHistoryChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTSAVCommandObjectChanged, AActor*, Actor);

/** Runtime command history used by every authoring operation in the packaged app. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVCommandSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	class ITSAVCommand;
    // The attached planning desk mirrors the booking's administrative lock.
    FString LockedBooking;
    bool ShowLocked() const { return !LockedBooking.IsEmpty(); }

	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	AActor* SpawnSceneObject(UWorld* World, const FTransform& Transform, const FText& DisplayName);

	/** Spawn any runtime actor as an editable scene object. */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	AActor* SpawnActorClass(
		UWorld* World,
		TSubclassOf<AActor> ActorClass,
		const FTransform& Transform,
		const FText& DisplayName,
		ETSAVObjectType ObjectType);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	AActor* DuplicateActor(AActor* SourceActor, const FVector& WorldOffset = FVector(50.0f, 50.0f, 0.0f));

	/** Each group operation corresponds to a single undo or redo step. */
	bool DuplicateActors(const TArray<AActor*>& Sources, TArray<AActor*>& OutCopies, const FVector& WorldOffset=FVector(50,50,0));
	bool DeleteActors(const TArray<AActor*>& Actors);
	bool SetSelectionTransform(AActor* Primary, const FTransform& NewTransform, const FText& Description);

	/** First uninterrupted DMX range at or after the requested start. Ignore the light being placed. */
	static bool FindFreePatch(UWorld* World, int32 Span, int32& Universe, int32& Address, const AActor* Ignore = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool DeleteActor(AActor* Actor);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool SetActorTransform(AActor* Actor, const FTransform& NewTransform, const FText& Description);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool SetDisplayName(AActor* Actor, const FText& NewDisplayName);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool SetLocked(AActor* Actor, bool bLocked);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool SetVisible(AActor* Actor, bool bVisible);

	/** Store an actor-specific state change that has already been applied by a tool. */
	bool CommitAppliedActorState(AActor* Actor, const FString& BeforeState, const FText& Description,FString* PlacementError=nullptr);
	/** Commit a multi-fixture edit as one runtime Undo/Redo operation. */
	bool CommitAppliedActorStates(const TArray<AActor*>& Actors, const TArray<FString>& BeforeStates, const FText& Description,
		const TArray<FTransform>& BeforeTransforms = {}, AActor* AddedPart = nullptr, AActor* RemovedPart = nullptr);
	bool CommitSpawnedActor(AActor* Actor, const FText& Description);
	/** Import one calibrated venue and reposition any existing equipment in the same undo step. */
	bool CommitRoomPlacement(AActor* Room,const TArray<AActor*>& Moved,const TArray<FTransform>& Before,const FText& Description);
	bool CommitSpawnedActors(const TArray<AActor*>& Actors, const FText& Description, TFunction<void(bool)> ToggleExtras = {});
	/** Exchange the generated part of a show in one edit. Staged replacements have already been validated. */
	void CommitEventEdit(const TArray<AActor*>& Old, const TArray<AActor*>& Staged, TFunction<void(bool)> Toggle);
	/** Store an already applied project-level edit with no scene actor. */
	void CommitSetting(const FText& Description,TFunction<void(bool)> Apply);

	/** Begin/end collapse a live gizmo drag into one transform command. */
	void BeginTransformTransaction(AActor* Actor);
	void UpdateTransformTransaction(AActor* Actor, const FTransform& NewTransform);
	void EndTransformTransaction(AActor* Actor, const FText& Description);
	void CancelTransformTransaction();
	bool EditingTransform() const { return bTransformTransactionActive; }

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool Undo();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	bool Redo();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Commands")
	void ClearHistory();

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Commands")
	bool CanUndo() const { return !UndoStack.IsEmpty(); }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Commands")
	bool CanRedo() const { return !RedoStack.IsEmpty(); }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Commands")
	FText GetUndoDescription() const;

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Commands")
	FText GetRedoDescription() const;

	UPROPERTY(BlueprintAssignable, Category = "Event Production Planner|Commands")
	FTSAVCommandHistoryChanged OnHistoryChanged;

	UPROPERTY(BlueprintAssignable, Category = "Event Production Planner|Commands")
	FTSAVCommandObjectChanged OnObjectChanged;

private:
	void ExecuteAndStore(const TSharedRef<ITSAVCommand>& Command);
	void BeginTransform(AActor* Actor,bool bIncludeSelection);
	void StoreApplied(const TSharedRef<ITSAVCommand>& Command);
	void NotifyMutation(AActor* Actor);

	TArray<TSharedPtr<ITSAVCommand>> UndoStack;
	TArray<TSharedPtr<ITSAVCommand>> RedoStack;
	TWeakObjectPtr<AActor> TransactionActor;
	FTransform TransactionStartTransform;
	struct FCompanion
	{
		TWeakObjectPtr<AActor> Actor;
		FTransform Before;
	};
	TArray<FCompanion> TransactionGroup;
	TArray<FTSAVStageSupport> TransactionLoads;
	bool bTransformTransactionActive = false;
};
