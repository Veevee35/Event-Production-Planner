// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVSwitcherWidget.generated.h"

class ATSAVVideoSwitcher;

/** The router is pinned to this tool, independent of the current 3D selection. */
UCLASS()
class UTSAVSwitcherWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVVideoSwitcher> Router;
	static ATSAVVideoSwitcher* FindRouter(UWorld* World, AActor* Selected = nullptr);
	static FTransform DeskPlacement(UWorld* World, FTransform Fallback);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
