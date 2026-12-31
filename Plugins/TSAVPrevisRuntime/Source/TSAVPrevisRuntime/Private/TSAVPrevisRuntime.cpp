// Copyright TSAV. All Rights Reserved.

#include "TSAVPrevisRuntime.h"
#include "Scene/TSAVPreviewExposure.h"

#include "Engine/GameInstance.h"
#include "Engine/AssetManagerSettings.h"
#include "Interfaces/IPluginManager.h"
#include "Engine/Engine.h"
#include "Engine/PointLight.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "CineCameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/CoreDelegates.h"
#include "Containers/Ticker.h"
#include "Project/TSAVProjectSubsystem.h"
#include "TSAVOutputPolicy.h"
#include "Timeline/TSAVTimeline.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVLEDWallConfiguratorWidget.h"
#include "UI/TSAVMainWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Video/TSAVCameraActor.h"

#define LOCTEXT_NAMESPACE "FTSAVPrevisRuntimeModule"

DEFINE_LOG_CATEGORY(LogTSAVPrevisRuntime);

#if !UE_BUILD_SHIPPING
namespace TSAVPhase2Validation::Private
{
	AActor* FindById(UWorld* World, const FGuid& ObjectId)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const UTSAVSceneObjectComponent* SceneObject = It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (SceneObject && SceneObject->ObjectId == ObjectId)
			{
				return *It;
			}
		}
		return nullptr;
	}

	void Validate(UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		UTSAVCommandSubsystem* Commands = GameInstance ? GameInstance->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
		UTSAVProjectSubsystem* Project = GameInstance ? GameInstance->GetSubsystem<UTSAVProjectSubsystem>() : nullptr;
		auto Require = [](const bool bCondition, const TCHAR* Message)
		{
			if (!bCondition)
			{
				UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("CODEX_TSAV_PHASE2_VALIDATION_FAILURE: %s"), Message);
			}
			return bCondition;
		};

		if (!Require(World && Commands && Project, TEXT("Runtime subsystems unavailable")))
		{
			return;
		}

		Project->NewProject(TEXT("Phase 2 Validation"));
		AActor* Actor = Commands->SpawnSceneObject(World, FTransform(FRotator::ZeroRotator, FVector(10.0f, 20.0f, 30.0f)), FText::FromString(TEXT("Validation Cube")));
		UTSAVSceneObjectComponent* SceneObject = Actor ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		if (!Require(SceneObject != nullptr, TEXT("Spawn command failed"))) { return; }
		const FGuid ObjectId = SceneObject->ObjectId;

		Commands->Undo();
		if (!Require(FindById(World, ObjectId) == nullptr, TEXT("Spawn undo failed"))) { return; }
		Commands->Redo();
		Actor = FindById(World, ObjectId);
		if (!Require(Actor != nullptr, TEXT("Spawn redo failed"))) { return; }

		const FTransform StartTransform = Actor->GetActorTransform();
		FTransform MovedTransform = StartTransform;
		MovedTransform.SetLocation(FVector(410.0f, -220.0f, 130.0f));
		MovedTransform.SetRotation(FRotator(15.0f, 35.0f, 5.0f).Quaternion());
		MovedTransform.SetScale3D(FVector(1.5f, 0.8f, 2.0f));
		Commands->SetActorTransform(Actor, MovedTransform, FText::FromString(TEXT("Validation Transform")));
		Commands->Undo();
		if (!Require(Actor->GetActorTransform().Equals(StartTransform), TEXT("Transform undo failed"))) { return; }
		Commands->Redo();
		if (!Require(Actor->GetActorTransform().Equals(MovedTransform), TEXT("Transform redo failed"))) { return; }

		Commands->SetDisplayName(Actor, FText::FromString(TEXT("Renamed Validation Cube")));
		Commands->Undo();
		if (!Require(Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString() == TEXT("Validation Cube"), TEXT("Property undo failed"))) { return; }
		Commands->Redo();

		AActor* Duplicate = Commands->DuplicateActor(Actor);
		UTSAVSceneObjectComponent* DuplicateObject = Duplicate ? Duplicate->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		if (!Require(DuplicateObject && DuplicateObject->ObjectId != ObjectId, TEXT("Duplicate command failed"))) { return; }
		const FGuid DuplicateId = DuplicateObject->ObjectId;
		Commands->Undo();
		if (!Require(FindById(World, DuplicateId) == nullptr, TEXT("Duplicate undo failed"))) { return; }
		Commands->Redo();
		Duplicate = FindById(World, DuplicateId);
		Commands->DeleteActor(Duplicate);
		if (!Require(FindById(World, DuplicateId) == nullptr, TEXT("Delete command failed"))) { return; }
		Commands->Undo();
		if (!Require(FindById(World, DuplicateId) != nullptr, TEXT("Delete undo failed"))) { return; }
		Commands->Undo();
		if (!Require(!FindById(World, DuplicateId), TEXT("Undo spawn after undo delete left a disconnected copy"))) { return; }
		Commands->Redo();
		Commands->Redo();
		if (!Require(!FindById(World, DuplicateId), TEXT("Redo delete did not locate the replacement object"))) { return; }
		Commands->Undo();
		if (!Require(FindById(World, DuplicateId) != nullptr, TEXT("Repeated undo did not restore the object"))) { return; }

		// Exercise the same named-save path used in the browser, isolated from existing events.
		{
			const FString Name = TEXT("QA ") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			const FString File = FPaths::Combine(UTSAVProjectSubsystem::GetProjectsDirectory(), Name + TEXT(".tsav"));
			const FString Backup = File + TEXT(".bak");
			IFileManager& Files = IFileManager::Get();
			if (!Require(!Files.FileExists(*File) && !Files.FileExists(*Backup), TEXT("Expected a unique test path"))) return;
			ON_SCOPE_EXIT { Files.Delete(*File); Files.Delete(*Backup); };
			if (!Require(!Project->SaveNamedProject(TEXT("../unsafe")) && !Project->SaveNamedProject(TEXT("CON"))
				&& Project->SaveNamedProject(Name) && !Project->IsDirty() && Project->GetProjectName() == Name,
				TEXT("Named project save or name validation failed"))) return;
			const FGuid DocumentId = Project->GetProjectId();
			{
				auto* Time=World->GetSubsystem<UTSAVTimeline>();
				FTSAVTimelineCue TestCue;
				TestCue.Type=ETSAVCueType::Midi;
				TestCue.Action=TEXT("Note");
				TestCue.Name=TEXT("Draft only");
				TestCue.Seconds=7.;
				Project->Venue.Blocks.Emplace(2,101,120);
				Commands->SetDisplayName(Actor,FText::FromString(TEXT("Draft truss")));
				if(!Require(Time && Time->SaveCue(TestCue) && Project->Checkpoint() && Project->IsDirty() &&
					Project->GetProjectId()==DocumentId && !Files.FileExists(*Backup),TEXT("Checkpoint changed the original")))return;
				const FString Draft=Project->DraftPath();
				ON_SCOPE_EXIT { Files.Delete(*Draft); };
				// Reject a readable outer document with damaged nested data.
				// Check actor identity, the unsaved edit and the recovery checkpoint.
				{
					const FString Broken=File+TEXT(".bad.tsav");
					ON_SCOPE_EXIT { Files.Delete(*Broken); };
					const auto Session=Project->PlanSession;
					FString Source, Serialized;
					TSharedPtr<FJsonObject> Body;
					if (!Require(FFileHelper::LoadFileToString(Source,*File) &&
						FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Source),Body) && Body.IsValid(),
						TEXT("Read show for damaged document check"))) return;
					Body->SetStringField(TEXT("showPlan"),TEXT("{"));
					if (!Require(FJsonSerializer::Serialize(Body.ToSharedRef(),TJsonWriterFactory<>::Create(&Serialized)) &&
						FFileHelper::SaveStringToFile(Serialized,*Broken) && !Project->LoadProject(Broken) &&
						Project->GetLoadProblem().Contains(TEXT("showPlan")) && Project->PlanSession==Session &&
						Project->GetProjectId()==DocumentId && Project->IsDirty() && Project->DraftPath()==Draft &&
						Files.FileExists(*Draft) && FindById(World,ObjectId)==Actor && Time->GetCues().Num()==1 &&
						Project->Venue.Blocks.Num()==1,TEXT("A failed load changed the active project"))) return;
					UE_LOG(LogTemp,Display,TEXT("TSAV_PROJECT_REJECT_PRESERVED_PASS"));
				}
				auto* Policy=UTSAVOutputPolicy::Find(World);
				if(!Require(Policy && Project->OpenDraft(Draft) && Policy->All() && Project->GetCurrentProjectPath().IsEmpty() &&
					Project->IsDirty() && Project->GetProjectId()!=DocumentId && Project->Venue.Blocks.Num()==1 &&
					Time->GetCues().Num()==1 && !Time->Armed(false) && !Time->Armed(true),TEXT("Private draft recovery")))return;
				Actor=FindById(World,ObjectId);
				if(!Require(Actor && Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString()==TEXT("Draft truss")
					&& Project->LoadProject(File) && Time->GetCues().IsEmpty() && Project->Venue.Blocks.IsEmpty(),TEXT("Draft changed saved project")))return;
				Actor=FindById(World,ObjectId);
				UE_LOG(LogTemp,Display,TEXT("TSAV_CHECKPOINT_PASS"));
			}
			Commands->SetDisplayName(Actor, FText::FromString(TEXT("Second save")));
			if (!Require(Project->IsDirty() && Project->SaveProject() && Files.FileExists(*Backup), TEXT("Previous version missing"))) return;
			if (!Require(Project->RecoverProject(File) && Project->IsDirty() && Project->GetCurrentProjectPath().IsEmpty()
				&& Project->GetProjectId() != DocumentId && Files.FileExists(*File), TEXT("Previous save did not open as a separate copy"))) return;
			Actor = FindById(World, ObjectId);
			if (!Require(Actor && Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString() == TEXT("Renamed Validation Cube"),
				TEXT("Backup did not contain first save"))) return;
			if (!Require(Project->LoadProject(File) && !Project->IsDirty() && Project->GetProjectId() == DocumentId, TEXT("Reopen after recovery failed"))) return;
			Actor = FindById(World, ObjectId);
			if (!Require(Actor && Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString() == TEXT("Second save"),
				TEXT("Recovery changed the original"))) return;
			Commands->SetDisplayName(Actor, FText::FromString(TEXT("Renamed Validation Cube")));
			Project->SetProjectName(TEXT("Phase 2 Validation"));
			UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("CODEX_TSAV_PROJECT_RECOVERY_SUCCESS"));
		}

		AActor* LEDWall = Commands->SpawnActorClass(
			World,
			ATSAVLEDWall::StaticClass(),
			FTransform(FRotator::ZeroRotator, FVector(700.0f, 0.0f, 200.0f)),
			FText::FromString(TEXT("Validation LED Wall")),
			ETSAVObjectType::LED);
		UTSAVSceneObjectComponent* LEDWallObject = LEDWall ? LEDWall->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		if (!Require(LEDWallObject && LEDWallObject->ObjectType == ETSAVObjectType::LED, TEXT("Generic LED wall spawn failed"))) { return; }
		const FGuid LEDWallId = LEDWallObject->ObjectId;

		AActor* PointLight = Commands->SpawnActorClass(
			World,
			APointLight::StaticClass(),
			FTransform(FRotator::ZeroRotator, FVector(300.0f, 200.0f, 400.0f)),
			FText::FromString(TEXT("Validation Point Light")),
			ETSAVObjectType::Fixture);
		UTSAVSceneObjectComponent* LightObject = PointLight ? PointLight->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		if (!Require(LightObject && LightObject->ObjectType == ETSAVObjectType::Fixture, TEXT("Generic light spawn failed"))) { return; }
		const FGuid LightId = LightObject->ObjectId;
		Commands->Undo();
		if (!Require(FindById(World, LightId) == nullptr, TEXT("Generic actor undo failed"))) { return; }
		Commands->Redo();
		if (!Require(FindById(World, LightId) != nullptr, TEXT("Generic actor redo failed"))) { return; }

		ATSAVCameraActor* CameraOne = Cast<ATSAVCameraActor>(Commands->SpawnActorClass(
			World, ATSAVCameraActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.0f, -300.0f, 200.0f)),
			FText::FromString(TEXT("CAM 1")), ETSAVObjectType::Camera));
		ATSAVCameraActor* CameraTwo = Cast<ATSAVCameraActor>(Commands->SpawnActorClass(
			World, ATSAVCameraActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.0f, 300.0f, 200.0f)),
			FText::FromString(TEXT("CAM 2")), ETSAVObjectType::Camera));
		if (!Require(CameraOne && CameraTwo, TEXT("Production camera spawn failed"))) { return; }
		const FString CameraTwoBefore = CameraTwo->CaptureTSAVState();
		CameraTwo->CameraLabel = FText::FromString(TEXT("CAM 2"));
		CameraTwo->SetPTZ(true);
		CameraTwo->SetLens(42.f,2.8f,1200.f);
		if (!Require(CameraTwo->IsPTZ() && FMath::IsNearlyEqual(CameraTwo->ZoomNormalized,.5f) &&
			FMath::IsNearlyEqual(CameraTwo->FocalLengthMm,42.f), TEXT("PTZ framing lost the startup focal length"))) return;
		CameraTwo->ApplyPTZ(25.0f, 10.0f, 0.45f, false);
		CameraTwo->ApplyImageControls(4.0f, 2500.0f, 6.0f, false);
		const USceneCaptureComponent2D* CameraTwoCapture = CameraTwo->GetSceneCaptureComponent();
		const float ExpectedCameraExposureBias = TSAVPreview::StageExposureEV + 2.0f * FMath::Log2(2.8f / 4.0f) + (6.0f / 6.0206f);
		if (!Require(CameraTwoCapture && CameraTwoCapture->PostProcessSettings.bOverride_DepthOfFieldFocalDistance &&
			CameraTwoCapture->PostProcessSettings.bOverride_DepthOfFieldFstop &&
			CameraTwoCapture->PostProcessSettings.bOverride_AutoExposureBias &&
			FMath::IsNearlyEqual(CameraTwoCapture->PostProcessSettings.DepthOfFieldFocalDistance, 2500.0f) &&
			FMath::IsNearlyEqual(CameraTwoCapture->PostProcessSettings.DepthOfFieldFstop, 4.0f) &&
			FMath::IsNearlyEqual(CameraTwoCapture->PostProcessSettings.AutoExposureBias, ExpectedCameraExposureBias),
			TEXT("Camera feed scene capture did not receive iris, focus, and gain settings"))) { return; }
		Commands->CommitAppliedActorState(CameraTwo, CameraTwoBefore, FText::FromString(TEXT("Configure Validation Camera")));
		auto CheckPTZ=[](ATSAVCameraActor* Camera)
		{
			const auto* Output=Camera->GetSceneCaptureComponent();
			const auto* Lens=Camera->GetCineCameraComponent();
			const FVector Aim=FRotator(10,25,0).Vector();
			if (!Camera->IsPTZ() || !Output || !Lens || !FMath::IsNearlyEqual(Camera->FocalLengthMm,38.2f,.001f)
				|| !Output->GetForwardVector().Equals(Aim,.0001)
				|| !Output->GetComponentLocation().Equals(Camera->GetActorLocation()+Aim*14.,.001)
				|| !Lens->GetComponentLocation().Equals(Output->GetComponentLocation(),.001)
				|| !Lens->GetForwardVector().Equals(Aim,.0001)) return false;
			TInlineComponentArray<UStaticMeshComponent*> Parts(Camera);
			FBox Bounds(ForceInit);
			for (const auto* Part:Parts) if (Part->IsVisible()) Bounds+=Part->GetBounds().GetBox();
			return Bounds.IsValid && FMath::Abs(Bounds.Min.Z-Camera->GetActorLocation().Z+20.)<.05 &&
				Bounds.GetSize().Y<38.;
		};
		if (!Require(Commands->Undo() && !CameraTwo->IsPTZ() &&
			CameraTwo->GetSceneCaptureComponent()->GetRelativeLocation().Equals(FVector(50,0,0)) &&
			Commands->Redo() && CheckPTZ(CameraTwo) && !CameraOne->IsPTZ(), TEXT("PTZ optics, base clearance or undo/redo failed"))) return;
		const FGuid CameraOneObjectId = CameraOne->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId;
		const FGuid CameraTwoObjectId = CameraTwo->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId;

		ATSAVVideoSwitcher* Switcher = Cast<ATSAVVideoSwitcher>(Commands->SpawnActorClass(
			World, ATSAVVideoSwitcher::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(200.0f, 0.0f, 100.0f)),
			FText::FromString(TEXT("Validation Switcher")), ETSAVObjectType::Video));
		if (!Require(Switcher != nullptr, TEXT("Video switcher spawn failed"))) { return; }
		const FGuid NormalizedNDIInputId = Switcher->AddStreamInput(FText::FromString(TEXT("NDI Validation")), TEXT("TSAV Validation Sender"));
		const FTSAVVideoInput* NormalizedNDIInput = Switcher->Inputs.FindByPredicate([NormalizedNDIInputId](const FTSAVVideoInput& Input)
		{
			return Input.InputId == NormalizedNDIInputId;
		});
		if (!Require(NormalizedNDIInput && NormalizedNDIInput->StreamUrl == TEXT("ndi://TSAV Validation Sender"),
			TEXT("Bare NDI source name normalization failed"))) { return; }
		Switcher->RemoveInput(NormalizedNDIInputId);
		Switcher->DiscoverSources();
		const FTSAVVideoInput* CameraOneInput = Switcher->Inputs.FindByPredicate([CameraOne](const FTSAVVideoInput& Input) { return Input.ProviderId == CameraOne->CameraId; });
		const FTSAVVideoInput* CameraTwoInput = Switcher->Inputs.FindByPredicate([CameraTwo](const FTSAVVideoInput& Input) { return Input.ProviderId == CameraTwo->CameraId; });
		if (!Require(CameraOneInput && CameraTwoInput, TEXT("Camera feed discovery failed"))) { return; }
		const FGuid CameraOneInputId = CameraOneInput->InputId;
		const FGuid CameraTwoInputId = CameraTwoInput->InputId;
		Switcher->SetBusInput(TEXT("Preview"), CameraOneInputId);
		Switcher->SetBusInput(TEXT("Program"), CameraTwoInputId);
		if (!Require(Switcher->GetOutputTexture(TEXT("Program")) == CameraTwo->GetTSAVVideoTexture(), TEXT("Switcher camera route failed"))) { return; }
		ATSAVLEDWall* RoutedWall = Cast<ATSAVLEDWall>(LEDWall);
		const FString WallBefore = RoutedWall->CaptureTSAVState();
		RoutedWall->Columns = 5;
		RoutedWall->Rows = 3;
		RoutedWall->PanelResolutionX = 160;
		RoutedWall->PanelResolutionY = 120;
		RoutedWall->ColumnSeamAnglesDegrees = { 0.0f, 15.0f, 15.0f, 0.0f };
		RoutedWall->RowSeamAnglesDegrees = { 0.0f, -5.0f };
		RoutedWall->ColumnInternalCurveEnabled = { false, false, true, false, false };
		RoutedWall->ColumnInternalCurveAngleADegrees = { 0.0f, 0.0f, 30.0f, 0.0f, 0.0f };
		RoutedWall->ColumnInternalCurveAngleBDegrees = { 0.0f, 0.0f, 30.0f, 0.0f, 0.0f };
		RoutedWall->SubpixelLayout = ETSAVLEDSubpixelLayout::RoundLinear;
		RoutedWall->SubpixelStrength = 0.85f;
		RoutedWall->PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square, RoutedWall->Columns * RoutedWall->Rows);
		RoutedWall->PanelEdgeStyles[0] = ETSAVLEDPanelEdgeStyle::DiagonalTopLeft;
		RoutedWall->RebuildPanelLayout();
		Commands->CommitAppliedActorState(RoutedWall, WallBefore, FText::FromString(TEXT("Configure Validation LED Wall")));
		if (!Require(RoutedWall->GetWallResolutionPixels() == FIntPoint(800, 360), TEXT("Runtime LED configurator failed"))) { return; }
		APlayerController* ValidationController = World->GetFirstPlayerController();
		UTSAVLEDWallConfiguratorWidget* FullscreenConfigurator = ValidationController
			? CreateWidget<UTSAVLEDWallConfiguratorWidget>(ValidationController) : nullptr;
		if (!Require(FullscreenConfigurator != nullptr, TEXT("Full-screen LED configurator could not be created"))) { return; }
		FullscreenConfigurator->OpenForWall(RoutedWall);
		FullscreenConfigurator->AddToViewport(100);
		FullscreenConfigurator->OpenForWall(RoutedWall);
		if (!Require(FullscreenConfigurator->GetConfiguredWall() == RoutedWall && FullscreenConfigurator->GetPanelCellCount() == 15,
			TEXT("Full-screen LED configurator did not load the complete cabinet grid"))) { return; }
		if (!Require(FullscreenConfigurator->GetPanelDefinitionCount() > 0,
			TEXT("Cooked LED cabinet definition library is unavailable in the full-screen configurator"))) { return; }
		if (!Require(FullscreenConfigurator->ValidateDraftWorkflow(), TEXT("LED wall draft workflow failed"))) return;
		FullscreenConfigurator->CloseConfigurator();
		if (!Require(LoadObject<UMaterialInterface>(nullptr, TEXT("/TSAVLEDTools/Materials/M_TSAV_LEDCanvasVideo.M_TSAV_LEDCanvasVideo")) != nullptr,
			TEXT("Packaged LED video material missing"))) { return; }
		if (!Require(LoadObject<UTexture>(nullptr, TEXT("/TSAVLEDTools/Subpixels/T_TSAV_Subpixel_RectangleRGB.T_TSAV_Subpixel_RectangleRGB")) != nullptr,
			TEXT("Packaged LED subpixel texture missing"))) { return; }
		if (!Require(LoadObject<UTexture>(nullptr, TEXT("/TSAVLEDTools/Subpixels/T_TSAV_Subpixel_RoundLinear.T_TSAV_Subpixel_RoundLinear")) != nullptr,
			TEXT("Packaged Round Linear subpixel texture missing"))) { return; }
		RoutedWall->SetVideoRoute(Switcher, TEXT("Program"));
		if (!Require(RoutedWall->GetDisplayedVideoTexture() == CameraTwo->GetTSAVVideoTexture(), TEXT("LED shader did not bind routed camera texture"))) { return; }
		const FString SwitcherBeforeCut = Switcher->CaptureTSAVState();
		Switcher->Cut();
		Commands->CommitAppliedActorState(Switcher, SwitcherBeforeCut, FText::FromString(TEXT("Validation Switcher Cut")));
		if (!Require(Switcher->GetBusInputId(TEXT("Program")) == CameraOneInputId, TEXT("Switcher cut failed"))) { return; }
		if (!Require(RoutedWall->GetDisplayedVideoTexture() == CameraOne->GetTSAVVideoTexture(), TEXT("LED texture did not follow Program cut"))) { return; }
		Commands->Undo();
		if (!Require(Switcher->GetBusInputId(TEXT("Program")) == CameraTwoInputId, TEXT("Switcher cut undo failed"))) { return; }
		Commands->Redo();
		const FGuid SwitcherObjectId = Switcher->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId;
		ATSAVCameraActor* CameraCopy = Cast<ATSAVCameraActor>(Commands->DuplicateActor(CameraOne));
		if (!Require(CameraCopy && CameraCopy->CameraId != CameraOne->CameraId, TEXT("Duplicate camera shared routing identity"))) return;
		const FGuid CopyId = CameraCopy->CameraId;
		auto HasCopy = [Switcher,CopyId]() {
			return Switcher->Inputs.ContainsByPredicate([CopyId](const FTSAVVideoInput& In){return In.ProviderId==CopyId;});
		};
		if (!Require(HasCopy() && RoutedWall->GetDisplayedVideoTexture()==CameraOne->GetTSAVVideoTexture(),
			TEXT("Adding a new camera failed discovery or interrupted Program"))) return;
		Commands->Undo();
		if (!Require(!HasCopy() && Commands->Redo() && HasCopy() && Commands->Undo() && !HasCopy(),
			TEXT("Undo or redo left an incorrect camera input"))) return;
		Commands->DeleteActor(CameraOne);
		Commands->Undo();
		CameraOne = Cast<ATSAVCameraActor>(FindById(World, CameraOneObjectId));
		if (!Require(CameraOne && Switcher->GetBusInputId(TEXT("Program")) == CameraOneInputId
			&& RoutedWall->GetDisplayedVideoTexture() == CameraOne->GetTSAVVideoTexture(), TEXT("Undo camera delete lost the routed Program output"))) return;

		// Leave nine cameras off bus. A working Program and Preview alone cannot
		// prove the camera picker, Multiview handoff and D-pad can reach them.
		for (int32 Number=3; Number<=12; ++Number)
		{
			if (!Require(Commands->SpawnActorClass(World, ATSAVCameraActor::StaticClass(),
				FTransform(FVector(0.,Number*100.,200.)),FText::FromString(FString::Printf(TEXT("CAM %d"),Number)),
				ETSAVObjectType::Camera)!=nullptr, TEXT("Camera bank creation failed"))) return;
		}
		TMap<FGuid,FGuid> CameraFeeds;
		TArray<FGuid> TileOrder;
		for (const auto& Input : Switcher->Inputs)
			if (Input.Kind==ETSAVVideoInputKind::CameraFeed)
			{
				CameraFeeds.Add(Input.InputId,Input.ProviderId);
				TileOrder.Insert(Input.InputId,0);
			}
		if (!Require(CameraFeeds.Num()==12 && Switcher->SetMultiviewOrder(TileOrder) &&
			Switcher->SetBusInput(TEXT("Aux 2"),TileOrder[0]),TEXT("Camera bank routing failed"))) return;
		const auto SavedBuses=Switcher->Buses;
		const FString ValidationPath = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("Phase2Validation.tsav")));
		if (!Require(Project->SaveProject(ValidationPath), TEXT(".tsav save failed"))) { return; }
		Actor->SetActorLocation(FVector(9999.0f));
		if (!Require(Project->LoadProject(ValidationPath), TEXT(".tsav load failed"))) { return; }
		Actor = FindById(World, ObjectId);
		SceneObject = Actor ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		if (!Require(Actor && SceneObject, TEXT("Persistent GUID restoration failed"))) { return; }
		if (!Require(Actor->GetActorTransform().Equals(MovedTransform), TEXT("Persistent transform restoration failed"))) { return; }
		if (!Require(SceneObject->DisplayName.ToString() == TEXT("Renamed Validation Cube"), TEXT("Persistent property restoration failed"))) { return; }
		if (!Require(FindById(World, DuplicateId) != nullptr, TEXT("Persistent duplicate restoration failed"))) { return; }
		if (!Require(Cast<ATSAVLEDWall>(FindById(World, LEDWallId)) != nullptr, TEXT("Persistent LED wall restoration failed"))) { return; }
		if (!Require(Cast<APointLight>(FindById(World, LightId)) != nullptr, TEXT("Persistent light restoration failed"))) { return; }
		CameraOne = Cast<ATSAVCameraActor>(FindById(World, CameraOneObjectId));
		CameraTwo = Cast<ATSAVCameraActor>(FindById(World, CameraTwoObjectId));
		Switcher = Cast<ATSAVVideoSwitcher>(FindById(World, SwitcherObjectId));
		RoutedWall = Cast<ATSAVLEDWall>(FindById(World, LEDWallId));
		if (!Require(CameraOne && CameraTwo && Switcher && RoutedWall, TEXT("Persistent video tool restoration failed"))) { return; }
		auto CheckFeeds=[&](){
			if (Switcher->MultiviewOrder!=TileOrder || Switcher->Buses.Num()!=SavedBuses.Num()) return false;
			for (const auto& Bus : SavedBuses)
				if (Switcher->GetBusInputId(Bus.Name)!=Bus.SelectedInputId) return false;
			TSet<FGuid> Connected;
			for (const auto& Input : Switcher->Inputs)
			{
				if (Input.Kind!=ETSAVVideoInputKind::CameraFeed) continue;
				const auto* Camera=Cast<ATSAVCameraActor>(Input.ProviderActor.Get());
				if (IsValid(Camera) && !Camera->IsActorBeingDestroyed() && Camera->CameraId==Input.ProviderId &&
					CameraFeeds.FindRef(Input.InputId)==Camera->CameraId) Connected.Add(Input.InputId);
			}
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CAMERA_REFERENCES connected=%d total=%d"),Connected.Num(),CameraFeeds.Num());
			return Connected.Num()==CameraFeeds.Num();
		};
		if (!Require(CheckFeeds(),TEXT("Camera control lost off-bus cameras on load"))) return;
		const FString SavedSwitcher=Switcher->CaptureTSAVState();
		if (!Require(Switcher->RestoreTSAVState(SavedSwitcher) && CheckFeeds(),
			TEXT("Camera control lost off-bus cameras restoring switcher state"))) return;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CAMERA_RESTORE_PASS cameras=12 routes=1 layout=1"));
		if (!Require(CheckPTZ(CameraTwo) && FMath::IsNearlyEqual(CameraTwo->ZoomNormalized, 0.45f) &&
			FMath::IsNearlyEqual(CameraTwo->Aperture, 4.0f) && FMath::IsNearlyEqual(CameraTwo->FocusDistanceCm, 2500.0f) &&
			FMath::IsNearlyEqual(CameraTwo->GainDb, 6.0f), TEXT("Persistent camera configuration failed"))) { return; }
		if (!Require(RoutedWall->bUseVideoSwitcher && RoutedWall->GetVideoSwitcher() == Switcher, TEXT("Persistent surface route failed"))) { return; }
		if (!Require(RoutedWall->Columns == 5 && RoutedWall->Rows == 3 && RoutedWall->ColumnInternalCurveEnabled.IsValidIndex(2) &&
			RoutedWall->ColumnInternalCurveEnabled[2] && RoutedWall->GetPanelEdgeStyle(0, 0) == ETSAVLEDPanelEdgeStyle::DiagonalTopLeft &&
			RoutedWall->SubpixelLayout == ETSAVLEDSubpixelLayout::RoundLinear && FMath::IsNearlyEqual(RoutedWall->SubpixelStrength, 0.85f),
			TEXT("Persistent LED configurator state failed"))) { return; }
		if (!Require(Switcher->GetOutputTexture(TEXT("Program")) == CameraOne->GetTSAVVideoTexture(), TEXT("Persistent switcher bus failed"))) { return; }
		if (!Require(RoutedWall->GetDisplayedVideoTexture() == CameraOne->GetTSAVVideoTexture(), TEXT("Persistent LED video texture binding failed"))) { return; }

		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("CODEX_TSAV_PHASE2_COMMAND_PERSISTENCE_SUCCESS path=%s"), *ValidationPath);
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("CODEX_TSAV_VIDEO_SWITCHER_CAMERA_VISCA_SUCCESS inputs=%d program=%s"),
			Switcher->Inputs.Num(), *Switcher->GetBusInputLabel(TEXT("Program")).ToString());
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("CODEX_TSAV_LED_RUNTIME_CONFIGURATOR_VIDEO_SUCCESS columns=%d rows=%d texture=%s"),
			RoutedWall->Columns, RoutedWall->Rows, *GetNameSafe(RoutedWall->GetDisplayedVideoTexture()));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("CODEX_TSAV_LED_FULLSCREEN_CONFIGURATOR_SUCCESS panels=%d presets=%d"),
			RoutedWall->Columns * RoutedWall->Rows, FullscreenConfigurator->GetPanelDefinitionCount());
		if(FApp::IsUnattended() && !GIsEditor)
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
			Require(Widgets.Num()==1 && CastChecked<UTSAVMainWidget>(Widgets[0])->ValidateWorkspace(),TEXT("Main workspace actions failed"));
		}
	}

	FAutoConsoleCommandWithWorld ValidationCommand(
		TEXT("tsav.ValidatePhase2"),
		TEXT("Validate Event Production Planner runtime commands, undo/redo, stable IDs, and .tsav persistence."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&Validate));

	bool DeferredValidateAndQuit(float DeltaSeconds)
	{
		if (!GEngine)
		{
			return true;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && World->IsGameWorld() && World->HasBegunPlay() && World->GetGameInstance())
			{
				Validate(World);
				FPlatformMisc::RequestExit(false);
				return false;
			}
		}
		return true;
	}

	void QueueValidationAndQuit()
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&DeferredValidateAndQuit), 0.1f);
	}

	FAutoConsoleCommand DeferredValidationCommand(
		TEXT("tsav.ValidatePhase2AndQuit"),
		TEXT("Run Phase 2 validation after the app world begins play, then exit."),
		FConsoleCommandDelegate::CreateStatic(&QueueValidationAndQuit));
}
#endif

void FTSAVPrevisRuntimeModule::StartupModule()
{
	// The editor configuration registers the optional GameFeatures asset type.
	// A standalone cook/runtime excludes that plugin, so its class cannot be scanned.
	// Adjust this process's settings before AssetManager initialization; never save config.
	const auto GameFeatures = IPluginManager::Get().FindPlugin(TEXT("GameFeatures"));
	if (!GameFeatures.IsValid() || !GameFeatures->IsEnabled())
	{
		GetMutableDefault<UAssetManagerSettings>()->PrimaryAssetTypesToScan.RemoveAll([](const FPrimaryAssetTypeInfo& Type) {
			return Type.PrimaryAssetType == FPrimaryAssetType(TEXT("GameFeatureData"))
				&& Type.GetAssetBaseClass().ToString() == TEXT("/Script/GameFeatures.GameFeatureData");
		});
	}
}

void FTSAVPrevisRuntimeModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FTSAVPrevisRuntimeModule, TSAVPrevisRuntime)
