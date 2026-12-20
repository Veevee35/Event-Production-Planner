// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Imports/TSAVModel.h"
#include "TSAVModelWidget.generated.h"

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVModelWidget final : public UUserWidget
{
    GENERATED_BODY()
public:
    bool bStage=false;
    TWeakObjectPtr<ATSAVModel> Editing;
    FVector Placement=FVector::ZeroVector;

    /** Shared import controls for the event wizard and authoring dialog. */
    static TSharedRef<SWidget> Options(FTSAVModelSpec& Spec,bool bStage,TFunction<void()> OnChanged);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    FTSAVModelSpec Draft;
    FString Feedback;
    void Apply(bool bCopy);
};
