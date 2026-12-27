// Copyright TSAV. All Rights Reserved.

#include "Interaction/TSAVPlayerController.h"
#include "UI/TSAVSeatingTool.h"

#include "TSAVPrevisRuntime.h"
#include "TSAVViewerPreferences.h"
#include "Cable/TSAVCableSubsystem.h"
#include "Components/LineBatchComponent.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/MeshComponent.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Interaction/TSAVEditPawn.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVModeSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVTransformGizmoActor.h"
#include "Stage/TSAVStage.h"
#include "Scene/TSAVEventBuilder.h"
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVLightPanel.h"
#include "Lighting/TSAVLightTools.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "UI/TSAVProjectBrowserWidget.h"
#include "Widgets/SWidget.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVPlayerController)

namespace TSAVNavigation
{
	// In Slate units. Keep the focused object clear of the inspector, object list and toolbars.
	const FMargin Chrome(250.0f, 90.0f, 300.0f, 40.0f);

	// The design camera uses horizontal perspective for every view, including Top.
	double HalfSpan(double Fov)
	{
		return FMath::Tan(FMath::DegreesToRadians(Fov * 0.5));
	}

	double FocalLengthPixels(const APawn* Pawn, const int32 ViewWidth)
	{
		const ATSAVEditPawn* Editor = Cast<ATSAVEditPawn>(Pawn);
		return FMath::Max(1, ViewWidth) * 0.5 / HalfSpan(Editor ? Editor->GetCameraComponent()->FieldOfView : 90.f);
	}

	// Preserve fine aiming with a long lens without accelerating wide-angle navigation.
	float LookScale(const APawn* Pawn)
	{
		const auto* Editor = Cast<ATSAVEditPawn>(Pawn);
		const auto& Settings = FTSAVViewerPreferences::Get();
		if (!Editor || Editor->GetCameraComponent()->FieldOfView >= Settings.Fov) return Settings.Mouse;
		return Settings.Mouse * float(HalfSpan(Editor->GetCameraComponent()->FieldOfView) / HalfSpan(Settings.Fov));
	}
}

/** Hit-test invisible, in viewport space. Conversion follows viewport DPI. */
class STSAVLightBox final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STSAVLightBox) {} SLATE_END_ARGS()
	void Construct(const FArguments&) {SetVisibility(EVisibility::HitTestInvisible);}
	FVector2D Start=FVector2D::ZeroVector, End=FVector2D::ZeroVector;
	FText Caption;
	virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(1,1);}
	virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&, FSlateWindowElementList& Out,
		int32 Layer,const FWidgetStyle&,bool) const override
	{
		const FVector2f Size(G.GetLocalSize());
		const FVector2f A=FVector2f(Start)*Size,B=FVector2f(End)*Size;
		const float X=FMath::Min(A.X,B.X),Y=FMath::Min(A.Y,B.Y);
		const float W=FMath::Max(2.f,FMath::Abs(A.X-B.X)), H=FMath::Max(2.f,FMath::Abs(A.Y-B.Y));
		const FLinearColor Accent(.09f,.92f,.75f,1.f);
		auto Rect=[&](float Left,float Top,float Width,float Height,FLinearColor Color)
		{
			FSlateDrawElement::MakeBox(Out, ++Layer, G.ToPaintGeometry(FVector2f(Width,Height),FSlateLayoutTransform(FVector2f(Left,Top))),
				FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Color);
		};
		Rect(X,Y,W,H,FLinearColor(.02f,.5f,.55f,.16f));
		Rect(X,Y,W,1.5f,Accent);Rect(X,Y+H-1.5f,W,1.5f,Accent);
		Rect(X,Y,1.5f,H,Accent);Rect(X+W-1.5f,Y,1.5f,H,Accent);
		const float L=FMath::Clamp(X,0.f,FMath::Max(Size.X-235.f,0.f)),T=Y>35.f?Y-32.f:Y+H+4.f;
		Rect(L,T,235,28,FLinearColor(.01f,.026f,.044f,.95f));
		FSlateDrawElement::MakeText(Out,++Layer,G.ToPaintGeometry(FVector2f(224,21),FSlateLayoutTransform(FVector2f(L+9,T+5))),
			Caption,FCoreStyle::GetDefaultFontStyle("Bold",11),ESlateDrawEffect::None,Accent);
		return Layer;
	}
};

ATSAVPlayerController::ATSAVPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void ATSAVPlayerController::BeginPlay()
{
	Super::BeginPlay();
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Runtime player controller started (local=%s, local player=%s)."),
		IsLocalController() ? TEXT("true") : TEXT("false"),
		GetLocalPlayer() ? TEXT("valid") : TEXT("null"));

	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);

	if (IsLocalController())
	{
		LightPanel = CreateWidget<UTSAVLightPanel>(this);
		if (LightPanel)
		{
			LightPanel->SetVisibility(ESlateVisibility::Collapsed);
			// The inspector window owns its presentation. Capture-only validation
			// can still exercise the panel in a viewport without opening a window.
			LightPanel->bDocked=!FParse::Param(FCommandLine::Get(),TEXT("TSAVLightScreens"));
			if(!LightPanel->bDocked) LightPanel->AddToViewport(110);
		}
		MainWidget = CreateWidget<UTSAVMainWidget>(this, UTSAVMainWidget::StaticClass());
		if (MainWidget)
		{
			MainWidget->AddToViewport(100);
			UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Main application widget created (in viewport=%s)."),
				MainWidget->IsInViewport() ? TEXT("true") : TEXT("false"));
		}
		else
		{
			UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Could not create the main application widget."));
		}
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UTSAVModeSubsystem* ModeSubsystem = GameInstance->GetSubsystem<UTSAVModeSubsystem>())
		{
			ModeSubsystem->OnModeChanged.AddUniqueDynamic(this, &ATSAVPlayerController::HandleModeChanged);
		}
	}

	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UTSAVSelectionSubsystem* SelectionSubsystem = LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>())
		{
			SelectionSubsystem->OnSelectionChanged.AddUniqueDynamic(this, &ATSAVPlayerController::HandleSelectionChanged);
		}
	}

	TransformGizmo = GetWorld()->SpawnActor<ATSAVTransformGizmoActor>();
	if (TransformGizmo)
	{
		TransformGizmo->SetOwner(this);
		TransformGizmo->SetTargetActor(nullptr);
	}

	ApplyViewerPreferences();
}

void ATSAVPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FTSAVSeatingTool::Close(this);
	EndBlocking(false);
	UpdateAimFeedback(nullptr);
	EndLightBox(true);
	if (LightPanel)
	{
		LightPanel->RemoveFromParent();
		LightPanel = nullptr;
	}
	if (MainWidget)
	{
		MainWidget->RemoveFromParent();
		MainWidget = nullptr;
	}

	EndGizmoDrag(true);
	if (TransformGizmo)
	{
		TransformGizmo->Destroy();
		TransformGizmo = nullptr;
	}

	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UTSAVSelectionSubsystem* SelectionSubsystem = LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>())
		{
			SelectionSubsystem->OnSelectionChanged.RemoveDynamic(this, &ATSAVPlayerController::HandleSelectionChanged);
		}
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UTSAVModeSubsystem* ModeSubsystem = GameInstance->GetSubsystem<UTSAVModeSubsystem>())
		{
			ModeSubsystem->OnModeChanged.RemoveDynamic(this, &ATSAVPlayerController::HandleModeChanged);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void ATSAVPlayerController::PlayerTick(const float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (IsBlocking())
	{
		UpdateBlocking(DeltaTime);
		return;
	}
	if (MainWidget && IsControlDown() && WasInputKeyJustPressed(EKeys::K) && CanUseShortcuts() &&
		!IsPresenting() && !bDraggingGizmo && !bBoxPending && NavigationDrag==ENavigationDrag::None)
	{
		MainWidget->LightingAction(ETSAVMenuAction::FindTool);
		return;
	}
	if (GetPawn() && GetViewTarget() == GetPawn())
	{
		if (IsControlDown() && (WasInputKeyJustPressed(EKeys::Zero) || WasInputKeyJustPressed(EKeys::NumPadZero))
			&& !bDraggingGizmo && !bBoxPending && NavigationDrag == ENavigationDrag::None && CanUseShortcuts())
			ResetLens();
		UpdateLens(DeltaTime);
	}
	UpdateNavigationDrag();
	const bool bRouting=IsRoutingCable();
	if (bBoxPending)
	{
		float X,Y;
		if (!IsInputKeyDown(EKeys::LeftMouseButton) || IsInputKeyDown(EKeys::RightMouseButton) || bRouting ||
			IsPresenting() || IsWalkthrough() || !CanUseShortcuts() || GetViewTarget()!=GetPawn())
			EndLightBox(true);
		else if (GetMousePosition(X,Y)) UpdateLightBox(FVector2D(X,Y));
	}
	if(bRouting && !IsPresenting() && !IsWalkthrough() && CanUseShortcuts())
	{
		auto* Cable=GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>();
		if(WasInputKeyJustPressed(EKeys::Enter)) Cable->Finish();
		else if(WasInputKeyJustPressed(EKeys::BackSpace)) Cable->Back();
		else if(CanNavigate() && !IsInputKeyDown(EKeys::RightMouseButton)) UpdateCablePointer(false);
	}
	const bool bInRoom=!BoxOverlay && !bRouting && !IsPresenting() && !IsWalkthrough() && GetViewTarget()==GetPawn();
	if (auto* Aim=GetAimPanel())
	{
		if (!bInRoom || (MainWidget && MainWidget->IsModalOpen()) ||
			(Aim->IsDrawingLine() && (!IsInputKeyDown(EKeys::LeftMouseButton) ||
			IsInputKeyDown(EKeys::RightMouseButton) || !CanUseShortcuts()))) Aim->CancelAim();
		else if (Aim->IsDrawingLine())
		{
			FVector Eye,Dir;
			if (IsCursorInViewport() && GetCursorRay(Eye,Dir)) Aim->UpdateAimLine(Eye,Dir,false);
		}
	}
	if (!bDraggingGizmo && TransformGizmo && GetLocalPlayer())
	{
		AActor* SelectedActor = GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->GetPrimarySelection();
		AActor* EditableActor = EditableSelection(SelectedActor);
		if (LightPanel && LightPanel->IsOpen())
		{
			LightPanel->Sync(EditableActor, IsPresenting() || IsWalkthrough() || (MainWidget && MainWidget->IsModalOpen()));
		}
		if(bRouting || BoxOverlay || GetAimPanel()) EditableActor=nullptr;
		if (TransformGizmo->GetTargetActor() != EditableActor)
		{
			TransformGizmo->SetTargetActor(EditableActor);
		}
	}
	auto* Aiming=bInRoom ? GetAimPanel() : nullptr;
	UpdateAimFeedback(Aiming);
	if(bInRoom && !Aiming) DrawSelectionGroup();
	if (bDraggingGizmo)
	{
		if (!IsInputKeyDown(EKeys::LeftMouseButton) || IsPresenting() || !CanUseShortcuts())
		{
			EndGizmoDrag(true);
		}
		else
		{
			UpdateGizmoDrag();
		}
	}
}

void ATSAVPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	CreateRuntimeInputAssets();

	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent))
	{
		EnhancedInputComponent->BindAction(MoveForwardAction, ETriggerEvent::Triggered, this, &ATSAVPlayerController::MoveForward);
		EnhancedInputComponent->BindAction(MoveRightAction, ETriggerEvent::Triggered, this, &ATSAVPlayerController::MoveRight);
		EnhancedInputComponent->BindAction(MoveUpAction, ETriggerEvent::Triggered, this, &ATSAVPlayerController::MoveUp);
		EnhancedInputComponent->BindAction(LookYawAction, ETriggerEvent::Triggered, this, &ATSAVPlayerController::LookYaw);
		EnhancedInputComponent->BindAction(LookPitchAction, ETriggerEvent::Triggered, this, &ATSAVPlayerController::LookPitch);
		EnhancedInputComponent->BindAction(AdjustSpeedAction, ETriggerEvent::Triggered, this, &ATSAVPlayerController::AdjustMoveSpeed);
		EnhancedInputComponent->BindAction(PanAction, ETriggerEvent::Started, this, &ATSAVPlayerController::BeginPan);
		EnhancedInputComponent->BindAction(FrameAction, ETriggerEvent::Started, this, &ATSAVPlayerController::FrameShortcut);
		EnhancedInputComponent->BindAction(HomeAction, ETriggerEvent::Started, this, &ATSAVPlayerController::HomeShortcut);
		EnhancedInputComponent->BindAction(SelectAction, ETriggerEvent::Started, this, &ATSAVPlayerController::SelectAtCursor);
		EnhancedInputComponent->BindAction(SelectAction, ETriggerEvent::Completed, this, &ATSAVPlayerController::EndPrimaryInteraction);
		EnhancedInputComponent->BindAction(ReturnToEditAction, ETriggerEvent::Started, this, &ATSAVPlayerController::ReturnToEditMode);
		EnhancedInputComponent->BindAction(TranslateModeAction, ETriggerEvent::Started, this, &ATSAVPlayerController::SetTranslateMode);
		EnhancedInputComponent->BindAction(RotateModeAction, ETriggerEvent::Started, this, &ATSAVPlayerController::SetRotateMode);
		EnhancedInputComponent->BindAction(ScaleModeAction, ETriggerEvent::Started, this, &ATSAVPlayerController::SetScaleMode);
		EnhancedInputComponent->BindAction(ToggleCoordinateSpaceAction, ETriggerEvent::Started, this, &ATSAVPlayerController::ToggleCoordinateSpace);
		EnhancedInputComponent->BindAction(DeleteAction, ETriggerEvent::Started, this, &ATSAVPlayerController::DeleteSelection);
		EnhancedInputComponent->BindAction(DuplicateAction, ETriggerEvent::Started, this, &ATSAVPlayerController::DuplicateSelection);
		EnhancedInputComponent->BindAction(UndoAction, ETriggerEvent::Started, this, &ATSAVPlayerController::UndoCommand);
		EnhancedInputComponent->BindAction(RedoAction, ETriggerEvent::Started, this, &ATSAVPlayerController::RedoCommand);
		EnhancedInputComponent->BindAction(SaveAction, ETriggerEvent::Started, this, &ATSAVPlayerController::SaveProject);
		EnhancedInputComponent->BindAction(LoadAction, ETriggerEvent::Started, this, &ATSAVPlayerController::LoadProject);
		EnhancedInputComponent->BindAction(SpawnCubeAction, ETriggerEvent::Started, this, &ATSAVPlayerController::SpawnCube);
	}
}

void ATSAVPlayerController::CreateRuntimeInputAssets()
{
	if (CommonMappingContext)
	{
		return;
	}

	auto CreateAction = [this](const FName Name, const EInputActionValueType ValueType)
	{
		UInputAction* Action = NewObject<UInputAction>(this, Name);
		Action->ValueType = ValueType;
		return Action;
	};

	CommonMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TSAV_Common"));
	EditMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TSAV_Edit"));

	MoveForwardAction = CreateAction(TEXT("IA_TSAV_MoveForward"), EInputActionValueType::Axis1D);
	MoveRightAction = CreateAction(TEXT("IA_TSAV_MoveRight"), EInputActionValueType::Axis1D);
	MoveUpAction = CreateAction(TEXT("IA_TSAV_MoveUp"), EInputActionValueType::Axis1D);
	LookYawAction = CreateAction(TEXT("IA_TSAV_LookYaw"), EInputActionValueType::Axis1D);
	LookPitchAction = CreateAction(TEXT("IA_TSAV_LookPitch"), EInputActionValueType::Axis1D);
	AdjustSpeedAction = CreateAction(TEXT("IA_TSAV_AdjustSpeed"), EInputActionValueType::Axis1D);
	PanAction = CreateAction(TEXT("IA_TSAV_Pan"), EInputActionValueType::Boolean);
	FrameAction = CreateAction(TEXT("IA_TSAV_Frame"), EInputActionValueType::Boolean);
	HomeAction = CreateAction(TEXT("IA_TSAV_Home"), EInputActionValueType::Boolean);
	SelectAction = CreateAction(TEXT("IA_TSAV_Select"), EInputActionValueType::Boolean);
	ReturnToEditAction = CreateAction(TEXT("IA_TSAV_ReturnToEdit"), EInputActionValueType::Boolean);
	TranslateModeAction = CreateAction(TEXT("IA_TSAV_TranslateMode"), EInputActionValueType::Boolean);
	RotateModeAction = CreateAction(TEXT("IA_TSAV_RotateMode"), EInputActionValueType::Boolean);
	ScaleModeAction = CreateAction(TEXT("IA_TSAV_ScaleMode"), EInputActionValueType::Boolean);
	ToggleCoordinateSpaceAction = CreateAction(TEXT("IA_TSAV_ToggleCoordinateSpace"), EInputActionValueType::Boolean);
	DeleteAction = CreateAction(TEXT("IA_TSAV_Delete"), EInputActionValueType::Boolean);
	DuplicateAction = CreateAction(TEXT("IA_TSAV_Duplicate"), EInputActionValueType::Boolean);
	UndoAction = CreateAction(TEXT("IA_TSAV_Undo"), EInputActionValueType::Boolean);
	RedoAction = CreateAction(TEXT("IA_TSAV_Redo"), EInputActionValueType::Boolean);
	SaveAction = CreateAction(TEXT("IA_TSAV_Save"), EInputActionValueType::Boolean);
	LoadAction = CreateAction(TEXT("IA_TSAV_Load"), EInputActionValueType::Boolean);
	SpawnCubeAction = CreateAction(TEXT("IA_TSAV_SpawnCube"), EInputActionValueType::Boolean);

	CommonMappingContext->MapKey(ReturnToEditAction, EKeys::Escape);
	CommonMappingContext->MapKey(ReturnToEditAction, EKeys::F1);
}

