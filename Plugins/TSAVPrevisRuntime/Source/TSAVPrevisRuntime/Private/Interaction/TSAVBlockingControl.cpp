// Copyright TSAV. All Rights Reserved.
#include "Interaction/TSAVPlayerController.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerInput.h"
#include "Interaction/TSAVEditPawn.h"
#include "Interaction/TSAVTransformGizmoActor.h"
#include "Misc/App.h"
#include "Scene/TSAVPreviewExposure.h"
#include "Styling/CoreStyle.h"
#include "Timeline/TSAVTimeline.h"
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVMainWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVBlockingView
{
	static FVector2D Stick(const UPlayerInput& Input,const FKey& X,const FKey& Y)
	{
		const FVector2D Raw(Input.GetRawKeyValue(X),Input.GetRawKeyValue(Y));
		const double Size=Raw.Size();
		// A radial dead zone keeps fine diagonal motion continuous across both axes.
		constexpr double DeadZone=.17;
		if (Size<=DeadZone) return FVector2D::ZeroVector;
		return Raw*((FMath::Min(1.,Size)-DeadZone)/((1.-DeadZone)*Size));
	}

	static TSharedRef<SWidget> Overlay(TWeakObjectPtr<UTSAVTimeline> Show)
	{
		const FLinearColor Dark(.008f,.018f,.033f,.97f), Text(.91f,.95f,1.f), Soft(.62f,.75f,.87f);
		const FLinearColor Teal(.015f,.21f,.22f), Red(.66f,.028f,.05f);
		const auto* Solid=FCoreStyle::Get().GetBrush("WhiteBrush");
		const auto Bold=FCoreStyle::GetDefaultFontStyle("Bold",12);
		const auto Small=FCoreStyle::GetDefaultFontStyle("Bold",10);
		return SNew(SOverlay).Visibility(EVisibility::HitTestInvisible)
			+SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(16,22,16,0)
			[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
				[SNew(SBorder).Padding(0).BorderImage(Solid).BorderBackgroundColor(Dark)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth()
						[SNew(SBorder).Padding(FMargin(14,10)).BorderImage(Solid)
							.BorderBackgroundColor_Lambda([Show,Red,Teal]{
								return FSlateColor(Show.IsValid() && Show->RecordingMovement() ? Red : Teal);
							})
							[SNew(STextBlock).ColorAndOpacity(Text).Font(Bold)
								.Text_Lambda([Show]{return FText::FromString(Show.IsValid() && Show->RecordingMovement()
									? TEXT("REC   /   BLOCKING") : TEXT("BLOCKING"));})]]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16,0)
						[SNew(SBox).MaxDesiredWidth(310)
							[SNew(STextBlock).Font(Bold).ColorAndOpacity(Text).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
								.Text_Lambda([Show]{return Show.IsValid()?FText::FromString(Show->PerformerName()):FText::GetEmpty();})]]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,15,0)
						[SNew(STextBlock).Font(Bold).ColorAndOpacity(Soft)
							.Text_Lambda([Show]{return Show.IsValid()?FText::FromString(Show->Format(Show->Position())):FText::GetEmpty();})]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[SNew(STextBlock).Font(Small).ColorAndOpacity(FLinearColor(1.f,.55f,.15f))
							.Text_Lambda([Show]{return Show.IsValid() && Show->Armed(false)?FText::FromString(TEXT("MIDI OUT   ")):FText::GetEmpty();})]
					]]]
			+SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(16,0,16,22)
			[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
				[SNew(SBorder).Padding(FMargin(18,10)).BorderImage(Solid).BorderBackgroundColor(Dark)
					[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[SNew(STextBlock).Font(Small).ColorAndOpacity(Soft).Text(FText::FromString(
							TEXT("WASD / Left stick    Walk        Mouse / Right stick    Look        Shift / RT    Brisk walk")))]
						+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,5,0,0)
						[SNew(STextBlock).Font(Bold).ColorAndOpacity(Text).Text_Lambda([Show]{
							return FText::FromString(Show.IsValid() && Show->RecordingMovement()
								? TEXT("R / A    Keep take        Backspace / X    Discard take        Esc / B    Keep and return")
								: TEXT("R / A    Record        Home / Y    Rewind        Esc / B    Return to timeline"));
						})]
					]]];
	}
}

