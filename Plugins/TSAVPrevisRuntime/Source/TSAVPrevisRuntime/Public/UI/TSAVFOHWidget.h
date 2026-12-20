// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVFOHWidget.generated.h"

struct FTSAVFOHStage;
class ATSAVEventScenery;

struct TSAVPREVISRUNTIME_API FTSAVFOHUI
{
	static TSharedRef<SWidget> Editor(FTSAVFOHStage& Spec,TFunction<void()> OnChange);
};

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVFOHWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVEventScenery> Editing;
	FVector Placement=FVector::ZeroVector;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