void ATSAVPlayerController::ApplyViewerPreferences(bool bSetSpeed)
{
	using K = ETSAVViewerKey;
	const auto& Settings = FTSAVViewerPreferences::Get();
	// Let the main view fall back to spatial AA for video work. This leaves
	// scene captures, anti-aliasing quality and the editor's viewports alone.
	if (auto* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		Viewport->GetEngineShowFlags()->SetTemporalAA(!Settings.bSharpVideo);
	if (auto* Editor = Cast<ATSAVEditPawn>(GetPawn()))
	{
		if (Settings.Fov != DefaultLensFov) ResetLens();
		if (bSetSpeed) Editor->SetMoveSpeed(Settings.Speed);
	}

	auto* LocalPlayer = GetLocalPlayer();
	auto* InputSubsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!InputSubsystem) return;

	// InputComponent retains its bound actions. Only replace their key mappings.
	CreateRuntimeInputAssets();
	InputSubsystem->RemoveMappingContext(CommonMappingContext);
	InputSubsystem->RemoveMappingContext(EditMappingContext);
	EditMappingContext->UnmapAll();
	const auto MapAxis = [this,&Settings](UInputAction* Action, K Positive, K Negative)
	{
		EditMappingContext->MapKey(Action, Settings.Key(Positive));
		auto& Reverse = EditMappingContext->MapKey(Action, Settings.Key(Negative));
		Reverse.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	};
	MapAxis(MoveForwardAction, K::Forward, K::Back);
	MapAxis(MoveRightAction, K::Right, K::Left);
	MapAxis(MoveUpAction, K::Raise, K::Lower);

	EditMappingContext->MapKey(LookYawAction, EKeys::MouseX);
	EditMappingContext->MapKey(LookPitchAction, EKeys::MouseY);
	EditMappingContext->MapKey(AdjustSpeedAction, EKeys::MouseWheelAxis);
	EditMappingContext->MapKey(PanAction, EKeys::MiddleMouseButton);
	EditMappingContext->MapKey(SelectAction, EKeys::LeftMouseButton);
	EditMappingContext->MapKey(FrameAction, Settings.Key(K::Frame));
	EditMappingContext->MapKey(HomeAction, Settings.Key(K::Home));
	EditMappingContext->MapKey(TranslateModeAction, Settings.Key(K::Translate));
	EditMappingContext->MapKey(RotateModeAction, Settings.Key(K::Rotate));
	EditMappingContext->MapKey(ScaleModeAction, Settings.Key(K::Scale));
	EditMappingContext->MapKey(ToggleCoordinateSpaceAction, Settings.Key(K::Space));
	EditMappingContext->MapKey(DeleteAction, Settings.Key(K::DeleteObject));
	EditMappingContext->MapKey(SpawnCubeAction, Settings.Key(K::InsertObject));
	EditMappingContext->MapKey(DuplicateAction, Settings.Key(K::Duplicate));
	EditMappingContext->MapKey(UndoAction, Settings.Key(K::Undo));
	EditMappingContext->MapKey(RedoAction, Settings.Key(K::Redo));
	EditMappingContext->MapKey(SaveAction, Settings.Key(K::Save));
	EditMappingContext->MapKey(LoadAction, Settings.Key(K::Open));

	// Walkthrough shares navigation keys. Edit shortcuts check CanEditScene.
	InputSubsystem->AddMappingContext(CommonMappingContext, 0);
	InputSubsystem->AddMappingContext(EditMappingContext, 10);
}

bool ATSAVPlayerController::IsWalkthrough() const
{
	const UTSAVModeSubsystem* Modes = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVModeSubsystem>() : nullptr;
	return Modes && Modes->GetMode() == ETSAVAppMode::Walkthrough;
}

bool ATSAVPlayerController::ShowDesignGuides() const
{
	return !IsPresenting() && !IsWalkthrough() && GetViewTarget()==GetPawn()
		&& (!MainWidget || !MainWidget->IsExportingImage());
}

bool ATSAVPlayerController::IsPresenting() const
{
	return MainWidget && MainWidget->IsPresenting();
}

AActor* ATSAVPlayerController::EditableSelection(AActor* SelectedActor) const
{
	const UTSAVSceneObjectComponent* Object = IsValid(SelectedActor) ? SelectedActor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	return Object && !Object->bLocked && Object->bVisible && !IsWalkthrough() && !IsPresenting()
		&& GetViewTarget() == GetPawn() ? SelectedActor : nullptr;
}

bool ATSAVPlayerController::CanUseShortcuts() const
{
	if (IsBlocking() || (MainWidget && MainWidget->IsModalOpen()))
	{
		return false;
	}
	if (FSlateApplication::IsInitialized())
	{
		// Some edit controls let unmapped keys fall through to the game viewport.
		for (TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetKeyboardFocusedWidget(); Focus; Focus = Focus->GetParentWidget())
		{
			const FName Type = Focus->GetType();
			if (Type == TEXT("SEditableText") || Type == TEXT("SMultiLineEditableText") || Type == TEXT("SEditableTextBox")
				|| Type == TEXT("SMultiLineEditableTextBox") || Type == TEXT("SSpinBox") || Type == TEXT("SSearchBox"))
			{
				return false;
			}
		}
	}
	return true;
}

bool ATSAVPlayerController::CanEditScene() const
{
	return !IsRoutingCable() && !bBoxPending && !bDraggingGizmo && NavigationDrag == ENavigationDrag::None && !IsWalkthrough() && !IsPresenting()
		&& !IsInputKeyDown(EKeys::RightMouseButton) && GetViewTarget() == GetPawn() && CanUseShortcuts();
}

bool ATSAVPlayerController::CanNavigate() const
{
	return GetPawn() && GetViewTarget() == GetPawn() && !bBoxPending && !bDraggingGizmo && NavigationDrag == ENavigationDrag::None
		&& IsCursorInViewport() && CanUseShortcuts();
}

bool ATSAVPlayerController::IsCursorInViewport() const
{
	int32 Width, Height;
	GetViewportSize(Width, Height);
	float X, Y;
	if (!GetMousePosition(X, Y))
	{
		return false;
	}
	const FMargin& Chrome = TSAVNavigation::Chrome;
	const float Scale = UWidgetLayoutLibrary::GetViewportScale(this);
	if (IsPresenting())
	{
		return X >= 0 && Y >= 0 && X < Width && Y < Height && (Y > 54 * Scale || X < Width - 185 * Scale);
	}
	return X > Chrome.Left * Scale && Y > Chrome.Top * Scale
		&& X < Width - Chrome.Right * Scale && Y < Height - Chrome.Bottom * Scale;
}

bool ATSAVPlayerController::IsShiftDown() const
{
	return IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
}

