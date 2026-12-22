// Copyright TSAV. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "Core/TSAVTypes.h"
#include "CoreMinimal.h"

#include "TSAVSceneObjectComponent.generated.h"

class AActor;

/** Persistent identity and common runtime-authoring state for a scene object. */
UCLASS(ClassGroup = "Event Production Planner", BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class TSAVPREVISRUNTIME_API UTSAVSceneObjectComponent final : public UActorComponent
{
	GENERATED_BODY()

public:
	UTSAVSceneObjectComponent();

	/** Return the actor's authoring metadata, creating a runtime instance when needed. */
	static UTSAVSceneObjectComponent* EnsureForActor(AActor* Actor);

	virtual void OnRegister() override;
	virtual void BeginPlay() override;

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Scene Object")
	void EnsureObjectId();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Scene Object")
	void SetSelected(bool bInSelected);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Scene Object")
	void SetObjectVisible(bool bInVisible);

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Scene Object")
	bool IsSelected() const { return bSelected; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, SaveGame, Category = "Event Production Planner|Scene Object")
	FGuid ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Event Production Planner|Scene Object")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Event Production Planner|Scene Object")
	ETSAVObjectType ObjectType = ETSAVObjectType::Unknown;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Event Production Planner|Scene Object")
	bool bLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Event Production Planner|Scene Object")
	bool bVisible = true;

private:
	void ApplyVisibility() const;

	UPROPERTY(Transient)
	bool bSelected = false;
};
