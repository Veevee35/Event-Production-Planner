// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVCameraRiserWidget.generated.h"

class ATSAVEventScenery;

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVCameraRiserWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVEventScenery> Editing;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