void ATSAVPlayerController::MoveForward(const FInputActionValue& Value)
{
	if (IsInputKeyDown(EKeys::RightMouseButton) && !IsControlDown() && CanNavigate())
	{
		if (ATSAVEditPawn* EditPawn = Cast<ATSAVEditPawn>(GetPawn()))
		{
			EditPawn->AddFlyMovement(GetControlRotation().Vector(), Value.Get<float>());
		}
	}
}

void ATSAVPlayerController::MoveRight(const FInputActionValue& Value)
{
	if (IsInputKeyDown(EKeys::RightMouseButton) && !IsControlDown() && CanNavigate())
	{
		if (ATSAVEditPawn* EditPawn = Cast<ATSAVEditPawn>(GetPawn()))
		{
			const FVector Direction = FRotationMatrix(GetControlRotation()).GetUnitAxis(EAxis::Y);
			EditPawn->AddFlyMovement(Direction, Value.Get<float>());
		}
	}
}

void ATSAVPlayerController::MoveUp(const FInputActionValue& Value)
{
	if (IsInputKeyDown(EKeys::RightMouseButton) && !IsControlDown() && CanNavigate())
	{
		if (ATSAVEditPawn* EditPawn = Cast<ATSAVEditPawn>(GetPawn()))
		{
			EditPawn->AddFlyMovement(FVector::UpVector, Value.Get<float>());
		}
	}
}

void ATSAVPlayerController::LookYaw(const FInputActionValue& Value)
{
	if (IsInputKeyDown(EKeys::RightMouseButton) && CanNavigate())
	{
		AddYawInput(Value.Get<float>() * TSAVNavigation::LookScale(GetPawn()));
	}
}

void ATSAVPlayerController::LookPitch(const FInputActionValue& Value)
{
	if (IsInputKeyDown(EKeys::RightMouseButton) && CanNavigate())
	{
		const auto& Settings = FTSAVViewerPreferences::Get();
		AddPitchInput(Value.Get<float>() * TSAVNavigation::LookScale(GetPawn()) * (Settings.bInvert ? 1.f : -1.f));
	}
}

void ATSAVPlayerController::AdjustMoveSpeed(const FInputActionValue& Value)
{
	ATSAVEditPawn* EditPawn = Cast<ATSAVEditPawn>(GetPawn());
	if (!EditPawn || !CanNavigate())
	{
		return;
	}
	if (IsInputKeyDown(EKeys::RightMouseButton))
	{
		EditPawn->SetMoveSpeed(EditPawn->GetMoveSpeed() + Value.Get<float>() * 400.0f);
		return;
	}

	ZoomLens(Value.Get<float>() * (IsShiftDown() ? 0.2f : 1.f));
}

void ATSAVPlayerController::ZoomLens(float Steps)
{
	// Accumulate wheel ticks on the target focal length, even during interpolation.
	// Leave the eye, center ray and orbit pivot stationary regardless of pointer position.
	const double Zoom = FMath::Clamp(double(Steps) * FTSAVViewerPreferences::Get().Scroll, -64., 64.);
	const double Span = TSAVNavigation::HalfSpan(TargetLensFov) * FMath::Pow(0.87, Zoom);
	TargetLensFov = FMath::Clamp(float(FMath::RadiansToDegrees(2. * FMath::Atan(Span))), 5.f, 120.f);
}

void ATSAVPlayerController::UpdateLens(float DeltaTime)
{
	auto* Editor = Cast<ATSAVEditPawn>(GetPawn());
	if (!Editor) return;
	UCameraComponent* Lens = Editor->GetCameraComponent();
	if (Lens->FieldOfView == TargetLensFov) return;
	const float Error = (Lens->FieldOfView - TargetLensFov) * FMath::Exp(-30.f * DeltaTime);
	Lens->SetFieldOfView(FMath::Abs(Error) < 0.001f ? TargetLensFov : TargetLensFov + Error);
}

void ATSAVPlayerController::ResetLens()
{
	DefaultLensFov = TargetLensFov = FTSAVViewerPreferences::Get().Fov;
	if (auto* Editor = Cast<ATSAVEditPawn>(GetPawn()))
		Editor->GetCameraComponent()->SetFieldOfView(TargetLensFov);
}

void ATSAVPlayerController::BeginPan(const FInputActionValue& Value)
{
	if (CanNavigate() && GetMousePosition(LastPointer.X, LastPointer.Y))
	{
		NavigationDrag = ENavigationDrag::Pan;
	}
}

void ATSAVPlayerController::UpdateNavigationDrag()
{
	if (NavigationDrag == ENavigationDrag::None)
	{
		return;
	}
	const bool bOrbit = NavigationDrag == ENavigationDrag::Orbit;
	FVector2D Current;
	if (!GetPawn() || GetPawn() != GetViewTarget() || !CanUseShortcuts()
		|| !IsInputKeyDown(bOrbit ? EKeys::LeftMouseButton : EKeys::MiddleMouseButton) || !GetMousePosition(Current.X, Current.Y))
	{
		NavigationDrag = ENavigationDrag::None;
		return;
	}
	const FVector2D Delta = Current - LastPointer;
	LastPointer = Current;
	if (Delta.IsNearlyZero())
	{
		return;
	}
	const FRotator Direction = GetControlRotation().GetNormalized();
	const FVector Eye = GetPawn()->GetActorLocation();
	if (bOrbit)
	{
		const FVector Pivot = Eye + Direction.Vector() * FocusDistance;
		const auto& Settings = FTSAVViewerPreferences::Get();
		const double Rate = 0.3 * TSAVNavigation::LookScale(GetPawn());
		const double Pitch = Direction.Pitch + Delta.Y * (Settings.bInvert ? Rate : -Rate);
		const FRotator NewDirection(FMath::Clamp(Pitch, -89.9, 89.9), Direction.Yaw + Delta.X * Rate, 0);
		PlaceView(Pivot - NewDirection.Vector() * FocusDistance, NewDirection, FocusDistance);
	}
	else
	{
		int32 Width, Height;
		GetViewportSize(Width, Height);
		const double UnitsPerPixel = FocusDistance / TSAVNavigation::FocalLengthPixels(GetPawn(), Width);
		PlaceView(Eye + Direction.RotateVector(FVector(0, -Delta.X, Delta.Y)) * UnitsPerPixel, Direction, FocusDistance);
	}
}

bool ATSAVPlayerController::IsRoutingCable() const
{
	auto* Cable=GetGameInstance()?GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>():nullptr;
	return Cable && Cable->IsRouting();
}

void ATSAVPlayerController::UpdateCablePointer(bool bClick)
{
	auto* Cable=GetGameInstance()?GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>():nullptr;
	if(!Cable || !Cable->IsRouting()) return;
	float X=0,Y=0;
	if(!GetMousePosition(X,Y)) return;
	AActor* Endpoint=nullptr;
	FVector Hit;
	if(!UTSAVSelectionSubsystem::Pick(this,FVector2D(X,Y),Endpoint,Hit,1000000.f,true)) return;
	if(auto* Tag=Endpoint?Endpoint->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
		Tag && Tag->ObjectType==ETSAVObjectType::Venue) Endpoint=nullptr;
	if(bClick) Cable->Click(Endpoint,Hit,IsShiftDown() || !Endpoint);
	else Cable->Hover(IsShiftDown()?nullptr:Endpoint,Hit);
}

void ATSAVPlayerController::DrawSelectionBounds(AActor* Member,FLinearColor Color,float Thickness) const
{
	if(!IsValid(Member) || Member->IsHidden())return;
	auto* Lines=GetWorld()->GetLineBatcher(UWorld::ELineBatcherType::Foreground);
	if(!Lines)return;
	FBox SelectionBounds(ForceInit);
	TInlineComponentArray<UMeshComponent*> Meshes(Member);
	for(auto* Part:Meshes)
		if(Part->IsRegistered() && Part->IsVisible() && !Part->bHiddenInGame &&
			Part->GetBounds().SphereRadius>0 && !Part->GetBounds().ContainsNaN()) SelectionBounds+=Part->GetBounds().GetBox();
	if(SelectionBounds.IsValid)
		Lines->DrawBox(SelectionBounds.GetCenter(),SelectionBounds.GetExtent()+FVector(2),Color,0.f,SDPG_Foreground,Thickness);
}

