// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class AActor;
class ATSAVEventScenery;

/** A short-lived view of a camera station. Resolve it again after undo, redo or load. */
struct FTSAVCameraRiser
{
	ATSAVEventScenery* Riser=nullptr;
	ATSAVEventScenery* Deck=nullptr;
	TArray<AActor*> Equipment;

	static FTSAVCameraRiser Find(AActor* Selected);
	int32 StairSide() const;
	/** Stair side = INDEX_NONE for no operator deck, 0 rear, 1 left or 2 right. */
	bool Apply(float Height,int32 Side,FString& Error) const;
};
