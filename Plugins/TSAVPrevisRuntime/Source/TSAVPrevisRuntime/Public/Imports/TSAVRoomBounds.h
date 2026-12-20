// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class ATSAVModel;
struct FTSAVModelSpec;
class UWorld;

/** The finished interior of a room. The local origin is the center of its selected floor. */
namespace TSAVRoomBounds
{
	TSAVPREVISRUNTIME_API ATSAVModel* Find(const UWorld* World, bool bIncludeUncalibrated=false, const AActor* Ignore=nullptr);
	TSAVPREVISRUNTIME_API bool Get(const UWorld* World,FTransform& LocalToWorld,FBox& LocalBounds);
	TSAVPREVISRUNTIME_API bool CeilingAt(const UWorld* World,const FVector& WorldPoint,double& OutWorldZ);
	TSAVPREVISRUNTIME_API bool CeilingAt(const FTransform& Frame,const FBox& Bounds,const FVector& WorldPoint,double& OutWorldZ);
	TSAVPREVISRUNTIME_API bool Commit(ATSAVModel& Room,const FTSAVModelSpec& Model,bool bNew,FString& Message);

	/** Compute all corrections before moving anything. An oversized object fails the entire change. */
	TSAVPREVISRUNTIME_API bool FitContents(const ATSAVModel& Room,const TArray<AActor*>& Actors,
		TArray<AActor*>& Moved,TArray<FTransform>& Before,FString& Message);
}
