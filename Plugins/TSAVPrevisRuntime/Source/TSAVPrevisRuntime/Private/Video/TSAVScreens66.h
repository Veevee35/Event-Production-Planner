// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class ATSAVMediaSurfaceActor;
class ATSAVVideoSwitcher;
class SWidget;
class UWorld;

namespace TSAVScreens66
{
	TSharedRef<SWidget> Open(ATSAVVideoSwitcher* Router);
	int32 ShowAll(UWorld* World, bool bPortMap);
	void Restore(UWorld* World);
#if !UE_BUILD_SHIPPING
	bool Verify(ATSAVVideoSwitcher* Router, ATSAVMediaSurfaceActor* Monitor);
#endif
}
