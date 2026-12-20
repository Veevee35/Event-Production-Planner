// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVSwitcherWidget.generated.h"

class ATSAVVideoSwitcher;
class ATSAVMediaSurfaceActor;

/** The router is pinned to this tool, independent of the current 3D selection. */
UCLASS()
class UTSAVSwitcherWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVVideoSwitcher> Router;
	static ATSAVVideoSwitcher* FindRouter(UWorld* World, AActor* Selected = nullptr);
	static FTransform DeskPlacement(UWorld* World, FTransform Fallback);
	static bool RouteConfidenceInput(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor, FGuid InputId);
	static bool LoadConfidenceNotes(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor, const FString& ImagePath, FString& Error);
#if !UE_BUILD_SHIPPING
	static bool ValidateConfidenceNotes(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor);
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