void ATSAVPlayerController::SetAimPanel(UTSAVLightPanel* Panel)
{
	if (auto* Previous=GetAimPanel(); Previous && Previous!=Panel) Previous->CancelAim();
	AimSource=Panel;
}

UTSAVLightPanel* ATSAVPlayerController::GetAimPanel() const
{
	auto* Source=AimSource.Get();
	return Source && Source->IsTargeting() ? Source : nullptr;
}

void ATSAVPlayerController::UpdateAimFeedback(UTSAVLightPanel* Panel)
{
	auto* Viewport=GetWorld()?GetWorld()->GetGameViewport():nullptr;
	if (!Panel || !Viewport || !FApp::CanEverRender())
	{
		if (AimOverlay && Viewport) Viewport->RemoveViewportWidgetContent(AimOverlay.ToSharedRef());
		AimOverlay.Reset();
		return;
	}
	// A detached inspector may be on another display. Keep instructions and progress over the room.
	if ((Panel!=LightPanel.Get() || Panel->bDocked) && !AimOverlay)
	{
		AimOverlay=SNew(SBox).Visibility(EVisibility::HitTestInvisible).HAlign(HAlign_Center).VAlign(VAlign_Top)
			.Padding(FMargin(230,88,268,0))
			[
				SNew(SBorder).Padding(FMargin(14,8)).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(.008f,.025f,.04f,.96f))
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",11)).AutoWrapText(true)
					.ColorAndOpacity(FLinearColor(.16f,.95f,.8f))
					.Text_Lambda([Self=TWeakObjectPtr<ATSAVPlayerController>(this)]{
						auto* Source=Self.IsValid()?Self->GetAimPanel():nullptr;
						return Source?Source->AimHint():FText::GetEmpty();
					})
				]
			];
		Viewport->AddViewportWidgetContent(AimOverlay.ToSharedRef(),105);
	}
	if (auto* Current=Panel->ActiveAimLight()) DrawSelectionBounds(Current,FLinearColor(1.f,.54f,.02f),4.f);
	else if (Panel->IsDrawingLine()) Panel->DrawAimPreview();
	else if (Panel!=LightPanel.Get())
	{
		for (auto* Member:Panel->AimTargets()) DrawSelectionBounds(Member,FLinearColor(.015f,.82f,.67f),1.6f);
	}
	else DrawSelectionGroup();
}

void ATSAVPlayerController::DrawSelectionGroup() const
{
	auto* Selection=GetLocalPlayer()?GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
	if(!Selection || Selection->NumSelected()<2 || !FApp::CanEverRender()) return;
	for(AActor* Member:Selection->GetSelectedActors())
		DrawSelectionBounds(Member,Selection->GetPrimarySelection()==Member?FLinearColor(1.f,.48f,.06f):FLinearColor(.015f,.62f,.54f),1.4f);
}

void ATSAVPlayerController::StartLightBox(FVector2D Start,bool bAdd,bool bToggle)
{
	BoxStart=BoxEnd=Start;
	bBoxPending=true;bBoxAdd=bAdd;bBoxToggle=bToggle;
}

void ATSAVPlayerController::UpdateLightBox(FVector2D End)
{
	if (!bBoxPending || !GetWorld()->GetGameViewport()) return;
	int32 W,H;GetViewportSize(W,H);
	if (W<1 || H<1) return;
	const float DPI=UWidgetLayoutLibrary::GetViewportScale(this);
	if (!BoxOverlay && FVector2D::Distance(BoxStart,End)<FMath::Max(4.f,5.f*DPI)) return;
	if (!BoxOverlay)
	{
		BoxOverlay=SNew(STSAVLightBox);
		GetWorld()->GetGameViewport()->AddViewportWidgetContent(BoxOverlay.ToSharedRef(),105);
	}
	const FMargin& C=TSAVNavigation::Chrome;
	BoxEnd=FVector2D(FMath::Clamp(End.X,double(C.Left*DPI),double(W-C.Right*DPI)),
		FMath::Clamp(End.Y,double(C.Top*DPI),double(H-C.Bottom*DPI)));
	const auto Hits=UTSAVSelectionSubsystem::LightsInBox(this,BoxStart,BoxEnd);
	for (AActor* Light:Hits) DrawSelectionBounds(Light,FLinearColor(.05f,.98f,.76f),2.f);
	BoxOverlay->Start=FVector2D(BoxStart.X/W,BoxStart.Y/H);
	BoxOverlay->End=FVector2D(BoxEnd.X/W,BoxEnd.Y/H);
	BoxOverlay->Caption=FText::FromString(FString::Printf(TEXT("%s %d light%s   /   Esc cancels"),
		bBoxToggle?TEXT("Toggle"):bBoxAdd?TEXT("Add"):TEXT("Select"),Hits.Num(),Hits.Num()==1?TEXT(""):TEXT("s")));
	BoxOverlay->Invalidate(EInvalidateWidgetReason::Paint);
}

void ATSAVPlayerController::EndLightBox(bool bCancel)
{
	if (!bBoxPending) return;
	bBoxPending=false;
	const bool bDragged=BoxOverlay.IsValid();
	if (bDragged)
	{
		if (GetWorld() && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(BoxOverlay.ToSharedRef());
		BoxOverlay.Reset();
	}
	if (bCancel || !GetLocalPlayer()) return;
	auto* Selection=GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
	if (!Selection) return;
	if (bDragged) Selection->SelectLights(UTSAVSelectionSubsystem::LightsInBox(this,BoxStart,BoxEnd),bBoxAdd,bBoxToggle);
	else Selection->SelectFromScreenPosition(this,BoxStart,1000000.f,bBoxAdd || bBoxToggle);
}

void ATSAVPlayerController::SelectAtCursor(const FInputActionValue& Value)
{
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	if (!CanNavigate() || IsInputKeyDown(EKeys::RightMouseButton) || !GetMousePosition(MouseX, MouseY) || !GetLocalPlayer())
	{
		return;
	}
	if (IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt))
	{
		LastPointer = FVector2D(MouseX, MouseY);
		NavigationDrag = ENavigationDrag::Orbit;
		return;
	}
	if (IsWalkthrough() || IsPresenting())
	{
		return;
	}
	if(IsRoutingCable())
	{
		UpdateCablePointer(true);
		return;
	}
	if (auto* Aim=GetAimPanel())
	{
		FVector Eye, Direction;
		if (GetCursorRay(Eye,Direction)) Aim->AimAtCursor(Eye,Direction,
			IsShiftDown() || FSlateApplication::Get().GetModifierKeys().IsShiftDown());
		return;
	}
	if (FTSAVSeatingTool::Click(this)) return;
	const bool bAdd=IsShiftDown(),bToggle=IsControlDown();
	if(bToggle && !bAdd && GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>()->PickRoute(this))return;
	const FVector2D Position(MouseX,MouseY);
	if (!bAdd && !bToggle)
	{
		if (BeginGizmoDrag(Position)) return;
		// Dragging a selected asset still moves the group. The modifiers always
		// start a box, even when pressing over a selected light or its gizmo.
		auto* Selection=GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
		AActor* Hit=nullptr;
		FVector WorldPoint;
		if (Selection && UTSAVSelectionSubsystem::Pick(this,Position,Hit,WorldPoint) && Selection->IsSelected(Hit))
		{
			if (Selection->SelectFromScreenPosition(this,Position)) BeginFloorDrag(Selection->GetPrimarySelection(),Position);
			return;
		}
	}
	StartLightBox(Position,bAdd,bToggle);
}

void ATSAVPlayerController::EndPrimaryInteraction(const FInputActionValue& Value)
{
	if (auto* Aim=GetAimPanel(); Aim && Aim->IsDrawingLine())
	{
		FVector Eye,Direction;
		if (CanNavigate() && !IsPresenting() && !IsWalkthrough() && !IsRoutingCable() &&
			!IsInputKeyDown(EKeys::RightMouseButton) && GetCursorRay(Eye,Direction))
			Aim->UpdateAimLine(Eye,Direction,true);
		else Aim->CancelAim();
		return;
	}
	if (bBoxPending)
	{
		float X=0,Y=0;
		const bool bCancel=!CanUseShortcuts() || IsPresenting() || IsWalkthrough() || IsRoutingCable() || !GetMousePosition(X,Y);
		if (!bCancel) UpdateLightBox(FVector2D(X,Y));
		EndLightBox(bCancel);
		return;
	}
	if (NavigationDrag == ENavigationDrag::Orbit)
	{
		NavigationDrag = ENavigationDrag::None;
	}
	if (bDraggingGizmo)
	{
		UpdateGizmoDrag();
	}
	EndGizmoDrag(false);
}

