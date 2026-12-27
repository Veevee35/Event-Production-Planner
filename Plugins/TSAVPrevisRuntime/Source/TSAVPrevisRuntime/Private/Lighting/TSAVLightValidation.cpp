// Copyright TSAV. All Rights Reserved.
#include "TSAVPrevisRuntime.h"
#if !UE_BUILD_SHIPPING
#include "Lighting/TSAVFixtureSharing.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVEditPawn.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Lighting/TSAVBasicLights.h"
#include "Lighting/TSAVLightTools.h"
#include "Lighting/TSAVLightAim.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "Lighting/TSAVHouseLights.h"
#include "TSAVDMXFixture.h"
#include "TSAVGobo.h"
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVLightConsoleWidget.h"
#include "Lighting/TSAVLightingShow.h"
#include "UI/TSAVMainWidget.h"
#include "Workbench/TSAVWorkbench.h"
#include "Core/TSAVUnits.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SScrollBox.h"

namespace TSAVLightValidation
{
	static UWorld* Ready()
	{
		if (!GEngine || !GEngine->GameViewport) return nullptr;
		auto* World=GEngine->GameViewport->GetWorld();
		return World && World->HasBegunPlay() && World->GetFirstPlayerController() && World->GetFirstPlayerController()->GetLocalPlayer() ? World : nullptr;
	}

