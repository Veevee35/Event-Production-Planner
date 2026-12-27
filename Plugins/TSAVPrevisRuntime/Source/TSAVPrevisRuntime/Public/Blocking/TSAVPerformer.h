// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVPerformer.generated.h"

class UProceduralMeshComponent;

/** A transient projection of a blocking row. The timeline owns the row and animation clock. */
UCLASS(Transient, NotPlaceable)
class TSAVPREVISRUNTIME_API ATSAVPerformer final : public AActor
{
	GENERATED_BODY()
public:
	ATSAVPerformer();
	/** Travel and stride are in world cm. The character faces local +X at zero yaw. */
	void Pose(const FVector& Feet,double Yaw,double StrideCm,double WalkWeight,int32 ColorIndex,
		const FVector& TravelDirection=FVector::ZeroVector);
	FVector RightHand() const;
	static FLinearColor TrackColor(int32 ColorIndex);
	static FVector StartingSpot(UWorld* World,int32 Index);
	static double StartingYaw(UWorld* World);
	static FVector MoveOnStage(UWorld* World,const FVector& Previous,const FVector& Desired);

private:
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Figure;
	TSharedPtr<struct FTSAVPerformerRig> Rig;
};