void ATSAVPlayerController::ReturnToEditMode(const FInputActionValue& Value)
{
	if (FTSAVSeatingTool::Close(this)) return;
	if (bBoxPending) { EndLightBox(true);return; }
	if (bDraggingGizmo)
	{
		EndGizmoDrag(true);
		return;
	}
	if (!CanUseShortcuts())
	{
		return;
	}
	NavigationDrag = ENavigationDrag::None;
	if(IsRoutingCable())
	{
		GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>()->Cancel();
		return;
	}
	if (auto* Aim=GetAimPanel())
	{
		Aim->CancelAim();
		return;
	}
	if (IsPresenting())
	{
		MainWidget->SetPresentation(false);
		return;
	}
	if (GetViewTarget() != GetPawn())
	{
		ReturnToEditorCamera();
	}
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UTSAVModeSubsystem* ModeSubsystem = GameInstance->GetSubsystem<UTSAVModeSubsystem>())
		{
			ModeSubsystem->SetMode(ETSAVAppMode::Select);
		}
	}
}

void ATSAVPlayerController::HandleModeChanged(const ETSAVAppMode NewMode, const ETSAVAppMode PreviousMode)
{
	EndLightBox(true);
	EndGizmoDrag(true);
	NavigationDrag = ENavigationDrag::None;
	if (NewMode == ETSAVAppMode::Walkthrough)
	{
		ViewAudience();
	}
}

void ATSAVPlayerController::SetTranslateMode(const FInputActionValue& Value)
{
	if (!IsControlDown() && CanEditScene())
	{
		SetTransformTool(ETSAVTransformMode::Translate);
	}
}

void ATSAVPlayerController::SetRotateMode(const FInputActionValue& Value)
{
	if (!IsControlDown() && CanEditScene())
	{
		SetTransformTool(ETSAVTransformMode::Rotate);
	}
}

void ATSAVPlayerController::SetScaleMode(const FInputActionValue& Value)
{
	if (!IsControlDown() && CanEditScene())
	{
		SetTransformTool(ETSAVTransformMode::Scale);
	}
}

void ATSAVPlayerController::ToggleCoordinateSpace(const FInputActionValue& Value)
{
	if (!IsControlDown() && CanEditScene())
	{
		ToggleTransformCoordinateSpace();
	}
}

void ATSAVPlayerController::SetTransformTool(const ETSAVTransformMode NewMode)
{
	if (TransformGizmo)
	{
		TransformGizmo->SetTransformMode(NewMode);
	}
}

ETSAVTransformMode ATSAVPlayerController::GetTransformTool() const
{
	return TransformGizmo ? TransformGizmo->GetTransformMode() : ETSAVTransformMode::Translate;
}

void ATSAVPlayerController::ToggleTransformCoordinateSpace()
{
	if (TransformGizmo)
	{
		TransformGizmo->SetCoordinateSpace(TransformGizmo->GetCoordinateSpace() == ETSAVCoordinateSpace::World
			? ETSAVCoordinateSpace::Local : ETSAVCoordinateSpace::World);
	}
}

void ATSAVPlayerController::FrameShortcut(const FInputActionValue& Value)
{
	if (!IsControlDown() && !IsInputKeyDown(EKeys::RightMouseButton) && !bDraggingGizmo && CanUseShortcuts())
	{
		FrameSelection();
	}
}

void ATSAVPlayerController::HomeShortcut(const FInputActionValue& Value)
{
	if (!IsControlDown() && !IsInputKeyDown(EKeys::RightMouseButton) && !bDraggingGizmo && CanUseShortcuts())
	{
		FrameAll();
	}
}

FBox ATSAVPlayerController::GetSceneBounds(const bool bSelectionOnly) const
{
	FBox Result(ForceInit);
	const UTSAVSelectionSubsystem* Selection = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>() : nullptr;
	const FTSAVSelectionSet Selected = bSelectionOnly && Selection ? Selection->GetSelectionSet() : FTSAVSelectionSet();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const UTSAVSceneObjectComponent* Object = It->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Object || !Object->bVisible || It->IsHidden() || (bSelectionOnly && !Selected.Actors.Contains(*It)))
		{
			continue;
		}
		// Ignore lights' attenuation volumes, utility actors and the engine's background floor.
		// Calculate fresh bounds so a frame request in the same tick as construction works.
		TInlineComponentArray<UMeshComponent*> Meshes(*It);
		for (const UMeshComponent* Mesh : Meshes)
		{
			if (Mesh->IsRegistered() && Mesh->IsVisible() && !Mesh->bHiddenInGame)
			{
				const FBoxSphereBounds Bounds = Mesh->CalcBounds(Mesh->GetComponentTransform());
				if (Bounds.SphereRadius > 0 && !Bounds.ContainsNaN())
				{
					Result += Bounds.GetBox();
				}
			}
		}
	}
	return Result;
}

void ATSAVPlayerController::PlaceView(const FVector& Eye, const FRotator& Direction, const double Distance)
{
	ATSAVEditPawn* ViewPawn = Cast<ATSAVEditPawn>(GetPawn());
	if (!ViewPawn || Eye.ContainsNaN() || Direction.ContainsNaN())
	{
		return;
	}
	if (GetViewTarget() != ViewPawn)
	{
		SetViewTarget(ViewPawn);
	}
	ViewPawn->StopFlying();
	ViewPawn->SetActorLocationAndRotation(Eye, Direction, false, nullptr, ETeleportType::TeleportPhysics);
	SetControlRotation(Direction);
	FocusDistance = FMath::Max(40.0, Distance);
}

void ATSAVPlayerController::FrameBounds(const FBox& Bounds, const FRotator& Direction)
{
	ResetLens();
	EndLightBox(true);
	EndGizmoDrag(true);
	NavigationDrag = ENavigationDrag::None;
	const FBox Box = Bounds.IsValid ? Bounds : FBox(FVector(-500, -500, 0), FVector(500, 500, 300));
	int32 Width, Height;
	GetViewportSize(Width, Height);
	if (Width <= 0 || Height <= 0)
	{
		Width = 1920;
		Height = 1080;
	}
	const FMargin& Chrome = TSAVNavigation::Chrome;
	const double Scale = IsPresenting() ? 0.0 : UWidgetLayoutLibrary::GetViewportScale(this);
	const double HalfWidth = FMath::Max(Width * 0.1, Width * 0.5 - FMath::Max(Chrome.Left, Chrome.Right) * Scale);
	const double HalfHeight = FMath::Max(Height * 0.1, Height * 0.5 - FMath::Max(Chrome.Top, Chrome.Bottom) * Scale);
	const double Focal = TSAVNavigation::FocalLengthPixels(GetPawn(), Width);
	const FVector Center = Box.GetCenter();
	double Distance = 80.0;
	// Solve for the closest distance that fits every corner inside the usable viewport.
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const FVector Corner(Index & 1 ? Box.Max.X : Box.Min.X, Index & 2 ? Box.Max.Y : Box.Min.Y, Index & 4 ? Box.Max.Z : Box.Min.Z);
		const FVector Offset = Direction.UnrotateVector(Corner - Center);
		const double NeededDepth = Focal * FMath::Max(FMath::Abs(Offset.Y) / HalfWidth, FMath::Abs(Offset.Z) / HalfHeight);
		Distance = FMath::Max(Distance, FMath::Max(40.0, NeededDepth * 1.08) - Offset.X);
	}
	PlaceView(Center - Direction.Vector() * Distance, Direction, Distance);
}

void ATSAVPlayerController::FrameSelection()
{
	const FBox Bounds = GetSceneBounds(true);
	if (Bounds.IsValid)
	{
		FrameBounds(Bounds, GetControlRotation());
	}
	else
	{
		FrameAll();
	}
}

void ATSAVPlayerController::FrameAll()
{
	FrameBounds(GetSceneBounds(false), GetControlRotation());
}

