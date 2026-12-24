// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

// Camera operation on a switcher is independent of the rehearsal viewport.
struct FTSAVCameraPreferences
{
	float Pan=1, Tilt=1, Zoom=1, Iris=1, Focus=1;
	int32 Slot=INDEX_NONE;
	float Dead=.24f;
	bool bInvertTilt=false, bSwapLeft=false, bReverseFocus=false;
	static const FTSAVCameraPreferences& Get();
	void Save() const;
private:
	static FTSAVCameraPreferences& Current();
};
