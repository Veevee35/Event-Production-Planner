// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "TSAVLEDWall.h"
#include "UI/TSAVLEDWallConfiguratorWidget.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Interaction/TSAVPlayerController.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "TSAVPrevisRuntime.h"

namespace TSAVLEDRigReview
{
	// Supply neutral surfaces for the isolated render. A black, unpatched
	// screen must be distinguishable from the otherwise black preview sky.
	static void ReviewSurface(UWorld* World,FVector Center,FVector Scale,FColor Color)
	{
		auto* Shell=World->SpawnActor<AStaticMeshActor>(Center,FRotator::ZeroRotator);
		if (!Shell) return;
		auto* Face=Shell->GetStaticMeshComponent();
		Face->SetMobility(EComponentMobility::Movable);
		Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Face->SetCastShadow(false);
		Face->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
		Face->SetWorldScale3D(Scale);
		auto* Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
		if (Surface)
			if (auto* MID=Face->CreateDynamicMaterialInstance(0,Surface))
			{
				MID->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Color));
				MID->SetScalarParameterValue(TEXT("Fill"),.3f);
			}
	}

	// Only run in an explicit unattended packaged session. The test world is never saved.
	static FAutoConsoleCommand RenderCommand(TEXT("tsav.ReviewLEDRigAndQuit"),
		TEXT("Render a tower wall, closeup, flown header and support editor in unattended standalone."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (GIsEditor || !FApp::IsUnattended()) return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frame=0,Wall=TWeakObjectPtr<ATSAVLEDWall>()](float) mutable
			{
				if (!GEngine) return true;
				for (const auto& Context : GEngine->GetWorldContexts())
				{
					UWorld* World=Context.World();
					if (!World || !World->IsGameWorld() || !World->HasBegunPlay()) continue;
					auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
					if (!PC) continue;
					++Frame;
					if (Frame==1)
					{
						ReviewSurface(World,FVector(-285,0,700),FVector(.05,56,14),FColor(89,105,126));
						ReviewSurface(World,FVector(600,0,-2),FVector(18,56,.04),FColor(77,83,92));
						if (auto* Key=World->SpawnActor<ADirectionalLight>(FVector(0,0,950),FRotator(-32,165,0)))
						{
							auto* Light=CastChecked<UDirectionalLightComponent>(Key->GetLightComponent());
							Light->SetMobility(EComponentMobility::Movable);
							Light->SetIntensity(64);
							Light->SetCastShadows(false);
						}
						Wall=World->SpawnActor<ATSAVLEDWall>(FVector(0,0,245),FRotator::ZeroRotator);
						if (Wall.IsValid())
						{
							Wall->Columns=8;
							Wall->Rows=5;
							Wall->bUseFantekTowers=true;
							Wall->bFlown=false;
							Wall->RebuildPanelLayout();
							PC->ViewFrom(FVector(521,-157,322),FVector(-25,0,225));
						}
					}
					if (Wall.IsValid())
					{
						auto Capture=[](const TCHAR* File,bool UI=false)
						{
							FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),UI,false);
						};
						if (Frame==45) Capture(TEXT("LED-Towers.png"));
						if (Frame==55) PC->ViewFrom(FVector(126,-253,431),FVector(-7,-101,406));
						if (Frame==82) Capture(TEXT("LED-Hardware.png"));
						if (Frame==92)
						{
							Wall->bUseFantekTowers=false;
							Wall->bFlown=true;
							Wall->RebuildPanelLayout();
							PC->ViewFrom(FVector(433,122,369),FVector(0,0,304));
						}
						if (Frame==119) Capture(TEXT("LED-Flown.png"));
						if (Frame==129)
						{
							if (auto* Widget=CreateWidget<UTSAVLEDWallConfiguratorWidget>(PC))
							{
								Widget->OpenForWall(Wall.Get());
								if (!Widget->IsInViewport()) Widget->AddToViewport(1100);
							}
						}
						if (Frame==155) Capture(TEXT("LED-SupportEditor.png"),true);
						if (Frame<162 || FScreenshotRequest::IsScreenshotRequested()) return true;
						UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LED_REVIEW_DONE"));
					}
					FPlatformMisc::RequestExit(false);
					return false;
				}
				return true;
			}));
		}));
}
#endif
