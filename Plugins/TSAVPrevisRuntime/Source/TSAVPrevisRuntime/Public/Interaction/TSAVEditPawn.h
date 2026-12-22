// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"

#include "TSAVEditPawn.generated.h"

class UCameraComponent;
class UFloatingPawnMovement;
class USceneComponent;

/** Free-flying design viewport pawn for the standalone authoring shell. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVEditPawn final : public APawn
{
	GENERATED_BODY()

public:
	ATSAVEditPawn();

	void AddFlyMovement(const FVector& WorldDirection, float ScaleValue);
	void StopFlying();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Navigation")
	void SetMoveSpeed(float NewMoveSpeed);

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Navigation")
	float GetMoveSpeed() const;

	UCameraComponent* GetCameraComponent() const { return CameraComponent; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Components")
	TObjectPtr<UCameraComponent> CameraComponent;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Components")
	TObjectPtr<UFloatingPawnMovement> MovementComponent;
};