// Kept outside project state. No edit pawn or switcher camera is moved to follow the actor.
struct FTSAVBlockingControl
{
	FGuid Id;
	TWeakObjectPtr<ACameraActor> Camera;
	TWeakObjectPtr<AActor> PreviousView;
	TSharedPtr<SWidget> Overlay;
	ESlateVisibility PreviousUI=ESlateVisibility::Visible;
	ESlateVisibility PreviousPanel=ESlateVisibility::Collapsed;
	bool bCursor=true, bClick=true, bHover=true;
	bool bFocused=false;
	double Pitch=-17.;
	double ViewPitch=-17.;
	double Distance=390.;
	TSet<FPrimitiveComponentId> Occluders;

	void Follow(UWorld& World,const FTransform& Pose,double Dt)
	{
		const FVector Target=Pose.GetLocation()+FVector(0,0,94);
		const double Yaw=Pose.Rotator().Yaw;
		constexpr double Full=390., Minimum=300.;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(TSAVBlockingCamera),false,Camera.Get());
		FHitResult Hit;
		const auto Clearance=[&](double Angle){
			const FVector End=Target-FRotator(Angle,Yaw,0.).Vector()*Full;
			if (World.SweepSingleByChannel(Hit,Target,End,FQuat::Identity,ECC_Camera,FCollisionShape::MakeSphere(9.f),Query))
				return FMath::Max(0.,double(Hit.Distance)-4.);
			return Full;
		};
		// Rise over nearby scenery before compromising the view of the entire performer.
		double Desired=Pitch;
		if (Clearance(Pitch)<Minimum)
		{
			for (double Higher : {-36.,-52.,-65.})
				if (Higher<Pitch && Clearance(Higher)>=Minimum) {Desired=Higher;break;}
		}
		ViewPitch=Dt>0 ? FMath::FInterpTo(ViewPitch,Desired,Dt,9.) : Desired;
		Occluders.Reset();
		double Limit=Clearance(ViewPitch);
		// A lectern, wall, or drape can leave no room for the camera. Cut away only
		// the intersecting components for this viewport, preserving other cameras.
		for (int32 I=0; Limit<Minimum && I<12; ++I)
		{
			auto* Component=Hit.GetComponent();
			if (!Component) break;
			Occluders.Add(Component->GetPrimitiveSceneId());
			Query.AddIgnoredComponent(Component);
			Limit=Clearance(ViewPitch);
		}
		Distance=FMath::Clamp(FMath::FInterpTo(Distance,Full,Dt,5.),Minimum,FMath::Max(Minimum,Limit));
		const FRotator Direction(ViewPitch,Yaw,0.);
		Camera->SetActorLocationAndRotation(Target-Direction.Vector()*Distance,Direction);
	}
};

void ATSAVPlayerController::UpdateHiddenComponents(const FVector& ViewLocation,TSet<FPrimitiveComponentId>& Hidden)
{
	Super::UpdateHiddenComponents(ViewLocation,Hidden);
	if (Blocking && GetViewTarget()==Blocking->Camera.Get()) Hidden.Append(Blocking->Occluders);
}

