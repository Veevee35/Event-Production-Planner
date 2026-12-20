// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class AActor;
class UWorld;

namespace TSAVLightTools
{
	/** Include unpatched fixtures, muted objects and channel conflicts. */
	TSAVPREVISRUNTIME_API bool WritePatch(UWorld* World, FString& OutPath, FString& OutMessage);
	/** Aim moving heads with DMX, fixed uplights at the aperture, and other sources by the mount. */
	TSAVPREVISRUNTIME_API bool Aim(AActor* Actor, const FVector& Target, FString& Message, bool bRotateMount = false);
	/** Shared click target, individual travel solution per light and one undo entry. */
	TSAVPREVISRUNTIME_API int32 AimGroup(const TArray<AActor*>& Actors, const FVector& Target, FString& Message, bool bRotateMount=false);
	/** One world target per fixture, with one history entry for the entire line. */
	TSAVPREVISRUNTIME_API int32 AimEach(const TArray<AActor*>& Actors, TConstArrayView<FVector> Targets, FString& Message, bool bRotateMount=false);
	TSAVPREVISRUNTIME_API bool TraceTarget(UWorld* World, AActor* Light, const FVector& Eye, const FVector& Direction, FVector& Target, const TArray<AActor*>& Lights={});
}
