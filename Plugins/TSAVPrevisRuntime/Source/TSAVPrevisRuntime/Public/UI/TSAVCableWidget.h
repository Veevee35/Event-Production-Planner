// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVCableWidget.generated.h"

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVCableLegend final : public UUserWidget
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVCableWidget final : public UUserWidget
{
    GENERATED_BODY()
public:
    TWeakObjectPtr<AActor> Editing;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeDestruct() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
    TArray<TSharedPtr<FString>> Options;
    FString PortName,PortType,Direction=TEXT("both");
    TWeakObjectPtr<class UTSAVCableSubsystem> System;
};
