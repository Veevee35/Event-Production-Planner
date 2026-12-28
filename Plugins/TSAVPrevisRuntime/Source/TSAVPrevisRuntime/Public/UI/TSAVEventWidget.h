// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVEventWidget.generated.h"

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVEventWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	/** Launch the native event setup, scoped to a clean project. */
	static bool Guide(APlayerController* PC,FSimpleDelegate OnBuilt);
#if !UE_BUILD_SHIPPING
	static bool ReviewGuide(int32 Phase,FString& Error);
#endif
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
