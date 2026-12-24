// Copyright TSAV. All Rights Reserved.
#include "Interaction/TSAVPlayerController.h"

#include "TSAVBlockingPad.h"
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
	static FVector2D Stick(double X,double Y)
	{
		const FVector2D Raw(X,Y);
		const double Size=Raw.Size();
		// A radial dead zone keeps fine diagonal motion continuous across both axes.
		constexpr double DeadZone=.17;
		if (Size<=DeadZone) return FVector2D::ZeroVector;
		return Raw*((FMath::Min(1.,Size)-DeadZone)/((1.-DeadZone)*Size));
	}

	static TSharedRef<SWidget> Overlay(TWeakObjectPtr<UTSAVTimeline> Show,TWeakObjectPtr<ATSAVPlayerController> Player,
		const TAttribute<FText>& PadName)
	{
		const auto FreeCamera=[Player]{return Player.IsValid() && Player->IsBlockingFreeCamera();};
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
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,15,0)
						[SNew(STextBlock).Font(Small).ColorAndOpacity(FLinearColor(.35f,.93f,.85f))
							.Text_Lambda([FreeCamera]{return FText::FromString(FreeCamera()?TEXT("FREE CAM"):TEXT("FOLLOW"));})]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,15,0)
						[SNew(STextBlock).Font(Small).ColorAndOpacity(Soft).Text(PadName)]
					]]]
			+SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(16,0,16,22)
			[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
				[SNew(SBorder).Padding(FMargin(18,10)).BorderImage(Solid).BorderBackgroundColor(Dark)
					[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[SNew(STextBlock).Font(Small).ColorAndOpacity(Soft).Text_Lambda([FreeCamera]{
							return FText::FromString(FreeCamera()
								? TEXT("WASD / Left stick    Walk        Q/E or LB/RB    Turn        Shift / RT    Brisk walk        F / Click right stick    Follow")
								: TEXT("WASD / Left stick    Walk        Mouse / Right stick    Look        Shift / RT    Brisk walk        F / Click right stick    Free cam"));
						})]
						+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[SNew(STextBlock).Font(Small).ColorAndOpacity(Soft).Margin(FMargin(0,5,0,0))
							.Visibility_Lambda([FreeCamera]{return FreeCamera()?EVisibility::HitTestInvisible:EVisibility::Collapsed;})
							.Text(FText::FromString(TEXT("Mouse / Right stick    Aim camera        Arrows / D-pad    Fly        PgUp/PgDn or LT + D-pad Up/Down    Height")))]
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
	FTSAVBlockingPad Pad;
	double Pitch=-17.;
	double ViewPitch=-17.;
	double Distance=390.;
	TSet<FPrimitiveComponentId> Occluders;
	bool bFreeCamera=false;
	static constexpr double ReturnDuration=.25;
	double ReturnRemaining=0.;
	FTransform ReturnFrom=FTransform::Identity;

	void ToggleCamera()
	{
		// Keep the same transient camera and its current frame, even mid-take or mid-blend.
		bFreeCamera=!bFreeCamera;
		Occluders.Reset();
		ReturnFrom=Camera->GetActorTransform();
		ReturnRemaining=bFreeCamera?0.:ReturnDuration;
	}

	void Fly(double Turn,double Tilt,double Forward,double Right,double Lift,double Dt)
	{
		if (Turn==0. && Tilt==0. && Forward==0. && Right==0. && Lift==0.) return;
		FRotator View=Camera->GetActorRotation();
		View.Yaw=FRotator::NormalizeAxis(View.Yaw+Turn);
		View.Pitch=FMath::Clamp(View.Pitch+Tilt,-89.,89.);
		const FVector Travel=View.RotateVector(FVector(Forward,Right,0.))+FVector(0.,0.,Lift);
		const FVector Position=Camera->GetActorLocation()+Travel.GetClampedToMaxSize(1.)*(425.*Dt);
		Camera->SetActorLocationAndRotation(Position,View);
	}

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
		FRotator Direction(ViewPitch,Yaw,0.);
		FVector Position=Target-Direction.Vector()*Distance;
		if (ReturnRemaining>0.)
		{
			ReturnRemaining=FMath::Max(0.,ReturnRemaining-Dt);
			const double Alpha=FMath::SmoothStep(0.,ReturnDuration,ReturnDuration-ReturnRemaining);
			Position=FMath::Lerp(ReturnFrom.GetLocation(),Position,Alpha);
			Direction=FMath::Lerp(ReturnFrom.Rotator(),Direction,Alpha);
		}
		Camera->SetActorLocationAndRotation(Position,Direction);
	}
};

bool ATSAVPlayerController::IsBlockingFreeCamera() const
{
	return Blocking && Blocking->bFreeCamera;
}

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
	const auto PadName=TAttribute<FText>::CreateLambda([Weak=TWeakPtr<FTSAVBlockingControl>(Blocking)]{
		const auto Current=Weak.Pin();
		return Current?FText::FromString(Current->Pad.DeviceName()):FText::GetEmpty();
	});
	Blocking->Overlay=TSAVBlockingView::Overlay(Show,this,PadName);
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
				Blocking->Pad.Reset();
				Blocking->bFocused=false;
			}
			return;
		}
	}
	Blocking->bFocused=true;
	// Read only one source per controller. Combining both paths could fire the
	// same physical button twice, cancelling a camera switch or ending a take.
	auto& Pad=Blocking->Pad;
	Pad.Poll();
	const auto Pressed=[this,&Pad](const FKey& Keyboard,const FKey& Button){
		return WasInputKeyJustPressed(Keyboard) || (Pad.Connected()?Pad.Pressed(Button):WasInputKeyJustPressed(Button));
	};
	const auto PadAxis=[this,&Pad](const FKey& Key)->double{
		return Pad.Connected()?Pad.Axis(Key):PlayerInput->GetRawKeyValue(Key);
	};
	if (Pressed(EKeys::Escape,EKeys::Gamepad_FaceButton_Right))
	{
		EndBlocking();
		return;
	}
	if (Show->RecordingMovement() && Pressed(EKeys::BackSpace,EKeys::Gamepad_FaceButton_Left))
		Show->EndMovement(false);
	else if (!Show->RecordingMovement() && Pressed(EKeys::Home,EKeys::Gamepad_FaceButton_Top))
		Show->Seek(Show->TakeStart());
	else if (Pressed(EKeys::R,EKeys::Gamepad_FaceButton_Bottom))
	{
		if (Show->RecordingMovement()) Show->EndMovement();
		else Show->BeginMovement();
	}

	if (Pressed(EKeys::F,EKeys::Gamepad_RightThumbstick))
		Blocking->ToggleCamera();

	const double Dt=FMath::Clamp(double(DeltaTime),0.,.1);
	const FVector2D Look=TSAVBlockingView::Stick(PadAxis(EKeys::Gamepad_RightX),PadAxis(EKeys::Gamepad_RightY));
	const double Turn=PlayerInput->GetRawKeyValue(EKeys::MouseX)*.115+Look.X*150.*Dt;
	const double Tilt=PlayerInput->GetRawKeyValue(EKeys::MouseY)*.095+Look.Y*95.*Dt;
	double PerformerTurn=Turn;
	if (Blocking->bFreeCamera)
	{
		const auto Down=[this,&Pad](const FKey& Key){
			return Key.IsGamepadKey() && Pad.Connected()?Pad.Down(Key):IsInputKeyDown(Key);
		};
		const bool bTurnLeft=Down(EKeys::Q) || Down(EKeys::Gamepad_LeftShoulder);
		const bool bTurnRight=Down(EKeys::E) || Down(EKeys::Gamepad_RightShoulder);
		PerformerTurn=(int32(bTurnRight)-int32(bTurnLeft))*120.*Dt;

		const auto Axis=[&Down](const FKey& Positive,const FKey& Negative){
			return int32(Down(Positive))-int32(Down(Negative));
		};
		const bool bLift=PadAxis(EKeys::Gamepad_LeftTriggerAxis)>.3;
		const int32 DPad=Axis(EKeys::Gamepad_DPad_Up,EKeys::Gamepad_DPad_Down);
		const int32 FlyForward=Axis(EKeys::Up,EKeys::Down)+(bLift?0:DPad);
		const int32 FlyRight=Axis(EKeys::Right,EKeys::Left)+Axis(EKeys::Gamepad_DPad_Right,EKeys::Gamepad_DPad_Left);
		const int32 FlyUp=Axis(EKeys::PageUp,EKeys::PageDown)+(bLift?DPad:0);
		Blocking->Fly(Turn,Tilt,FlyForward,FlyRight,FlyUp,Dt);
	}
	else Blocking->Pitch=FMath::Clamp(Blocking->Pitch+Tilt,-65.,7.);

	// A take always receives performer-relative movement, independent of the shot.
	const double Yaw=FRotator::NormalizeAxis(Show->PerformerPose().Rotator().Yaw+PerformerTurn);
	const FVector2D Move=TSAVBlockingView::Stick(PadAxis(EKeys::Gamepad_LeftX),PadAxis(EKeys::Gamepad_LeftY));
	const double Forward=Move.Y+int32(IsInputKeyDown(EKeys::W))-int32(IsInputKeyDown(EKeys::S));
	const double Right=Move.X+int32(IsInputKeyDown(EKeys::D))-int32(IsInputKeyDown(EKeys::A));
	const double Brisk=IsShiftDown()?1.:FMath::Clamp(PadAxis(EKeys::Gamepad_RightTriggerAxis),0.,1.);
	const FVector Local=FVector(Forward,Right,0).GetClampedToMaxSize(1.);
	const FVector Direction=FRotator(0,Yaw,0).RotateVector(Local);
	Show->MovePerformer(Direction*((136.+96.*Brisk)*Dt),Yaw);
	if (!Blocking->bFreeCamera) Blocking->Follow(*World,Show->PerformerPose(),Dt);
}
