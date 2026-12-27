// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class APlayerController;

/** A non-modal side panel. Only consumes clicks while a placement tool is armed. */
struct FTSAVSeatingTool
{
	static void Open(APlayerController* PC);
	static bool Close(APlayerController* PC);
	static bool Click(APlayerController* PC);
#if !UE_BUILD_SHIPPING
	static bool Review(APlayerController* PC);
#endif
};
