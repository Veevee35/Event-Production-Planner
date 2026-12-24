// Copyright TSAV. All Rights Reserved.
// Reproducible standalone UI captures for the operator guide and layout review.
#include "TSAVPrevisRuntime.h"
#if !UE_BUILD_SHIPPING
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/NativeWidgetHost.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TSAVVideoSwitcher.h"
#include "Scene/TSAVEventBuilder.h"
#include "Interaction/TSAVPlayerController.h"
#include "Lighting/TSAVHouseLights.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVEventWidget.h"
#include "UI/TSAVProjectBrowserWidget.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SWindow.h"
#include "UnrealClient.h"

namespace TSAVWorkspaceCapture
{
	// Windows asks Slate for these same non-client zones on WM_NCHITTEST.
	static bool CheckResizeZones(SWindow& Window,bool bResizable)
	{
		using namespace EWindowZone;
		const Type Expected[3][3]={
			{TopLeftBorder,TopBorder,TopRightBorder},
			{LeftBorder,ClientArea,RightBorder},
			{BottomLeftBorder,BottomBorder,BottomRightBorder}};
		const auto Size=Window.GetSizeInScreen();
		const float X[]={2.f,float(Size.X)*.5f,float(Size.X)-2.f};
		const float Y[]={2.f,float(Size.Y)*.5f,float(Size.Y)-2.f};
		for (int32 Row=0;Row<3;++Row)
			for (int32 Col=0;Col<3;++Col)
			{
				if (Row==1 && Col==1) continue;
				const auto Zone=Window.GetCurrentWindowZone(FVector2f(X[Col],Y[Row]));
				if (bResizable ? Zone!=Expected[Row][Col] : IsBorder(Zone))
				{
					UE_LOG(LogTSAVPrevisRuntime,Warning,TEXT("Unexpected resize zone %d at %d,%d (resizable=%d)"),
						int32(Zone),Col,Row,int32(bResizable));
					return false;
				}
			}
		return true;
	}