	static UTSAVLightPanel* Pick(UWorld* World, AActor* Fixture)
	{
		if (!World->GetFirstPlayerController()->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Fixture)) return nullptr;
		auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
		auto* Light=PC?PC->GetLightPanel():nullptr;
		if(Light && Light->bDocked)
		{
			Light->Select(Fixture);
			Light->TakeWidget();
		}
		return Light;
	}

	static bool Fail(const FString& Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_LIGHT_TOOLS_FAIL %s"),*Detail);
		return false;
	}
	static const TCHAR* TestSVG=TEXT("<svg viewBox='0 0 100 100'><path d='M7 0h10v100H7z M26 0h10v100H26z M45 0h10v100H45z M64 0h10v100H64z M83 0h10v100H83z'/></svg>");

	static bool CheckSVG(ATSAVDMXFixture* Fixture)
	{
		FString Why;
		TArray<uint8> Mask;
		if (TSAVGobo::Validate(TEXT("<svg><script/><circle r='100'/></svg>"),Why) ||
			TSAVGobo::Validate(TEXT("<svg><image href='unavailable'/></svg>"),Why) ||
			TSAVGobo::Validate(TEXT("<svg><path d='M0 0Z' transform='translate(0 1 2)'/></svg>"),Why) ||
			TSAVGobo::Validate(TEXT("<svg></svg>"),Why)) return Fail(TEXT("Unsafe or empty SVG accepted"));
		const FString Plate=TEXT("<svg width='100' height='50' xmlns:sodipodi='http://sodipodi.sourceforge.net/DTD/sodipodi-0.dtd'>")
			TEXT("<sodipodi:namedview/><style>.plate{fill:white;}</style><rect width='100' height='50' class='plate'/>")
			TEXT("<g transform='translate(50 25)'><circle r='10'/></g></svg>");
		if (!TSAVGobo::Rasterize(Plate,Mask,Why)) return Fail(Why);
		constexpr int32 W=TSAVGobo::Size;
		const int32 Mid=W*W/2;
		if (Mask.Num()!=W*W || Mask[W/2]!=0 || Mask[Mid+W/2]!=0 || Mask[Mid+W/4]!=255) return Fail(TEXT("SVG aspect or luminance"));
		if (!TSAVGobo::Rasterize(TestSVG,Mask,Why) || Mask[Mid+W/2]!=255 || Mask[Mid+W/5]!=0) return Fail(TEXT("SVG black silhouette"));
		Fixture->CustomGobos.Add({0,31,TEXT("Strips"),TestSVG});
		auto Set=[Fixture](int32 Byte)
		{
			FDMXNormalizedAttributeValueMap Values;
			Values.Map.Add(FDMXAttributeName(TEXT("Gobo")),Byte/255.f);
			Fixture->ApplyAttributeValues(Values,true);
			return Cast<UMaterialInstanceDynamic>(Fixture->GetBeamLightComponent()->LightFunctionMaterial);
		};
		auto* MID=Set(0);
		if (!MID || MID->K2_GetScalarParameterValue(TEXT("GoboIndex"))!=5.f) return Fail(TEXT("SVG at DMX zero"));
		auto* Texture=Cast<UTexture2D>(MID->K2_GetTextureParameterValue(TEXT("GoboMask")));
		if (!Texture || Texture->GetPlatformData()->Mips.Num()!=12 || Texture->GetPlatformData()->SizeX!=W ||
			!Set(31) || MID->K2_GetScalarParameterValue(TEXT("GoboIndex"))!=5.f) return Fail(TEXT("Missing filtered SVG or last slot"));
		if (!Set(32) || MID->K2_GetScalarParameterValue(TEXT("GoboIndex"))!=0.f ||
			MID->K2_GetTextureParameterValue(TEXT("GoboMask"))==Texture) return Fail(TEXT("SVG leaked past range"));
		if (!Set(15) || MID->K2_GetTextureParameterValue(TEXT("GoboMask"))!=Texture) return Fail(TEXT("SVG texture was not shared"));
		Fixture->CustomGobos.Reset();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SVG_GOBO_PASS size=%d mips=12 range=0-31"),W);
		return true;
	}
	static bool CheckGoboRange(UWorld* World)
	{
		{
			auto* Exchange=World->SpawnActor<ATSAVDMXFixture>();
			if (!Exchange) return false;
			ON_SCOPE_EXIT { Exchange->Destroy(); };
			if (!FTSAVFixturePreset::Review(*Exchange)) return false;
		}
		auto* Fixture=World->SpawnActor<ATSAVDMXFixture>();
		if (!Fixture) return Fail(TEXT("Gobo test fixture"));
		ON_SCOPE_EXIT { Fixture->Destroy(); };
		if (!CheckSVG(Fixture)) return false;
		auto* Beam=Fixture->GetBeamLightComponent();
		const float Stock=Fixture->AttenuationRadiusCm;
		auto Set=[Fixture](float Gobo,float Prism=0.f)
		{
			FDMXNormalizedAttributeValueMap Values;
			Values.Map.Add(FDMXAttributeName(TEXT("Dimmer")),.7f);
			Values.Map.Add(FDMXAttributeName(TEXT("Gobo")),Gobo);
			Values.Map.Add(FDMXAttributeName(TEXT("Prism")),Prism);
			Fixture->ApplyAttributeValues(Values,true);
		};
		Set(0);
		const float Intensity=Beam->Intensity;
		if (Beam->AttenuationRadius!=Stock || Intensity<=0) return Fail(TEXT("Open beam range"));
		Set(.25f);
		const float Range=Beam->AttenuationRadius;
		if (!Beam->LightFunctionMaterial || Range<6000.f || Beam->Intensity!=Intensity || !Beam->bUseInverseSquaredFalloff ||
			Beam->bAllowMegaLights || Fixture->AttenuationRadiusCm!=Stock) return Fail(TEXT("Projected gobo reach or power"));
		Set(.5f,1);
		TArray<USpotLightComponent*> Lights;
		Fixture->GetComponents(Lights);
		if (Fixture->GetActivePrismBeamCount()!=3) return Fail(TEXT("Gobo prism beams"));
		for (auto* Light:Lights)
			if (Light->AttenuationRadius!=Range || !Light->LightFunctionMaterial || Light->LightFunctionFadeDistance*.8f < 15240.f) return Fail(TEXT("Prism lost gobo reach or observer range"));
		Set(.1f);
		if (Beam->AttenuationRadius!=Stock || Fixture->GetActivePrismBeamCount()) return Fail(TEXT("Empty gobo slot"));
		Set(.75f);
		Fixture->Optics.bEnabled=false;
		Fixture->RefreshPreview();
		if (Beam->AttenuationRadius!=Stock || Beam->LightFunctionMaterial) return Fail(TEXT("Disabled gobo retained projection"));
		Fixture->Optics.bEnabled=true;
		Fixture->AttenuationRadiusCm=1600.f;
		Set(.9f);
		if (Beam->AttenuationRadius!=1600.f) return Fail(TEXT("Overrode custom throw limit"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_GOBO_RANGE_PASS stock=%.0f projected=%.0f prism=1 restore=1 custom=1"),Stock,Range);
		return true;
	}

	static bool Validate(UWorld* World)
	{
		if (!CheckGoboRange(World)) return false;
		FTSAVEventOptions Setup;
		Setup.bVideo=Setup.bAudio=false;
		FTSAVEventLayout Layout;
		FString Message, Path;
		if (!FTSAVEventBuilder::Build(World,Setup,Layout,Message)) return Fail(Message);
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		auto Front=TActorIterator<ATSAVDMXFixture>(World);
		if (!Front || !History || !Project) return Fail(TEXT("Event missing lighting or project services"));
		ATSAVDMXFixture* First=*Front;
		const auto* Meta=First->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Meta) return Fail(TEXT("No persistent ID"));
		const FGuid Id=Meta->ObjectId;
		auto* Popup=Pick(World,First);
		if (!Popup || !Popup->CheckControls()) return Fail(TEXT("Popup sliders, motion or aim"));
		auto* Beam=First->GetBeamLightComponent();
		FVector Target;
		if (!TSAVLightTools::TraceTarget(World,First,FVector(0,113,315),FVector(0,0,-1),Target)
			|| !Beam || FVector::DotProduct((Target-Beam->GetComponentLocation()).GetSafeNormal(),Beam->GetForwardVector())<.99999)
			return Fail(TEXT("Beam did not hit a picked surface"));
		if (!History->Undo() || First->PreviewEffects.Num()!=6 || !First->PreviewEffects[0].Wave ||
			!History->Redo() || First->PreviewEffects.Num()!=6 || First->PreviewEffects[0].Wave) return Fail(TEXT("Undo/redo light aim"));
		auto* Spot=Cast<ATSAVBasicSpot>(History->SpawnActorClass(World,ATSAVBasicSpot::StaticClass(),FTransform(FVector(-310,0,280)),
			FText::FromString(TEXT("=Test,\"quoted\"")),ETSAVObjectType::Fixture));
		if (!Spot || !TSAVLightTools::Aim(Spot,Target,Message) || FVector::DotProduct(Spot->GetActorForwardVector(), (Target-Spot->GetActorLocation()).GetSafeNormal())<.99999) return Fail(TEXT("Room light mounting angle"));
		// One surface click solves distinct DMX pan/tilt values and the static
		// mount separately. Neither a locked fixture nor a non-light should move.
		++Front;
		if (!Front) return Fail(TEXT("Missing second head"));
		ATSAVDMXFixture* Peer=*Front;
		++Front;
		if (!Front) return Fail(TEXT("Missing locked head"));
		ATSAVDMXFixture* Locked=*Front;
		auto* Lock=Locked->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Lock) return Fail(TEXT("Missing lock info"));
		Lock->bLocked=true;
		const auto SpotPose=Spot->GetActorTransform();
		const auto FirstDirection=Beam->GetForwardVector();
		const auto OtherDirection=Peer->GetBeamLightComponent()->GetForwardVector();
		const auto FixedDirection=Locked->GetBeamLightComponent()->GetForwardVector();
		auto* Player=World->GetFirstPlayerController();
		auto* Group=Player->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
		Group->ReplaceSelection({Locked,Peer,Spot,First});
		Popup->Select(First);
		// Headless validation doesn't host the inspector. Keep Slate alive for the visibility and drag checks.
		const auto LiveInspector=Popup->TakeWidget();
		Popup->BeginReviewAim();
		const FVector Eye(18,-139,315),Dir(0,0,-1);
		FVector GroupTarget;
		if (!TSAVLightTools::TraceTarget(World,First,Eye,Dir,GroupTarget,Group->GetSelectedActors())) return Fail(TEXT("No group target"));
		Popup->AimAtCursor(Eye,Dir);
		const auto OnTarget=[&](const USceneComponent* Lamp)
		{
			return FVector::DotProduct((GroupTarget-Lamp->GetComponentLocation()).GetSafeNormal(),Lamp->GetForwardVector())>.99999;
		};
		const auto GroupAimed=[&]()
		{
			return OnTarget(Beam) && OnTarget(Peer->GetBeamLightComponent()) &&
				FVector::DotProduct((GroupTarget-Spot->GetActorLocation()).GetSafeNormal(),Spot->GetActorForwardVector())>.99999 &&
				FixedDirection.Equals(Locked->GetBeamLightComponent()->GetForwardVector(),.0001) && Group->NumSelected()==4;
		};
		if (!GroupAimed()) return Fail(TEXT("Multi-light aim, lock or selection"));
		if (!History->Undo() || !SpotPose.Equals(Spot->GetActorTransform(),.0001) ||
			!FirstDirection.Equals(Beam->GetForwardVector(),.0001) ||
			!OtherDirection.Equals(Peer->GetBeamLightComponent()->GetForwardVector(),.0001) ||
			!History->Redo() || !GroupAimed()) return Fail(TEXT("One-step undo/redo of group aim"));
		if (!TSAVLightAim::CheckGeometry()) return Fail(TEXT("Line distribution or stage order"));
		const TArray<AActor*> Directional={First,Peer,Spot};
		const TArray<FVector> Positions={First->GetActorLocation(),Peer->GetActorLocation(),Spot->GetActorLocation()};
		const FVector Right(0,-200,315),Left(0,200,315);
		FVector Start,End;
		if (!TSAVLightTools::TraceTarget(World,First,Right,Dir,Start,Directional) ||
			!TSAVLightTools::TraceTarget(World,First,Left,Dir,End,Directional)) return Fail(TEXT("Aim line endpoints"));
		auto HitsPoint=[](AActor* Actor,const FVector& Point)
		{
			auto* Head=Cast<ATSAVDMXFixture>(Actor);
			const USceneComponent* Source=Head ? static_cast<USceneComponent*>(Head->GetBeamLightComponent()) : Actor->GetRootComponent();
			return Source && FVector::DotProduct((Point-Source->GetComponentLocation()).GetSafeNormal(),Source->GetForwardVector())>.99999;
		};
		for(bool bCross:{false,true})
		{
			Popup->BeginReviewAim(false,bCross);
			Popup->AimAtCursor(Right,Dir,true);
			if (!Popup->IsDrawingLine()) return Fail(TEXT("Shift press did not start a visible line"));
			if (!Popup->UpdateAimLine(Left,Dir,false)) return Fail(TEXT("Line preview lost target"));
			if (!GroupAimed()) return Fail(TEXT("Line preview modified fixtures"));
			if (!Popup->UpdateAimLine(Left,Dir,true) || Popup->IsTargeting()) return Fail(TEXT("Line release"));
			const auto Expected=TSAVLightAim::LineTargets(Positions,Start,End,bCross);
			auto CheckSpread=[&]()
			{
				for(int32 I=0; I<Directional.Num(); ++I)
					if (!HitsPoint(Directional[I],Expected[I])) return false;
				return FixedDirection.Equals(Locked->GetBeamLightComponent()->GetForwardVector(),.0001);
			};
			if (!CheckSpread()) return Fail(bCross?TEXT("Cross-shoot target positions"):TEXT("Even spread target positions"));
			if (!History->Undo() || !GroupAimed()) return Fail(TEXT("Line undo"));
			if (!History->Redo() || !CheckSpread()) return Fail(TEXT("Line redo"));
			if (!History->Undo() || !GroupAimed()) return Fail(TEXT("Line restore"));
		}
		Popup->BeginReviewAim();
		Popup->AimAtCursor(Right,Dir,true);
		Popup->CancelAim();
		if (Popup->UpdateAimLine(Left,Dir,true) || !GroupAimed()) return Fail(TEXT("Cancelled line changed aim"));
		Popup->BeginReviewAim(true);
		const auto Order=TSAVLightAim::StageOrder(Positions);
		Popup->AimAtCursor(Right,FVector::ZeroVector);
		for (int32 I=0; I<Order.Num(); ++I)
		{
			auto* Head=Directional[Order[I]];
			if (Popup->ActiveAimLight()!=Head) return Fail(TEXT("Stage-right step order or invalid click"));
			Popup->AimAtCursor(I%2?Left:Right,Dir);
			if (!HitsPoint(Head,I%2?End:Start)) return Fail(TEXT("Step missed target"));
			for(int32 J=I+1;J<Order.Num();++J)
				if (!HitsPoint(Directional[Order[J]],GroupTarget)) return Fail(TEXT("Step advanced another light"));
		}
		if (Popup->IsTargeting() || Popup->ActiveAimLight() || !History->Undo() || !History->Undo() ||
			!History->Undo() || !GroupAimed()) return Fail(TEXT("Step undo or completion"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_AIM_MODES_PASS even=1 cross=1 step=3 cancel=1 preview=1 locked=1 undo=1 redo=1"));
		if(!Popup->CheckGroupControls(Peer,Locked,Spot))return Fail(TEXT("Group sliders, mixed values, optics, effects or history"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_GROUP_LOOK_PASS moving=2 spot=1 locked=1 rgb=1 optics=1 timing=1 mixed=1 undo=1 redo=1"));
		{
			auto* Console=CreateWidget<UTSAVLightConsoleWidget>(Player);
			if(!Console)return Fail(TEXT("Light console construction"));
			const auto Desk=Console->TakeWidget();
			if(!Console->CheckConsole())return Fail(TEXT("Light console selection, group recall, edit or undo"));
		}
		Lock->bLocked=false;
		Group->SelectLights({Peer},false,true);
		if (Group->NumSelected()!=3 || Group->IsSelected(Peer)) return Fail(TEXT("Toggle marquee"));
		Group->SelectLights({Peer,Spot},true,false);
		if (Group->NumSelected()!=4 || !Group->IsSelected(Peer)) return Fail(TEXT("Additive marquee"));
		Group->ClearSelection();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_GROUP_AIM_PASS moving=2 fixed=1 locked=1 undo=1 redo=1"));
		Spot->Set(TEXT("Zoom"),.71f);
		auto* Duplicate=World->SpawnActor<ATSAVDMXFixture>();
		if (!Duplicate || !Duplicate->RestoreTSAVState(First->CaptureTSAVState())) return Fail(TEXT("Overlapping fixture setup"));
		FString CSV;
		if (!TSAVLightTools::WritePatch(World,Path,Message) || !FFileHelper::LoadFileToString(CSV,*Path)
			|| !CSV.Contains(FString(TEXT("Visible,X "))+TSAVUnits::DistanceUnit()+TEXT(",Y ")) ||
			!CSV.Contains(TEXT("Overlap")) || !CSV.Contains(TEXT("'=Test,\"\"quoted\"\"")) || !CSV.Contains(TEXT("Preview only")))
			return Fail(TEXT("CSV overlap, preview-only fixtures and spreadsheet escaping"));
		Duplicate->Destroy();
		if (!TSAVLightTools::WritePatch(World,Path,Message) || !FFileHelper::LoadFileToString(CSV,*Path) || CSV.Contains(TEXT("Overlap")))
			return Fail(TEXT("Patch collision after removing duplicate"));
		const FString ProjectPath=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Automation/LightTools")/(FGuid::NewGuid().ToString()+TEXT(".tsav")));
		auto* House=World->GetSubsystem<UTSAVHouseLights>();
		if(!House->Check(Message))return Fail(Message);
		const auto HouseLook=House->GetSettings();
		if(!Project->SaveProject(ProjectPath))return Fail(TEXT("Project save"));
		Project->NewProject();
		if(House->GetSettings().bEnabled || House->IsActive())return Fail(TEXT("New show retained house grid"));
		if(!Project->LoadProject(ProjectPath))return Fail(TEXT("Project round trip"));
		if(!House->IsActive() || HouseLook!=House->GetSettings())return Fail(TEXT("Saved house settings"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_PASS pitch=304.8 centered=1 zones=6 blackout=1 restore=1 undo=1 saved=1"));
		const auto* ReloadedShow=ATSAVLightingShow::Find(World);
		if(!ReloadedShow || !ReloadedShow->GetData().Groups.ContainsByPredicate([Id](const auto& G)
			{return G.Name==TEXT("Console test") && G.Fixtures.Num()==3 && G.Fixtures.Contains(Id);}))
			return Fail(TEXT("Saved light console group"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LIGHT_CONSOLE_PASS select=1 recall=1 mixedTypes=1 undo=1 saveLoad=1"));
		TActorIterator<ATSAVBasicSpot> ReloadedSpot(World);
		if (!ReloadedSpot || !FMath::IsNearlyEqual(ReloadedSpot->Read(TEXT("Zoom")),.71f)) return Fail(TEXT("Restored room light"));
		for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
		{
			const auto* Data=It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (!Data || Data->ObjectId!=Id) continue;
			if (It->PreviewEffects.Num()!=6 || It->PreviewEffects[5].Wave!=4 || It->PreviewEffects[0].Wave ||
				!FMath::IsNearlyEqual(It->GetPreviewChannel(TEXT("Focus")),.82f) ||
				!FMath::IsNearlyEqual(It->GetPreviewChannel(TEXT("Gobo")),.5f)) return Fail(TEXT("Restored effect channels"));
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LIGHT_TOOLS_PASS lanes=6 patch=%s"),*Path);
			return true;
		}
		return Fail(TEXT("Missing fixture after loading"));
	}

	static FAutoConsoleCommand Check(TEXT("tsav.ValidateLightToolsAndQuit"),TEXT("Check the light popup, aiming, effects, CSV and save/load in an isolated session."),
		FConsoleCommandDelegate::CreateLambda([]()
	{
		if (GIsEditor || !FApp::IsUnattended()) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			auto* World=Ready();
			if (!World) return true;
			Validate(World);
			FPlatformMisc::RequestExit(false);
			return false;
		}),.1f);
	}));

	// Hold the camera at 500 ft from the wall for two very different throws.
	// The compact fixture's 4 m bounding sphere falls below UE's stock 3%
	// light cull and its projected mask below the 32-texel fallback cutoff.
	// A plain spot cannot pass: require several alternating dark/bright bands.
	static FDelayedAutoRegisterHelper GoboThrow(EDelayedRegisterRunPhase::EndOfEngineInit,[]()
	{
		if (GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVGoboThrow"))) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frames=0,Target=FVector::ZeroVector](float) mutable
		{
			auto* World=Ready();
			if (!World || FScreenshotRequest::IsScreenshotRequested()) return true;
			const bool bFallback=FParse::Param(FCommandLine::Get(),TEXT("TSAVGoboFallback"));
			const bool bCompact=bFallback || FParse::Param(FCommandLine::Get(),TEXT("TSAVGoboCompact"));
			const bool bSVG=FParse::Param(FCommandLine::Get(),TEXT("TSAVGoboSVG"));
			const bool bDistant=bSVG || bCompact || FParse::Param(FCommandLine::Get(),TEXT("TSAVGoboObserver"));
			const double ThrowCm=bCompact ? 380. : 4500.;
			const double ViewCm=bDistant ? 500.*30.48 : 1360.;
			const TCHAR* Case=bSVG ? TEXT("SVG") : bFallback ? TEXT("Fallback") : bCompact ? TEXT("Compact") : bDistant ? TEXT("Observer") : TEXT("Throw");
			const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Gobo%s.png"),Case));
			if (++Frames==1)
			{
				// Simulate rendering without a free atlas slot, in this test process only.
				if (bFallback)
				{
					auto* Deferred=IConsoleManager::Get().FindConsoleVariable(TEXT("r.Deferred.UsesLightFunctionAtlas"));
					if (Deferred) Deferred->Set(0,ECVF_SetByCode);
					if (!Deferred || Deferred->GetInt()!=0)
					{
						FPlatformMisc::RequestExit(false);
						return Fail(TEXT("Gobo fallback setup"));
					}
				}
				auto* Fixture=World->SpawnActor<ATSAVDMXFixture>(FVector(0,0,1500),FRotator::ZeroRotator);
				auto* Wall=World->SpawnActor<AStaticMeshActor>();
				auto* Plane=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane"));
				if (!Fixture || !Wall || !Plane)
				{
					FPlatformMisc::RequestExit(false);
					return Fail(TEXT("Gobo throw setup"));
				}
				Fixture->MinimumBeamAngleDegrees=Fixture->MaximumBeamAngleDegrees=bCompact ? 42.f : 7.f;
				if (bCompact)
				{
					Fixture->AttenuationRadiusCm=600.f;
					Fixture->MaximumIntensityLumens=15000.f;
				}
				FDMXNormalizedAttributeValueMap Values;
				// The built-in pattern here is open, so only an actual SVG can pass.
				if (bSVG) Fixture->CustomGobos.Add({0,31,TEXT("Strips"),TestSVG});
				Values.Map.Add(FDMXAttributeName(TEXT("Gobo")),bSVG ? .09f : .25f);
				Values.Map.Add(FDMXAttributeName(TEXT("Dimmer")),1.f);
				Values.Map.Add(FDMXAttributeName(TEXT("Red")),1.f);
				Values.Map.Add(FDMXAttributeName(TEXT("Green")),.1f);
				Values.Map.Add(FDMXAttributeName(TEXT("Blue")),.02f);
				Fixture->ApplyAttributeValues(Values,true);
				auto* Beam=Fixture->GetBeamLightComponent();
				if (bCompact && Beam->AttenuationRadius!=600.f)
				{
					FPlatformMisc::RequestExit(false);
					return Fail(TEXT("Compact gobo changed custom throw"));
				}
				Target=Beam->GetComponentLocation()+FVector(ThrowCm,0,0);
				Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				Wall->GetStaticMeshComponent()->SetStaticMesh(Plane);
				Wall->SetActorTransform(FTransform(FQuat::FindBetweenNormals(FVector::UpVector,-FVector::ForwardVector),Target,FVector(32)));
				// Offset the far camera slightly to keep the fixture out of the sightline.
				const FVector Offset=bDistant ? FVector(1,.24,0).GetSafeNormal()*ViewCm : FVector(ViewCm,0,0);
				CastChecked<ATSAVPlayerController>(World->GetFirstPlayerController())->ViewFrom(Target-Offset,Target);
			}
			if (Frames==40) FScreenshotRequest::RequestScreenshot(Path,false,false);
			if (Frames<44) return true;
			FImage Image;
			if (!FImageUtils::LoadImage(*Path,Image) || Image.SizeX<64 || Image.SizeY<64)
			{
				if (Frames<120) return true;
				FPlatformMisc::RequestExit(false);
				return Fail(TEXT("Missing throw capture"));
			}
			auto Edges=[&Image](bool Across)
			{
				int32 Count=0;
				bool bLit=false;
				const int32 Half=FMath::Min(Image.SizeX/6,Image.SizeY/3);
				for (int32 I=-Half; I<=Half; ++I)
				{
					const auto Pixel=Image.GetOnePixelLinear(Image.SizeX/2+(Across?I:0),Image.SizeY/2+(Across?0:I));
					const float Contrast=Pixel.R-Pixel.B;
					if (bLit ? Contrast<.04f : Contrast>.12f) { bLit=!bLit; ++Count; }
				}
				return Count;
			};
			const int32 Count=FMath::Max(Edges(true),Edges(false));
			FVector Eye;
			FRotator Rotation;
			World->GetFirstPlayerController()->GetPlayerViewPoint(Eye,Rotation);
			const double Distance=FVector::Dist(Eye,Target);
			const bool bPass=Count>=6 && FMath::IsNearlyEqual(Distance,ViewCm,1.);
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_GOBO_%s_%s meters=%.1f cameraFeet=%.1f edges=%d"),*FString(Case).ToUpper(),bPass ? TEXT("PASS") : TEXT("FAIL"),ThrowCm/100.,Distance/30.48,Count);
			FPlatformMisc::RequestExit(false);
			return false;
		}));
	});

	static FDelayedAutoRegisterHelper Capture(EDelayedRegisterRunPhase::EndOfEngineInit,[]()
	{
		if (GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVLightScreens"))) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step=0,Frames=0,Panel=TWeakObjectPtr<UTSAVLightPanel>()](float) mutable
		{
			auto* World=Ready();
			if (!World || FScreenshotRequest::IsScreenshotRequested() || ++Frames<26) return true;
			Frames=0;
			if (Step==0)
			{
				TActorIterator<ATSAVDMXFixture> First(World);
				if (!First) return true;
				Panel=Pick(World,*First);
				if (!Panel.IsValid() || !Panel->CheckControls())
				{
					Fail(TEXT("Preview setup"));
					FPlatformMisc::RequestExit(false);
					return false;
				}
			}
			else if (Step==1 || Step==3 || Step==5)
			{
				const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/(Step==1?TEXT("Light.png"):Step==3?TEXT("LightEffects.png"):TEXT("LightGobo.png")));
				FScreenshotRequest::RequestScreenshot(Path,true,false);
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LIGHT_SCREEN %s"),*Path);
			}
			else if (Step==2 && Panel.IsValid()) Panel->ShowEffects(true);
			else if (Step==4 && Panel.IsValid())
			{
				// Isolate the chosen fixture for a close inspection of the
				// projected pattern. Only used in the unsaved sample run.
				auto* Player=CastChecked<ATSAVPlayerController>(World->GetFirstPlayerController());
				auto* Selected=Player->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->GetPrimarySelection();
				FVector Target;
				FString Message;
				if (!TSAVLightTools::TraceTarget(World,Selected,FVector(0,166,320),FVector(0,0,-1),Target) ||
					!TSAVLightTools::Aim(Selected,Target,Message))
				{
					Fail(TEXT("Could not aim close-up"));
					FPlatformMisc::RequestExit(false);
					return false;
				}
				for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
				{
					It->PreviewEffects.Reset();
					FDMXNormalizedAttributeValueMap Values;
					Values.Map.Add(FDMXAttributeName(TEXT("Dimmer")),(*It==Selected)?1.f:0.f);
					Values.Map.Add(FDMXAttributeName(TEXT("Focus")),1.f);
					Values.Map.Add(FDMXAttributeName(TEXT("Zoom")),.47f);
					It->ApplyAttributeValues(Values,true);
				}
				TArray<UUserWidget*> Main;
				UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Main,UTSAVMainWidget::StaticClass(),true);
				if (Main.Num()) CastChecked<UTSAVMainWidget>(Main[0])->CaptureShowLook(false);
				Panel->Select(Selected);
				Player->ViewFrom(Target+FVector(-135,-76,325),Target);
			}
			else { FPlatformMisc::RequestExit(false); return false; }
			++Step;
			return true;
		}));
	});
}

