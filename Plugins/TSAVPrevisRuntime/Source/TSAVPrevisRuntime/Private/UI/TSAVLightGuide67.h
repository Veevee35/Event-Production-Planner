// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class ATSAVLightingShow;
class APlayerController;
class UWorld;

namespace TSAVLightGuide67
{
	// Attach the default entrance effect to a newly built second scene.
	bool Install(ATSAVLightingShow* Show);
	bool Open(APlayerController* PC, FSimpleDelegate OnBack, FSimpleDelegate OnNext);
	bool IsOpen(UWorld* World);
#if !UE_BUILD_SHIPPING
	bool Review(UWorld* World, int32 Step);
#endif
}
