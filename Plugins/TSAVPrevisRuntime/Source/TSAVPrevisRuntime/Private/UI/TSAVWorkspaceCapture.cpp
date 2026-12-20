// Copyright TSAV. All Rights Reserved.
// Reproducible standalone UI captures for the operator guide and layout review.
#include "TSAVPrevisRuntime.h"
#if !UE_BUILD_SHIPPING
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Interaction/TSAVPlayerController.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "UI/TSAVMainWidget.h"
#include "UnrealClient.h"

namespace TSAVWorkspaceCapture
{
	static FDelayedAutoRegisterHelper AutoCapture(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		if (GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(), TEXT("TSAVScreens"))) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Step=0, Frames=0](float) mutable
			{
				if (!GEngine || !GEngine->GameViewport || !GEngine->GameViewport->Viewport) return true;
				UWorld* World=GEngine->GameViewport->GetWorld();
				if (!World || !World->HasBegunPlay()) return true;
				auto* Player=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
				if (!Player || FScreenshotRequest::IsScreenshotRequested() || ++Frames<24) return true;
				Frames=0;
				const bool bSwitcher=FParse::Param(FCommandLine::Get(),TEXT("TSAVSwitchView"));
				if(Step==1 && bSwitcher)
				{
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					if(Widgets.Num()) CastChecked<UTSAVMainWidget>(Widgets[0])->CaptureVideoSwitcher();
				}
				else if (Step==1 && FParse::Param(FCommandLine::Get(),TEXT("TSAVPicker")))
				{
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					if (Widgets.Num()) CastChecked<UTSAVMainWidget>(Widgets[0])->CaptureFixturePicker();
				}
				else if (Step==3 && (bSwitcher || FParse::Param(FCommandLine::Get(),TEXT("TSAVPicker"))))
				{
					FPlatformMisc::RequestExit(false);
					return false;
				}
				else if (Step==1 && !FParse::Param(FCommandLine::Get(), TEXT("TSAVWelcome")))
				{
					Player->ViewAudience();
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					if (Widgets.Num()) CastChecked<UTSAVMainWidget>(Widgets[0])->SetPresentation(true);
				}
				else if(Step==3 || Step==4)
				{
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					if (Widgets.Num()) CastChecked<UTSAVMainWidget>(Widgets[0])->CaptureShowLook(Step==4);
				}
				else if(Step==5) Player->ViewTop();
				else if (Step==0 || Step==2 || Step==6)
				{
					const TCHAR* Name=Step==0?TEXT("Workspace.png"):bSwitcher?TEXT("Switcher.png"):Step==2?(FParse::Param(FCommandLine::Get(),TEXT("TSAVPicker"))?TEXT("Picker.png"):TEXT("Audience.png")):TEXT("Plan.png");
					auto Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/Name);
					FScreenshotRequest::RequestScreenshot(Path,true,false);
					UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WORKSPACE_SCREEN %s"),*Path);
				}
				else
				{
					FPlatformMisc::RequestExit(false);
					return false;
				}
				++Step;
				return true;
			}));
	});
}
#endif
