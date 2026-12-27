// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class ATSAVVideoSwitcher;
class SWidget;

namespace TSAVProof
{
	TSharedRef<SWidget> Open(ATSAVVideoSwitcher* Router);
#if !UE_BUILD_SHIPPING
	bool Verify();
#endif
}