	static FDelayedAutoRegisterHelper AutoCapture(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		if (GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(), TEXT("TSAVScreens"))) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Step=0, Frames=0, HouseStep=0, Original=FTSAVHouseSettings()](float) mutable
			{
				if (!GEngine || !GEngine->GameViewport || !GEngine->GameViewport->Viewport) return true;
				UWorld* World=GEngine->GameViewport->GetWorld();
				if (!World || !World->HasBegunPlay()) return true;
				auto* Player=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
				if (!Player || FScreenshotRequest::IsScreenshotRequested() || ++Frames<24) return true;
				Frames=0;
				if (FParse::Param(FCommandLine::Get(), TEXT("TSAVSettingsQA")))
				{
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					auto* Main=Widgets.IsEmpty()?nullptr:CastChecked<UTSAVMainWidget>(Widgets[0]);
					if (!Main || !Main->ReviewSettings(Step))
					{
						UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_SETTINGS_FAIL step=%d"),Step);
						FPlatformMisc::RequestExit(false);return false;
					}
					if (Step==9)
					{
						UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SETTINGS_PASS tabs=7 bind=1 cancel=1 apply=1 reset=1"));
						FPlatformMisc::RequestExit(false);return false;
					}
					if (Step>0)
					{
						const TCHAR* Shots[]={TEXT("Settings.png"),TEXT("Graphics.png"),TEXT("Viewer.png"),TEXT("BlockingSettings.png"),
							TEXT("CameraControl.png"),TEXT("Keybinds.png"),TEXT("ViewerKeys.png"),TEXT("ShowControl.png")};
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/Shots[Step-1]),true,false);
					}
					++Step;
					return true;
				}
				// A separate disposable sample exercises the actual title buttons. Offscreen
				// rendering can check the save prompt, but has no OS window state to test.
				if (FParse::Param(FCommandLine::Get(), TEXT("TSAVTitleQA")))
				{
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					auto* Main=Widgets.IsEmpty()?nullptr:CastChecked<UTSAVMainWidget>(Widgets[0]);
					auto* Host=Main?Cast<UNativeWidgetHost>(Main->WidgetTree->FindWidget(TEXT("WindowControls"))):nullptr;
					auto W=GEngine->GameViewport->GetWindow();
					if (!Host || !Host->GetContent() || !W || !W->GetNativeWindow()) { FPlatformMisc::RequestExit(false); return false; }
					auto Click=[Host](int32 I)
					{
						StaticCastSharedRef<SButton>(Host->GetContent()->GetChildren()->GetChildAt(I))->SimulateClick();
					};
					if (Step==0)
					{
						if (!FParse::Param(FCommandLine::Get(),TEXT("RenderOffscreen")) && W->GetWindowMode()==EWindowMode::Windowed)
						{
							if (W->IsWindowMaximized()) Click(1);
							Click(1);
							const bool Maximized=W->IsWindowMaximized();
							const bool Fixed=Maximized && CheckResizeZones(*W,false);
							Click(1);
							const bool Restored=!W->IsWindowMaximized();
							if (Restored && Fixed && W->IsUserSized() && W->HasSizingFrame() &&
								!W->ShouldPreserveAspectRatio() && CheckResizeZones(*W,true))
								UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WINDOW_RESIZE_PASS edges=4 corners=4 freeAspect=1 maximized=1"));
							Click(0);
							const bool Minimized=W->IsWindowMinimized();
							W->Restore();
							if (Maximized && Restored && Minimized && !W->IsWindowMinimized())
								UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_NATIVE_WINDOW_PASS"));
						}
						Main->LightingAction(ETSAVMenuAction::EditShow);
					}
					else if (Step==1 && Main->IsModalOpen())
					{
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Workspace.png")),true,false);
					}
					else if (Step==2)
					{
						TArray<UUserWidget*> Builders;
						UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Builders,UTSAVEventWidget::StaticClass(),true);
						if (Builders.Num()==1 && !World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->EventSetup.IsEmpty())
						{
							Builders[0]->RemoveFromParent();
							World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->MarkDirty();
							Click(2);
							if (UTSAVProjectBrowserWidget::IsOpen(Player))
								UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WINDOW_CLOSE_PASS editor=1 unsaved=1"));
						}
					}
					else
					{
						FPlatformMisc::RequestExit(false);
						return false;
					}
					++Step;
					return true;
				}
				// Hold the same camera and stage look used by Audience.png. Exercise
				// live changes on the existing grid, well after it has registered.
				if(Step==3 && HouseStep<5 && FParse::Param(FCommandLine::Get(),TEXT("TSAVHouseFaders")))
				{
					auto* House=World->GetSubsystem<UTSAVHouseLights>();
					if(HouseStep==0)
					{
						Original=House->GetSettings();
						auto Dim=Original;
						Dim.Master=.25f;
						House->SetSettings(Dim);
					}
					else if(HouseStep==2)
					{
						auto Zones=Original;
						for(int32 I=0;I<Zones.Zones.Num();++I)Zones.Zones[I].Level=I%2?.25f:1.f;
						House->SetSettings(Zones);
					}
					else if(HouseStep==4)House->SetSettings(Original);
					else
					{
						const TCHAR* File=HouseStep==1?TEXT("Master.png"):TEXT("Zones.png");
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),true,false);
					}
					++HouseStep;
					return true;
				}
				const bool bGrid=FParse::Param(FCommandLine::Get(),TEXT("TSAVMultiviewQA"));
				const bool bSwitcher=bGrid || FParse::Param(FCommandLine::Get(),TEXT("TSAVSwitchView"));
				if(Step==1 && bSwitcher)
				{
					TArray<UUserWidget*> Widgets;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
					if(Widgets.Num())
					{
						auto* Main=CastChecked<UTSAVMainWidget>(Widgets[0]);
						if(bGrid)
						{
							TActorIterator<ATSAVVideoSwitcher> Router(World);
							if(!Router || !Router->ValidateMultiviewOrderOffline())
							{
								UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_MULTIVIEW_ORDER_FAIL"));
								FPlatformMisc::RequestExit(false);
								return false;
							}
							Main->CaptureMultiview();
						}
						else Main->CaptureVideoSwitcher();
					}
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
				else if(Step==7 && FParse::Param(FCommandLine::Get(),TEXT("TSAVPodium")))
				{
					for (TActorIterator<ATSAVEventScenery> It(World);It;++It)
					{
						if (It->GetSettings().Kind!=ETSAVEventPiece::Lectern) continue;
						const auto Frame=It->GetActorTransform();
						Player->ViewFrom(Frame.TransformPosition(FVector(-160,-91,118)),Frame.TransformPosition(FVector(0,0,70)));
						UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PODIUM_VIEW"));
						break;
					}
				}
				else if(Step==8 && FParse::Param(FCommandLine::Get(),TEXT("TSAVPodium")))
				{
					FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Podium.png")),false,false);
				}
				else if (Step==0 || Step==2 || Step==6)
				{
					const TCHAR* Name=Step==0?TEXT("Workspace.png"):bSwitcher?TEXT("Switcher.png"):Step==2?(FParse::Param(FCommandLine::Get(),TEXT("TSAVPicker"))?TEXT("Picker.png"):TEXT("Audience.png")):TEXT("Plan.png");
					auto Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/(bGrid && Step==2?TEXT("Multiview.png"):Name));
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