void ATSAVPlayerController::ViewAngle()
{
	FrameBounds(GetSceneBounds(false), FRotator(-34, 32, 0));
}

void ATSAVPlayerController::ViewTop()
{
	FrameBounds(GetSceneBounds(false), FRotator(-89.9, 0, 0));
}

void ATSAVPlayerController::ViewFront()
{
	FrameBounds(GetSceneBounds(false), FRotator(0, 0, 0));
}

void ATSAVPlayerController::ViewFrom(const FVector& Location, const FVector& Target)
{
	if (!Location.ContainsNaN() && !Target.ContainsNaN() && !Location.Equals(Target))
	{
		ResetLens();
		EndGizmoDrag(true);
		NavigationDrag = ENavigationDrag::None;
		PlaceView(Location, (Target - Location).Rotation(), FVector::Dist(Location, Target));
	}
}

void ATSAVPlayerController::ViewAudience()
{
	FTransform Origin;
	FVector Size;
	if (!FTSAVStagePlan::FindLargest(GetWorld(), Origin, Size))
	{
		FrameBounds(GetSceneBounds(false), FRotator(-10, 0, 0));
		return;
	}
	// A standing audience perspective from the center aisle. Local +Y is upstage.
	const FVector Dimensions = Size * Origin.GetScale3D().GetAbs();
	const FVector Forward = FRotator(0, Origin.Rotator().Yaw + 90, 0).Vector();
	double Distance = Dimensions.Y * 0.5 + FMath::Max(600.0, Dimensions.X);
	// FOH can leave a camera in the center aisle. Step ahead of its support
	// without moving the equipment or changing the stage-facing sightline.
	const FVector Across = FVector::CrossProduct(FVector::UpVector,Forward);
	for (TActorIterator<ATSAVEventScenery> It(GetWorld()); It; ++It)
	{
		if (It->IsHidden()) continue;
		const auto Kind=It->GetSettings().Kind;
		if (Kind!=ETSAVEventPiece::CameraStand && Kind!=ETSAVEventPiece::CameraPole) continue;
		const FVector Offset=Origin.GetLocation()-It->GetActorLocation();
		const double Clearance=70.0*It->GetActorScale3D().GetAbsMax();
		if (FMath::Abs(FVector::DotProduct(Offset,Across))>Clearance) continue;
		const double Ahead=FVector::DotProduct(Offset,Forward)-Clearance-35.;
		if (Ahead>Dimensions.Y*.5+200.) Distance=FMath::Min(Distance,Ahead);
	}
	const FVector Eye = Origin.GetLocation() - Forward * Distance + FVector(0, 0, 165);
	const FVector Focus = Origin.GetLocation() + FVector(0, 0, Dimensions.Z + 185);
	ViewFrom(Eye, Focus);
}

void ATSAVPlayerController::ViewThroughCamera(AActor* CameraActor)
{
	if (IsValid(CameraActor))
	{
		EndGizmoDrag(true);
		NavigationDrag = ENavigationDrag::None;
		SetViewTargetWithBlend(CameraActor, 0.25f);
	}
}

void ATSAVPlayerController::ReturnToEditorCamera()
{
	if (APawn* EditorPawn = GetPawn())
	{
		SetViewTargetWithBlend(EditorPawn, 0.25f);
	}
}

bool ATSAVPlayerController::DeleteSelected()
{
	if(!GetLocalPlayer() || !GetGameInstance() || bDraggingGizmo || IsRoutingCable())return false;
	auto* Selection=GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
	auto* Commands=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	if(!Selection || !Commands)return false;
	return Commands->DeleteActors(Selection->GetSelectedActors());
}

bool ATSAVPlayerController::DuplicateSelected()
{
	if(!GetLocalPlayer() || !GetGameInstance() || bDraggingGizmo || IsRoutingCable())return false;
	auto* Selection=GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
	auto* Commands=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	TArray<AActor*> Copies;
	if(!Selection || !Commands || !Commands->DuplicateActors(Selection->GetSelectedActors(),Copies))return false;
	Selection->ReplaceSelection(Copies);
	return true;
}

void ATSAVPlayerController::DeleteSelection(const FInputActionValue& Value)
{
	if (!IsControlDown() && CanEditScene()) DeleteSelected();
}

void ATSAVPlayerController::DuplicateSelection(const FInputActionValue& Value)
{
	if(IsControlDown() && CanEditScene()) DuplicateSelected();
}

void ATSAVPlayerController::UndoCommand(const FInputActionValue& Value)
{
	if (IsControlDown() && CanEditScene() && GetGameInstance())
	{
		GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->Undo();
	}
}

void ATSAVPlayerController::RedoCommand(const FInputActionValue& Value)
{
	if (IsControlDown() && CanEditScene() && GetGameInstance())
	{
		GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->Redo();
	}
}

void ATSAVPlayerController::SaveProject(const FInputActionValue& Value)
{
	if (IsControlDown() && !IsInputKeyDown(EKeys::RightMouseButton) && !IsPresenting() && !bDraggingGizmo && CanUseShortcuts())
	{
		UTSAVProjectBrowserWidget::Open(this, IsShiftDown() ? ETSAVProjectAction::SaveAs : ETSAVProjectAction::Save);
	}
}

void ATSAVPlayerController::LoadProject(const FInputActionValue& Value)
{
	if (IsControlDown() && !IsInputKeyDown(EKeys::RightMouseButton) && !IsPresenting() && !bDraggingGizmo && CanUseShortcuts())
	{
		UTSAVProjectBrowserWidget::Open(this, ETSAVProjectAction::Browse);
	}
}

void ATSAVPlayerController::SpawnCube(const FInputActionValue& Value)
{
	if (IsControlDown() || !CanEditScene() || !GetGameInstance() || !GetWorld())
	{
		return;
	}
	const FVector CubeSpawnLocation = PlayerCameraManager
		? PlayerCameraManager->GetCameraLocation() + PlayerCameraManager->GetCameraRotation().Vector() * 500.0f
		: FVector::ZeroVector;
	AActor* Actor = GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SpawnSceneObject(
		GetWorld(), FTransform(FRotator::ZeroRotator, CubeSpawnLocation, FVector::OneVector), NSLOCTEXT("TSAVPreVis", "InsertedCube", "Scene Cube"));
	if (Actor)
	{
		if (UTSAVSelectionSubsystem* Selection = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>() : nullptr)
		{
			Selection->SelectActor(Actor);
		}
	}
}

void ATSAVPlayerController::BeginFloorDrag(AActor* Actor, const FVector2D& ScreenPosition)
{
	if (!IsValid(Actor) || !GetGameInstance() || !TransformGizmo || TransformGizmo->GetTransformMode() != ETSAVTransformMode::Translate)
	{
		return;
	}
	const UTSAVSceneObjectComponent* Object = Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
	if (!Object || Object->bLocked || !Object->bVisible)
	{
		return;
	}
	FVector Origin, Ray;
	if (!GetCursorRay(Origin, Ray) || FMath::Abs(Ray.Z) < 0.15)
	{
		return;
	}
	// Drag parallel to the floor at the height of the surface actually clicked.
	// The resulting XY offset moves the whole object without changing its elevation.
	FHitResult Hit;
	const bool bHitObject = GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Ray * 1000000.0, ECC_Visibility,
		FCollisionQueryParams(SCENE_QUERY_STAT(TSAVFloorGrab), true)) && Hit.GetActor() == Actor;
	const double Height = bHitObject ? Hit.ImpactPoint.Z : Actor->GetActorLocation().Z;
	const double Distance = (Height - Origin.Z) / Ray.Z;
	if (Distance < 1.0 || Distance > 1000000.0)
	{
		return;
	}
	GrabPoint = Origin + Ray * Distance;
	DragActor = Actor;
	DragStartTransform = Actor->GetActorTransform();
	DragStartScreenPosition = ScreenPosition;
	bDraggingGizmo = true;
	bDraggingOnFloor = true;
	bFloorThresholdPassed = false;
	GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->BeginTransformTransaction(Actor);
}

