// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

struct FTSAVBackdropSpec;

struct FTSAVPixelMap
{
	static void Open(UWorld* World, const FTSAVBackdropSpec& Initial, TFunction<void(const FTSAVBackdropSpec&)> OnApply, const FString& Screen=TEXT("LED wall"));
	static TSharedRef<class SWidget> Preview(const FTSAVBackdropSpec& Initial);
#if !UE_BUILD_SHIPPING
	static bool ReviewEditor(UWorld* World,const FTSAVBackdropSpec& Initial,bool Ports);
	static bool Review(class ATSAVLEDWall& Wall);
#endif
};
