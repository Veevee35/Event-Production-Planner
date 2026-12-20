// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class AActor;
class UWorld;

/** Physical geometry in the interior frame of an imported venue. */
namespace TSAVPlacement
{
	TSAVPREVISRUNTIME_API FBox PhysicalBounds(const AActor* Actor,const FTransform& LocalToWorld);
	/** One correction for the entire set. False if it cannot fit without changing relative placement. */
	TSAVPREVISRUNTIME_API bool Fit(const TArray<AActor*>& Actors,const FTransform& LocalToWorld,
		const FBox& LocalBounds,FVector& WorldCorrection);
	TSAVPREVISRUNTIME_API bool Fit(const TArray<AActor*>& Actors,FVector& WorldCorrection);
#if !UE_BUILD_SHIPPING
	bool Review(UWorld* World,FString& Error);
#endif
}
