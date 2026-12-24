// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVTimelineWidget.generated.h"

/** A view onto world-owned show playback. Closing a tab leaves the transport running. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVTimelineWidget final : public UUserWidget
{
	GENERATED_BODY()
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
