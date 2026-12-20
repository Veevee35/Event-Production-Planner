// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Drape/TSAVDrape.h"
#include "TSAVDrapeWidget.generated.h"

class ATSAVEventScenery;

struct TSAVPREVISRUNTIME_API FTSAVDrapeUI
{
    /** With a width provider, zero width means match the wizard's stage. */
    static TSharedRef<SWidget> Editor(FTSAVDrapeSpec& Spec,TFunction<void()> OnChange,TFunction<float()> AutoWidth={});
};

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVDrapeWidget final : public UUserWidget
{
    GENERATED_BODY()
public:
    TWeakObjectPtr<ATSAVDrape> Editing;
    TWeakObjectPtr<ATSAVEventScenery> Legacy;
    FVector Placement=FVector::ZeroVector;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};
