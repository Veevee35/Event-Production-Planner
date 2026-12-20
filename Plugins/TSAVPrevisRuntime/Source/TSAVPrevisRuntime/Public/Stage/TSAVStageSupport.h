// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class AActor;

/** Equipment contact is evaluated once against the original deck and its occupants.
 *  A drag always uses the original actor transforms, so returning to the original
 *  height also returns the cargo exactly. Project restore never replays a lift. */
struct FTSAVStageSupport
{
	TWeakObjectPtr<AActor> Base;
	TWeakObjectPtr<AActor> Object;
	FTransform BaseBefore;
	FTransform Before;
	double Top = 0;

	FTransform AtHeight(const FTransform& NewBase) const;
	static void Capture(AActor* Deck, const TSet<AActor*>& Selected, TArray<FTSAVStageSupport>& Result);
	static FVector Resize(AActor* Deck, const FString& PreviousState, TArray<FTSAVStageSupport>& Result);
};