// Exercise the real screen-space projection, drag threshold, live feedback,
// cancellation and grouped panel action using an unattended viewport.
struct FTSAVBoxQA
{
	static bool Tick(int32 Step,ATSAVPlayerController* PC)
	{
		UWorld* World=PC->GetWorld();
		auto* Selection=PC->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
		auto File=[](const TCHAR* Name){return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/Name);};
		auto Fail=[](const TCHAR* Reason)
		{
			UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_BOX_FAIL %s"),Reason);
			FPlatformMisc::RequestExit(false);
			return false;
		};
		if(Step==0)
		{
			FTSAVEventOptions Opt;Opt.bAudio=Opt.bVideo=false;Opt.Guests=80;
			FTSAVEventLayout Layout;FString Message;
			if(!FTSAVEventBuilder::Build(World,Opt,Layout,Message))return Fail(TEXT("Build"));
			Selection->ClearSelection();
			PC->ViewFrom(FVector(-1740,0,375),FVector(0,0,337));
		}
		// Exercise lens changes in this real viewport before testing projected selection.
		if (Step==4 || Step==9)
		{
			auto* Pawn=CastChecked<ATSAVEditPawn>(PC->GetPawn());
			const auto* Lens=Pawn->GetCameraComponent();
			const FVector Center(0,0,337);
			FVector2D Axis, Edge;
			if (!PC->ProjectWorldLocationToScreen(Center,Axis) ||
				!PC->ProjectWorldLocationToScreen(Center+FVector(0,250,0),Edge)) return Fail(TEXT("Lens projection"));
			static FVector2D InitialAxis;
			static double InitialWidth;
			if (Step==4)
			{
				InitialAxis=Axis;
				InitialWidth=Edge.X-Axis.X;
				const float Before=Lens->FieldOfView;
				PC->ZoomLens(2.f);
				PC->UpdateLens(1.f/60.f);
				if (!(PC->TargetLensFov<Lens->FieldOfView && Lens->FieldOfView<Before))
					return Fail(TEXT("Lens smoothing"));
				PC->ZoomLens(2.f);
				PC->UpdateLens(1.f);
			}
			else
			{
				const FVector Eye(-1740,0,375);
				if (!Axis.Equals(InitialAxis,.1) || Edge.X-Axis.X<InitialWidth*1.1 ||
					!Pawn->GetActorLocation().Equals(Eye,.01) ||
					!FMath::IsNearlyEqual(PC->FocusDistance,FVector::Dist(Eye,Center),.01))
					return Fail(TEXT("Zoom displaced the eye or pivot"));
				PC->ZoomLens(-4.f);
				PC->UpdateLens(1.f);
				if (!FMath::IsNearlyEqual(Lens->FieldOfView,PC->DefaultLensFov,.001f))
					return Fail(TEXT("Lens reversal"));
				PC->ZoomLens(200.f);
				PC->UpdateLens(1.f);
				if (Lens->FieldOfView!=5.f) return Fail(TEXT("Telephoto limit"));
				PC->ZoomLens(-200.f);
				PC->UpdateLens(1.f);
				if (Lens->FieldOfView!=120.f) return Fail(TEXT("Wide limit"));
				PC->ResetLens();
				if (Lens->FieldOfView!=PC->DefaultLensFov || !Pawn->GetActorLocation().Equals(Eye,.01))
					return Fail(TEXT("Reset lens"));
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_POV_ZOOM_PASS projected=1 eye=1 center=1 pivot=1 limits=1 reset=1"));
			}
		}
		if(Step>=22 && Step<38)
		{
			FVector2D TopLeft(1.e8,1.e8),BottomRight(-1.e8,-1.e8);
			for(TActorIterator<ATSAVDMXFixture> Light(World);Light;++Light)
			{
				FVector2D P;
				if(!PC->ProjectWorldLocationToScreen(Light->GetActorLocation(),P))return Fail(TEXT("Light projection"));
				TopLeft.X=FMath::Min(TopLeft.X,P.X-32.);TopLeft.Y=FMath::Min(TopLeft.Y,P.Y-35.);
				BottomRight.X=FMath::Max(BottomRight.X,P.X+32.);BottomRight.Y=FMath::Max(BottomRight.Y,P.Y+55.);
			}
			PC->StartLightBox(BottomRight,false,false);
			PC->UpdateLightBox(TopLeft);
			if(!PC->BoxOverlay)return Fail(TEXT("Marquee threshold"));
			PC->bBoxPending=false; // no physical button is down in the automation
			if(Step==32) FScreenshotRequest::RequestScreenshot(File(TEXT("BoxSelect.png")),true,false);
		}
		if(Step==38)
		{
			const FVector2D A=PC->BoxStart, B=PC->BoxEnd;
			PC->bBoxPending=true;
			PC->EndLightBox(true);
			if(Selection->NumSelected())return Fail(TEXT("Cancelled box committed"));
			PC->StartLightBox(A,false,false);
			PC->UpdateLightBox(B);
			PC->EndLightBox(false);
			if(Selection->NumSelected()<4)return Fail(TEXT("Expected at least four projected lights"));
			const auto Chosen=Selection->GetSelectedActors();
			for(auto* Selected:Chosen) if(!Selected->IsA<ATSAVDMXFixture>())return Fail(TEXT("Non-light selected"));
			auto* Locked=Chosen[0]->FindComponentByClass<UTSAVSceneObjectComponent>();
			Locked->bLocked=true;
			Chosen[1]->SetActorHiddenInGame(true);
			const auto Filtered=UTSAVSelectionSubsystem::LightsInBox(PC,A,B);
			Chosen[1]->SetActorHiddenInGame(false);
			Locked->bLocked=false;
			if (Filtered.Num()!=Chosen.Num()-2 || Filtered.Contains(Chosen[1]) || Filtered.Contains(Chosen[0]))
				return Fail(TEXT("Hidden or locked light in marquee"));
		}
		if(Step==42)
		{
			auto* Panel=PC->GetLightPanel();
			if(!Panel || !Panel->IsOpen())return Fail(TEXT("Missing group inspector"));
			Panel->BeginReviewAim(true);
			if (!Panel->ActiveAimLight()) return Fail(TEXT("Missing step highlight"));
		}
		if(Step==46)
		{
			if(!PC->AimOverlay || !PC->GetLightPanel()->ActiveAimLight())return Fail(TEXT("Missing step progress"));
			FScreenshotRequest::RequestScreenshot(File(TEXT("StepAim.png")),true,false);
		}
		if(Step==48) PC->GetLightPanel()->CancelAim();
		if(Step>=50 && Step<=54)
		{
			// No physical pointer is held in offscreen tests. Render the same line guides and abandon the gesture.
			auto* Panel=PC->GetLightPanel();
			Panel->BeginReviewAim(false,true);
			Panel->AimAtCursor(FVector(0,-400,330),FVector::DownVector,true);
			if(!Panel->UpdateAimLine(FVector(0,400,330),FVector::DownVector,false))
				return Fail(TEXT("Cross-shoot preview"));
			Panel->DrawAimPreview();
			Panel->CancelAim();
			if(Step==53) FScreenshotRequest::RequestScreenshot(File(TEXT("LineAim.png")),true,false);
		}
		if(Step==55) PC->GetLightPanel()->Select(Selection->GetPrimarySelection());
		if(Step==58)
		{
			auto* Panel=PC->GetLightPanel();
			if(!Panel||!Panel->IsOpen())return Fail(TEXT("Light panel did not follow selection"));
			auto* Bench=PC->MainWidget->GetWorkbench();
			if(Bench && !Bench->Capture(File(TEXT("AimGroup.png"))))return Fail(TEXT("Inspector capture"));
			Panel->BeginReviewAim();
			Panel->AimAtCursor(FVector(0,80,325),FVector(0,0,-1));
			FVector Target;
			if(!TSAVLightTools::TraceTarget(World,Selection->GetPrimarySelection(),FVector(0,80,325),FVector(0,0,-1),Target))
				return Fail(TEXT("Trace"));
			for(auto* Selected:Selection->GetSelectedActors())
			{
				auto* Beam=CastChecked<ATSAVDMXFixture>(Selected)->GetBeamLightComponent();
				if(FVector::DotProduct((Target-Beam->GetComponentLocation()).GetSafeNormal(),Beam->GetForwardVector())<.99999)
					return Fail(TEXT("Selected light missed shared target"));
			}
		}
		if(Step==62)
		{
			const FLinearColor Blue(.035f,.42f,.95f);
			auto* Panel=PC->GetLightPanel();
			Panel->ApplyQuickLook(CastChecked<ATSAVDMXFixture>(Selection->GetPrimarySelection()),{},&Blue);
			for(auto* Selected:Selection->GetSelectedActors())
				if(!FMath::IsNearlyEqual(CastChecked<ATSAVDMXFixture>(Selected)->GetPreviewChannel(TEXT("Blue")),Blue.B))
					return Fail(TEXT("Group swatch"));
			Panel->PreviewChase();
		}
		if(Step==67)
		{
			// The inspector has now laid out the effect controls. Show the six
			// lanes, tempo and chase direction together in the guide.
			for(auto Node=PC->GetLightPanel()->GetCachedWidget();Node.IsValid();Node=Node->GetParentWidget())
				if(Node->GetType()==TEXT("SScrollBox"))
				{
					auto Scroll=StaticCastSharedPtr<SScrollBox>(Node);
					Scroll->SetScrollOffset(FMath::Max(0.f,Scroll->GetScrollOffsetOfEnd()-80.f));
					break;
				}
		}
		if(Step==72)
		{
			auto* Bench=PC->MainWidget->GetWorkbench();
			if(Bench && !Bench->Capture(File(TEXT("GroupEffects.png"))))return Fail(TEXT("Group effects capture"));
		}
		if(Step==78)FScreenshotRequest::RequestScreenshot(File(TEXT("GroupLook.png")),true,false);
		if(Step==88)
		{
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BOX_PASS lights=%d reverse=1 cancel=1 sharedTarget=1"),Selection->NumSelected());
			FPlatformMisc::RequestExit(false);
			return false;
		}
		return true;
	}
};
namespace TSAVLightValidation
{
	static FDelayedAutoRegisterHelper BoxReview(EDelayedRegisterRunPhase::EndOfEngineInit,[]()
	{
		if(GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVBoxQA")))return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step=0](float) mutable
		{
			auto* World=Ready();
			if(!World || FScreenshotRequest::IsScreenshotRequested())return true;
			return FTSAVBoxQA::Tick(Step++,CastChecked<ATSAVPlayerController>(World->GetFirstPlayerController()));
		}),.01f);
	});
}
#endif