bool ATSAVPlayerController::BeginBlocking(FGuid Id)
{
	if (IsBlocking() || !IsLocalController() || !GetWorld() || IsRoutingCable() || bDraggingGizmo ||
		(MainWidget && MainWidget->IsExportingImage())) return false;
	auto* Viewport=GetWorld()->GetGameViewport();
	auto* Show=GetWorld()->GetSubsystem<UTSAVTimeline>();
	if (!Viewport || !Show || !Id.IsValid()) return false;

	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags|=RF_Transient;
	Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* FollowCamera=GetWorld()->SpawnActor<ACameraActor>(Spawn);
	if (!FollowCamera) return false;
	if (!Show->ControlPerformer(Id)) {FollowCamera->Destroy();return false;}
	auto* Lens=FollowCamera->GetCameraComponent();
	Lens->SetFieldOfView(75.f);
	Lens->SetConstraintAspectRatio(false);
	Lens->PostProcessSettings.bOverride_AutoExposureBias=true;
	Lens->PostProcessSettings.AutoExposureBias=TSAVPreview::StageExposureEV;

	Blocking=MakeShared<FTSAVBlockingControl>();
	Blocking->Id=Id;
	Blocking->PreviousView=GetViewTarget();
	Blocking->Camera=FollowCamera;
	Blocking->bCursor=bShowMouseCursor;
	Blocking->bClick=bEnableClickEvents;
	Blocking->bHover=bEnableMouseOverEvents;
	NavigationDrag=ENavigationDrag::None;
	EndLightBox(true);
	if (auto* Aim=GetAimPanel()) Aim->CancelAim();
	UpdateAimFeedback(nullptr);
	if (TransformGizmo) TransformGizmo->SetTargetActor(nullptr);
	if (auto* Editor=Cast<ATSAVEditPawn>(GetPawn())) Editor->StopFlying();
	if (MainWidget)
	{
		Blocking->PreviousUI=MainWidget->GetVisibility();
		MainWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (LightPanel && LightPanel->IsInViewport())
	{
		Blocking->PreviousPanel=LightPanel->GetVisibility();
		LightPanel->SetVisibility(ESlateVisibility::Collapsed);
	}

	Blocking->Follow(*GetWorld(),Show->PerformerPose(),0.);
	SetViewTarget(FollowCamera);
	Blocking->Overlay=TSAVBlockingView::Overlay(Show);
	Viewport->AddViewportWidgetContent(Blocking->Overlay.ToSharedRef(),210);
	FlushPressedKeys();
	bShowMouseCursor=false;
	bEnableClickEvents=false;
	bEnableMouseOverEvents=false;
	if (!FApp::IsUnattended() && FSlateApplication::IsInitialized())
	{
		// The request may originate in a detached timeline on another display.
		if (auto Window=Viewport->GetWindow())
		{
			if (Window->IsWindowMinimized()) Window->Restore();
			Window->BringToFront(true);
		}
		SetInputMode(FInputModeGameOnly());
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	return true;
}

void ATSAVPlayerController::EndBlocking(bool bReopen)
{
	if (!IsBlocking()) return;
	const auto Previous=MoveTemp(Blocking);
	auto* World=GetWorld();
	auto* Viewport=World?World->GetGameViewport():nullptr;
	if (auto* Show=World?World->GetSubsystem<UTSAVTimeline>():nullptr; Show && Show->ControlledId()==Previous->Id)
	{
		if (Show->RecordingMovement()) Show->EndMovement();
		Show->LeavePerformer();
	}
	if (Viewport && Previous->Overlay) Viewport->RemoveViewportWidgetContent(Previous->Overlay.ToSharedRef());
	if (MainWidget) MainWidget->SetVisibility(Previous->PreviousUI);
	if (LightPanel && LightPanel->IsInViewport()) LightPanel->SetVisibility(Previous->PreviousPanel);
	if (World && !World->bIsTearingDown && Previous->Camera.IsValid())
	{
		if (GetViewTarget()==Previous->Camera.Get())
			SetViewTarget(Previous->PreviousView.IsValid()?Previous->PreviousView.Get():GetPawn());
		Previous->Camera->Destroy();
	}
	bShowMouseCursor=Previous->bCursor;
	bEnableClickEvents=Previous->bClick;
	bEnableMouseOverEvents=Previous->bHover;
	FlushPressedKeys();
	if (!Viewport || World->bIsTearingDown) return;
	if (!FApp::IsUnattended() && FSlateApplication::IsInitialized())
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
		FSlateApplication::Get().ReleaseAllPointerCapture();
	}
	if (bReopen && MainWidget && !MainWidget->IsModalOpen())
		MainWidget->LightingAction(ETSAVMenuAction::OpenTimeline);
}

void ATSAVPlayerController::UpdateBlocking(float DeltaTime)
{
	auto* World=GetWorld();
	auto* Viewport=World?World->GetGameViewport():nullptr;
	auto* Show=World?World->GetSubsystem<UTSAVTimeline>():nullptr;
	if (!Show || !Viewport || !PlayerInput || !Blocking->Camera.IsValid() ||
		Show->ControlledId()!=Blocking->Id || GetViewTarget()!=Blocking->Camera.Get() ||
		(MainWidget && MainWidget->IsModalOpen()))
	{
		EndBlocking(false);
		return;
	}
	if (!FApp::IsUnattended() && FSlateApplication::IsInitialized())
	{
		const auto& App=FSlateApplication::Get();
		if (!App.IsActive() || App.GetActiveTopLevelRegularWindow()!=Viewport->GetWindow())
		{
			// Do not record unattended movement or interpret shortcuts in another desk.
			if (Blocking->bFocused)
			{
				if (Show->RecordingMovement()) Show->EndMovement();
				FlushPressedKeys();
				Blocking->bFocused=false;
			}
			return;
		}
	}
	Blocking->bFocused=true;
	if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right))
	{
		EndBlocking();
		return;
	}
	if (Show->RecordingMovement() && (WasInputKeyJustPressed(EKeys::BackSpace) || WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Left)))
		Show->EndMovement(false);
	else if (!Show->RecordingMovement() && (WasInputKeyJustPressed(EKeys::Home) || WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top)))
		Show->Seek(Show->TakeStart());
	else if (WasInputKeyJustPressed(EKeys::R) || WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom))
	{
		if (Show->RecordingMovement()) Show->EndMovement();
		else Show->BeginMovement();
	}

	const double Dt=FMath::Clamp(double(DeltaTime),0.,.1);
	const FVector2D Look=TSAVBlockingView::Stick(*PlayerInput,EKeys::Gamepad_RightX,EKeys::Gamepad_RightY);
	const double Turn=PlayerInput->GetRawKeyValue(EKeys::MouseX)*.115+Look.X*150.*Dt;
	const double Tilt=PlayerInput->GetRawKeyValue(EKeys::MouseY)*.095+Look.Y*95.*Dt;
	Blocking->Pitch=FMath::Clamp(Blocking->Pitch+Tilt,-65.,7.);
	const double Yaw=FRotator::NormalizeAxis(Show->PerformerPose().Rotator().Yaw+Turn);
	const FVector2D Move=TSAVBlockingView::Stick(*PlayerInput,EKeys::Gamepad_LeftX,EKeys::Gamepad_LeftY);
	const double Forward=Move.Y+int32(IsInputKeyDown(EKeys::W))-int32(IsInputKeyDown(EKeys::S));
	const double Right=Move.X+int32(IsInputKeyDown(EKeys::D))-int32(IsInputKeyDown(EKeys::A));
	const double Brisk=IsShiftDown()?1.:FMath::Clamp(double(GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis)),0.,1.);
	const FVector Local=FVector(Forward,Right,0).GetClampedToMaxSize(1.);
	const FVector Direction=FRotator(0,Yaw,0).RotateVector(Local);
	Show->MovePerformer(Direction*((136.+96.*Brisk)*Dt),Yaw);
	Blocking->Follow(*World,Show->PerformerPose(),Dt);
}
