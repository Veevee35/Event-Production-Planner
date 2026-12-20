// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Stage/TSAVStage.h"
#include "TSAVStageWidget.generated.h"

struct TSAVPREVISRUNTIME_API FTSAVStageUI
{
	/** Provide calculated dimensions (width, depth, deck top in cm) when the event wizard owns sizing. */
	static TSharedRef<SWidget> Editor(FTSAVStageSpec& Spec, TFunction<void()> OnChange,
		TFunction<FVector()> GetDimensions = {});
};

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVStageWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVStage> Editing;
	FVector Placement = FVector::ZeroVector;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
