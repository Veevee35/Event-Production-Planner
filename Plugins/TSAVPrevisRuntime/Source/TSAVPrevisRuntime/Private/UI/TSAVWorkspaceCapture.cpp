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
							Click(1);
							const bool Restored=!W->IsWindowMaximized();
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