bool ATSAVPlayerController::BeginGizmoDrag(const FVector2D& ScreenPosition)
{
	if (!TransformGizmo || !TransformGizmo->GetTargetActor() || !GetWorld() || !GetGameInstance())
	{
		return false;
	}
	const UTSAVSceneObjectComponent* Object = TransformGizmo->GetTargetActor()->FindComponentByClass<UTSAVSceneObjectComponent>();
	if (!Object || Object->bLocked || !Object->bVisible)
	{
		return false;
	}
	FVector RayOrigin;
	FVector RayDirection;
	if (!GetCursorRay(RayOrigin, RayDirection))
	{
		return false;
	}
	FHitResult Hit;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TSAVGizmoHit), true);
	QueryParams.AddIgnoredActor(TransformGizmo->GetTargetActor());
	if (!GetWorld()->LineTraceSingleByChannel(Hit, RayOrigin, RayOrigin + RayDirection * 1000000.0f, ECC_Visibility, QueryParams))
	{
		return false;
	}
	if (!TransformGizmo->GetAxisForComponent(Hit.GetComponent(), DragAxisIndex, DragWorldAxis))
	{
		return false;
	}

	DragActor = TransformGizmo->GetTargetActor();
	DragStartTransform = DragActor->GetActorTransform();
	DragAxisOrigin = DragStartTransform.GetLocation();
	DragStartScreenPosition = ScreenPosition;
	if (!GetAxisRayParameter(RayOrigin, RayDirection, DragAxisOrigin, DragWorldAxis, DragStartAxisParameter))
	{
		// An end-on axis has no meaningful projected length. Do not let it jump in depth.
		if (TransformGizmo->GetTransformMode() != ETSAVTransformMode::Rotate)
		{
			DragActor = nullptr;
			return false;
		}
	}
	bDraggingGizmo = true;
	GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->BeginTransformTransaction(DragActor.Get());
	return true;
}

void ATSAVPlayerController::UpdateGizmoDrag()
{
	AActor* Actor = DragActor.Get();
	if (!Actor || !TransformGizmo || !GetGameInstance())
	{
		EndGizmoDrag(true);
		return;
	}

	FVector RayOrigin;
	FVector RayDirection;
	FVector2D ScreenPosition;
	if (!GetCursorRay(RayOrigin, RayDirection, &ScreenPosition))
	{
		return;
	}

	FTransform NewTransform = DragStartTransform;
	if (bDraggingOnFloor)
	{
		if (!bFloorThresholdPassed)
		{
			const double Threshold = 5.0 * UWidgetLayoutLibrary::GetViewportScale(this);
			if ((ScreenPosition - DragStartScreenPosition).SizeSquared() < Threshold * Threshold)
			{
				return;
			}
			bFloorThresholdPassed = true;
		}
		if (FMath::Abs(RayDirection.Z) < 0.15)
		{
			return;
		}
		const double Distance = (GrabPoint.Z - RayOrigin.Z) / RayDirection.Z;
		if (Distance < 1.0 || Distance > 1000000.0)
		{
			return;
		}
		FVector Offset = RayOrigin + RayDirection * Distance - GrabPoint;
		Offset.Z = 0;
		if (!IsShiftDown() && TranslationGridSize > 0.0f)
		{
			Offset = Offset.GridSnap(TranslationGridSize);
		}
		NewTransform.AddToTranslation(Offset);
	}
	else if (TransformGizmo->GetTransformMode() == ETSAVTransformMode::Rotate)
	{
		const FVector2D PixelDelta = ScreenPosition - DragStartScreenPosition;
		float AngleDegrees = (PixelDelta.X - PixelDelta.Y) * 0.25f;
		if (!IsShiftDown() && RotationGridDegrees > 0.0f)
		{
			AngleDegrees = FMath::GridSnap(AngleDegrees, RotationGridDegrees);
		}
		const FQuat DeltaRotation(DragWorldAxis, FMath::DegreesToRadians(AngleDegrees));
		NewTransform.SetRotation(DeltaRotation * DragStartTransform.GetRotation());
	}
	else
	{
		double AxisParameter = DragStartAxisParameter;
		if (!GetAxisRayParameter(RayOrigin, RayDirection, DragAxisOrigin, DragWorldAxis, AxisParameter))
		{
			return;
		}
		const float AxisDelta = static_cast<float>(AxisParameter - DragStartAxisParameter);
		if (TransformGizmo->GetTransformMode() == ETSAVTransformMode::Translate)
		{
			const float SnappedDelta = !IsShiftDown() && TranslationGridSize > 0.0f ? FMath::GridSnap(AxisDelta, TranslationGridSize) : AxisDelta;
			NewTransform.SetLocation(DragStartTransform.GetLocation() + DragWorldAxis * SnappedDelta);
		}
		else
		{
			FVector Scale = DragStartTransform.GetScale3D();
			const float DeltaScale = AxisDelta / 100.0f;
			const float Step = !IsShiftDown() && ScaleGridSize > 0.0f ? FMath::GridSnap(DeltaScale, ScaleGridSize) : DeltaScale;
			if (Step != 0.0f)
			{
				Scale[DragAxisIndex] = FMath::Max(Scale[DragAxisIndex] + Step, 0.01);
			}
			NewTransform.SetScale3D(Scale);
		}
	}

	if (!NewTransform.ContainsNaN() && !Actor->GetActorTransform().Equals(NewTransform))
	{
		GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->UpdateTransformTransaction(Actor, NewTransform);
	}
}

void ATSAVPlayerController::EndGizmoDrag(const bool bCancel)
{
	if (!bDraggingGizmo || !GetGameInstance())
	{
		return;
	}
	UTSAVCommandSubsystem* Commands = GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	if (bCancel || !DragActor.IsValid())
	{
		Commands->CancelTransformTransaction();
	}
	else
	{
		Commands->EndTransformTransaction(DragActor.Get(), NSLOCTEXT("TSAVPreVis", "GizmoTransformCommand", "Transform Object"));
	}
	bDraggingGizmo = false;
	bDraggingOnFloor = false;
	DragActor = nullptr;
}

bool ATSAVPlayerController::GetCursorRay(FVector& OutOrigin, FVector& OutDirection, FVector2D* OutScreenPosition) const
{
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	if (!GetMousePosition(MouseX, MouseY) || !DeprojectScreenPositionToWorld(MouseX, MouseY, OutOrigin, OutDirection))
	{
		return false;
	}
	if (OutScreenPosition)
	{
		*OutScreenPosition = FVector2D(MouseX, MouseY);
	}
	return true;
}

bool ATSAVPlayerController::GetAxisRayParameter(
	const FVector& RayOrigin,
	const FVector& RayDirection,
	const FVector& AxisOrigin,
	const FVector& AxisDirection,
	double& OutAxisParameter)
{
	const FVector Offset = RayOrigin - AxisOrigin;
	const double RayAxisDot = FVector::DotProduct(RayDirection, AxisDirection);
	const double Denominator = 1.0 - RayAxisDot * RayAxisDot;
	if (FMath::Abs(Denominator) < 0.01)
	{
		return false;
	}
	OutAxisParameter = (FVector::DotProduct(Offset, AxisDirection) - FVector::DotProduct(Offset, RayDirection) * RayAxisDot) / Denominator;
	return true;
}

bool ATSAVPlayerController::IsControlDown() const
{
	return IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
}

void ATSAVPlayerController::HandleSelectionChanged(AActor* SelectedActor)
{
	EndGizmoDrag(true);
	if (LightPanel && !LightPanel->bDocked) LightPanel->Select(EditableSelection(SelectedActor));
	if (TransformGizmo)
	{
		TransformGizmo->SetTargetActor(EditableSelection(SelectedActor));
	}
}

FString ATSAVPlayerController::ExportLightingPatch()
{
	FString Path, Message;
	const bool bOK=TSAVLightTools::WritePatch(GetWorld(),Path,Message);
	if (LightPanel) LightPanel->Report(Message,Path);
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PATCH_%s %s %s"),bOK?TEXT("EXPORTED"):TEXT("ERROR"),*Message,*Path);
	return bOK ? FString(TEXT("TSAV Projects / Lighting    ")) + Message : Message;
}

EMouseCursor::Type ATSAVPlayerController::GetMouseCursor() const
{
	if (IsBlocking()) return EMouseCursor::None;
	if (BoxOverlay || IsRoutingCable() || GetAimPanel()) return EMouseCursor::Crosshairs;
	return Super::GetMouseCursor();
}
