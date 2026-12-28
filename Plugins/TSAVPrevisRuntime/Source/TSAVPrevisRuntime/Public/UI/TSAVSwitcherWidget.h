// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVSwitcherWidget.generated.h"

class ATSAVVideoSwitcher;
class ATSAVMediaSurfaceActor;
class UTSAVMainWidget;
class STSAVMultiview;
namespace TSAVSwitch {class SCameraDesk; struct FOpeningLesson;}

// The camera being operated is distinct from all bus assignments. Share it
// between Camera control and Multiview even when one is closed.
struct FTSAVCameraSelection
{
	FGuid Input;
	TWeakPtr<TSAVSwitch::SCameraDesk> Desk;
	TWeakPtr<STSAVMultiview> Multiview;
	TWeakPtr<SWidget> Switcher;
	void Select(FGuid Id);
};

/** The router is pinned to this tool, independent of the current 3D selection. */
UCLASS()
class UTSAVSwitcherWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVVideoSwitcher> Router;
	TWeakObjectPtr<UTSAVMainWidget> Main;
	TSharedPtr<FTSAVCameraSelection> Selection;
	// Opt-in practice uses the real switcher, pinned to the opening's routed sources.
	TSharedPtr<TSAVSwitch::FOpeningLesson> OpeningLesson;
	static bool StartOpeningGuide(APlayerController* PC, FSimpleDelegate OnComplete, FSimpleDelegate OnBack=FSimpleDelegate());
	static bool IsOpeningGuideOpen(UWorld* World);
	static ATSAVVideoSwitcher* FindRouter(UWorld* World, AActor* Selected = nullptr);
	static FTransform DeskPlacement(UWorld* World, FTransform Fallback);
	static bool RouteConfidenceInput(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor, FGuid InputId);
	static bool LoadConfidenceNotes(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor, const FString& ImagePath, FString& Error);
#if !UE_BUILD_SHIPPING
	static bool GuideCheck(int32 Action,FString& Error);
	static bool ValidateConfidenceNotes(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor);
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

UCLASS()
class UTSAVCameraControlWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVVideoSwitcher> Router;
	TWeakObjectPtr<UTSAVMainWidget> Main;
	TSharedPtr<FTSAVCameraSelection> Selection;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

UCLASS()
class UTSAVMultiviewWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVVideoSwitcher> Router;
	TWeakObjectPtr<UTSAVMainWidget> Main;
	TSharedPtr<FTSAVCameraSelection> Selection;
	void ReleaseFeeds();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeDestruct() override;
private:
	TWeakPtr<STSAVMultiview> View;
};
