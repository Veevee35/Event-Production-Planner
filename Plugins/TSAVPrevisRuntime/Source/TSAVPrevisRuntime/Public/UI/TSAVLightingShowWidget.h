// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVLightingShowWidget.generated.h"

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVLightingShowWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	FSimpleDelegate GuideBack,GuideNext;
#if !UE_BUILD_SHIPPING
	TWeakPtr<class STSAVLightingShowPanel> Preview;
#endif
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
