// Copyright TSAV. All Rights Reserved.
#include "TSAVSwitcherCamera.h"

#include "Core/TSAVUnits.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Interaction/TSAVCameraPreferences.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Timeline/TSAVTimeline.h"
#include "TSAVDialogStyle.h"
#include "TSAVMultiview.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVSwitcherWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "Video/TSAVCameraActor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#if !UE_BUILD_SHIPPING
#include "Components/SceneCaptureComponent2D.h"
#include "EngineUtils.h"
#include "Scene/TSAVEventBuilder.h"
#endif

namespace TSAVSwitch
{
	namespace Camera
	{
		static const FLinearColor Teal(.011f,.225f,.216f), Red(.62f,.034f,.068f), Green(.32f,.96f,.76f);
		static FSlateFontInfo Typeface(int32 Size=10) {return FCoreStyle::GetDefaultFontStyle("Bold",Size);}

		static bool CanDrive(const ATSAVCameraActor* Cam)
		{
			if (!IsValid(Cam) || Cam->IsActorBeingDestroyed() || !Cam->bEnableVideoOutput) return false;
			const auto* Id=Cam->FindComponentByClass<UTSAVSceneObjectComponent>();
			return Id && !Id->bLocked;
		}

		// Bias the sticks toward fine adjustments near the center. Lens motion
		// is proportional to the current value so telephoto shots are usable.
		static double Axis(double Value,double Dead)
		{
			const double Amount=FMath::Max(0.,FMath::Abs(Value)-Dead)/(1.-Dead);
			return FMath::Sign(Value)*Amount*(.2+.8*Amount);
		}

		static bool Drive(FTSAVCameraKey& Key,const FTSAVCameraPreferences& Pref,double Dt,
			double RX,double RY,double LX,double LY,double LT,double RT)
		{
			if (Pref.bSwapLeft) Swap(LX,LY);
			const double Pan=Axis(RX,Pref.Dead), Tilt=Axis(RY,Pref.Dead), Zoom=Axis(LY,Pref.Dead), Iris=Axis(LX,Pref.Dead);
			const double Focus=Axis(RT,.07)-Axis(LT,.07);
			if (!(Pan || Tilt || Zoom || Iris || Focus)) return false;
			Key.Pan+=Pan*85.*Pref.Pan*Dt;
			Key.Tilt+=Tilt*(Pref.bInvertTilt?-56.:56.)*Pref.Tilt*Dt;
			Key.Focal*=FMath::Exp2(Zoom*1.5*Pref.Zoom*Dt);
			Key.Aperture*=FMath::Exp2(Iris*Pref.Iris*Dt);
			Key.Focus*=FMath::Exp2(Focus*(Pref.bReverseFocus?-2.:2.)*Pref.Focus*Dt);
			return true;
		}

		// This is a private view of a camera texture, not another bus route.
		class SIsolatedFeed final : public SLeafWidget
		{
		public:
			SLATE_BEGIN_ARGS(SIsolatedFeed) {}
				SLATE_ATTRIBUTE(TWeakObjectPtr<ATSAVCameraActor>, Source)
				SLATE_ATTRIBUTE(bool, Paused)
			SLATE_END_ARGS()

			void Construct(const FArguments& Args)
			{
				Source=Args._Source;
				Paused=Args._Paused;
				Brush.DrawAs=ESlateBrushDrawType::Image;
				SetCanTick(true);
			}
			virtual void Tick(const FGeometry& Geometry,double Time,float Delta) override
			{
				SLeafWidget::Tick(Geometry,Time,Delta);
				if (Paused.Get()) return;
				auto* Cam=Source.Get().Get();
				auto* Texture=Cam?Cam->GetTSAVVideoTexture():nullptr;
				if (Texture!=HeldTexture.Get())
				{
					HeldTexture.Reset(Texture);
					Brush.SetResourceObject(Texture);
				}
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			virtual FVector2D ComputeDesiredSize(float) const override
			{
				const auto* Cam=Source.Get().Get();
				if (!Cam) return FVector2D(320,180);
				return FVector2D(FMath::Max(1,Cam->OutputResolution.X),FMath::Max(1,Cam->OutputResolution.Y));
			}
			virtual int32 OnPaint(const FPaintArgs&,const FGeometry& Geometry,const FSlateRect&,FSlateWindowElementList& Elements,
				int32 Layer,const FWidgetStyle&,bool) const override
			{
				if (HeldTexture.IsValid())
					FSlateDrawElement::MakeBox(Elements,Layer,Geometry.ToPaintGeometry(),&Brush,ESlateDrawEffect::IgnoreTextureAlpha);
				return Layer;
			}
		private:
			TAttribute<TWeakObjectPtr<ATSAVCameraActor>> Source;
			TAttribute<bool> Paused;
			TStrongObjectPtr<UTexture> HeldTexture;
			FSlateBrush Brush;
		};
	}

	// Unlike SWidget::Tick, the input processor still ticks when a detached
	// tab is removed from the window. Finish the owned take on that same frame.
	struct SCameraDesk::FPadGuard final : IInputProcessor
	{
		TWeakPtr<SCameraDesk> Panel;
		struct FSample { float Value=0; double Time=0; };
		TMap<FKey,FSample> Axes;
		FInputDeviceId Device;
		double LastEvent=0;
		bool bFocusPressed=false;
		int32 CameraStep=0;
		void Clear() {Axes.Reset();LastEvent=0;bFocusPressed=false;CameraStep=0;}
		float Axis(const FKey& Input) const
		{
			// Slate normally repeats held axes. Expire each axis independently
			// so a lost release cannot keep moving a lens or head.
			const auto* Sample=Axes.Find(Input);
			return Sample && FPlatformTime::Seconds()-Sample->Time<.18?Sample->Value:0.f;
		}
		explicit FPadGuard(TSharedRef<SCameraDesk> InPanel):Panel(InPanel){}
		virtual void Tick(float Delta,FSlateApplication& App,TSharedRef<ICursor>) override
		{
			if (auto LivePanel=Panel.Pin()) LivePanel->UpdatePad(App,Delta);
		}
		bool Consumes(FSlateApplication& App,const FKey& Input) const
		{
			const auto Desk=Panel.Pin();
			// Recheck on each event. Input can arrive between a window or tab
			// change and the next processor tick.
			return Input.IsGamepadKey() && Desk && Desk->bOperating && Desk->Focused(App) && Desk->Ready();
		}
		virtual bool HandleKeyDownEvent(FSlateApplication& App,const FKeyEvent& Event) override
		{
			if(!Consumes(App,Event.GetKey()))return false;
			const auto Desk=Panel.Pin();
			if (!Desk || Desk->bSuspended || Desk->Pad.Connected() || FTSAVCameraPreferences::Get().Slot>=0 ||
				App.AnyMenusVisible() || Event.IsRepeat() || (!Axes.IsEmpty() && Event.GetInputDeviceId()!=Device)) return true;
			if (Event.GetKey()==EKeys::Gamepad_RightThumbstick && !Axes.IsEmpty()) bFocusPressed=true;
			// A Slate-only pad can send the first button before any stick event.
			if (!Desk->bTake)
			{
				if (Event.GetKey()==EKeys::Gamepad_DPad_Up) CameraStep=1;
				if (Event.GetKey()==EKeys::Gamepad_DPad_Down) CameraStep=-1;
			}
			return true;
		}
		virtual bool HandleKeyUpEvent(FSlateApplication& App,const FKeyEvent& Event) override {return Consumes(App,Event.GetKey());}
		virtual bool HandleAnalogInputEvent(FSlateApplication& App,const FAnalogInputEvent& Event) override
		{
			const auto Input=Event.GetKey();
			if (!Consumes(App,Input)) return false;
			const auto Desk=Panel.Pin();
			if (!Desk || Desk->bSuspended || Desk->Pad.Connected() || FTSAVCameraPreferences::Get().Slot>=0 || App.AnyMenusVisible()) return true;
			if (Input!=EKeys::Gamepad_LeftX && Input!=EKeys::Gamepad_LeftY &&
				Input!=EKeys::Gamepad_RightX && Input!=EKeys::Gamepad_RightY &&
				Input!=EKeys::Gamepad_LeftTriggerAxis && Input!=EKeys::Gamepad_RightTriggerAxis) return true;
			const auto Value=Event.GetAnalogValue();
			if (!FMath::IsFinite(Value)) return true;
			if (Device!=Event.GetInputDeviceId())
			{
				if (FMath::Abs(Value)<.07f && !Axes.IsEmpty()) return true;
				Clear();
				Device=Event.GetInputDeviceId();
			}
			LastEvent=FPlatformTime::Seconds();
			Axes.Add(Input,FSample{FMath::Clamp(Value,-1.f,1.f),LastEvent});
			return true;
		}
	};

	void SCameraDesk::Construct(const FArguments& Args)
	{
		Router=Args._Owner->Router;
		Show=Args._Owner->GetWorld()->GetSubsystem<UTSAVTimeline>();
		History=Args._Owner->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		const auto* Local=Args._Owner->GetOwningLocalPlayer();
		auto* Selection=Local?Local->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
		CameraSelection=Args._Owner->Selection;
		if (CameraSelection)
		{
			CameraSelection->Desk=SharedThis(this);
			if (CameraSelection->Input.IsValid()) SelectInput(CameraSelection->Input);
		}
		if (!Target.IsValid()) SelectAvailable(Selection?Cast<ATSAVCameraActor>(Selection->GetPrimarySelection()):nullptr);

		ChildSlot[SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)[Strip()]
			+SVerticalBox::Slot().FillHeight(1)
				[SNew(SBox).Visibility_Lambda([this]{return bOperating?EVisibility::Collapsed:EVisibility::Visible;})[Args._Routing.Widget]]
			+SVerticalBox::Slot().FillHeight(1).Padding(0,8,0,0)
				[SNew(SBox).Visibility_Lambda([this]{return bOperating?EVisibility::Visible:EVisibility::Collapsed;})[Monitor()]]];

#if !UE_BUILD_SHIPPING
		if (FApp::IsUnattended())
		{
			FTSAVCameraKey Test;
			FTSAVCameraPreferences Pref;
			check(!Camera::Drive(Test,Pref,.1,.12,-.1,.1,.13,.05,.02));
			check(Camera::Drive(Test,Pref,.1,1.,-.7,.8,.87,0.,.8));
			check(Test.Pan>0 && Test.Tilt<0 && Test.Focal>35 && Test.Aperture>2.8 && Test.Focus>1000);
			Pref.bInvertTilt=Pref.bSwapLeft=Pref.bReverseFocus=true;
			Test=FTSAVCameraKey();
			check(Camera::Drive(Test,Pref,.1,0.,1.,-.6,.5,1.,0.));
			check(Test.Pan==0 && Test.Tilt<0 && Test.Focal<35 && Test.Aperture>2.8 && Test.Focus>1000);
			UE_LOG(LogTemp,Display,TEXT("TSAV_SWITCHER_PAD_PASS pan=1 tilt=1 zoom=1 iris=1 focus=1"));
			// Simulate analog events only in the unattended demo room. The
			// guard is local, never registered with Slate or real hardware.
			if (FParse::Param(FCommandLine::Get(),TEXT("TSAVSwitchView")) &&
				FParse::Param(FCommandLine::Get(),TEXT("TSAVCameraControlQA")) && Ready())
			{
				if (FParse::Param(FCommandLine::Get(),TEXT("TSAVLecternQA")))
				{
					// The Conference detail camera is aimed at the lectern by
					// the builder. Keep its real mount, framing and scene geometry.
					SelectAvailable();
					check(Ready() && !Target->IsPTZ() && Target->CameraLabel.ToString().StartsWith(TEXT("CAM 2 |")));
					FTSAVCameraKey Shot;
					Target->CaptureCameraKey(Shot);
					Shot.Focal=250;
					Shot.Focus=100;
					Target->ApplyCameraKey(Shot);
					for (TActorIterator<ATSAVEventScenery> It(Target->GetWorld());It;++It)
					{
						if (It->GetSettings().Kind!=ETSAVEventPiece::Lectern) continue;
						const FVector Center=It->GetActorTransform().TransformPosition(FVector(0,0,100));
						ReviewLecternCm=FVector::Distance(Target->GetSceneCaptureComponent()->GetComponentLocation(),Center);
						break;
					}
					check(ReviewLecternCm>150 && Target->FocalLengthMm==250 && Target->FocusDistanceCm==100);
				}
				bOperating=true;
				SetMonitor(true);
				Guard=MakeShared<FPadGuard>(SharedThis(this));
				ReviewFrame=1;
				ReviewProgram=Router->GetBusInputId(TEXT("Program"));
				ReviewPreview=Router->GetBusInputId(TEXT("Preview"));
				if (ReviewLecternCm==0)
				{
					FTSAVCameraKey Initial;
					Target->CaptureCameraKey(Initial);
					FTSAVCameraKey Lost=Initial;
					Lost.Pan=115;
					Target->ApplyCameraKey(Lost);
					FrameStage();
					check(FMath::Abs(Target->PanDegrees-115)>5);
					Target->ApplyCameraKey(Initial);
				}
				Feedback.Reset();
				ReviewFocal=Target->FocalLengthMm;
				UE_LOG(LogTemp,Display,TEXT("TSAV_CAMERA_MONITOR_PASS camera=%s"),*Target->CameraId.ToString());
			}
		}
#endif
	}

	SCameraDesk::~SCameraDesk()
	{
		Operate(false);
	}

	void SCameraDesk::Choose(ATSAVCameraActor* Cam,FGuid Id)
	{
		if (bTake || (Target.Get()==Cam && InputId==Id)) return;
		if (bOperating)
		{
			SetMonitor(false);
			Guard->Clear();
		}
		Commit();
		Target=Cam;
		SetAutoFocus(false);
		InputId=Id;
		if (CameraSelection) CameraSelection->Input=Id;
		Feedback.Reset();
		if (!Ready()) Operate(false);
		else if (bOperating && !bSuspended) SetMonitor(true);
	}

	void SCameraDesk::SelectAvailable(ATSAVCameraActor* Preferred)
	{
		if (!Router.IsValid()) return;
		const FGuid Preview=Router->GetBusInputId(TEXT("Preview"));
		ATSAVCameraActor* Best=nullptr;
		FGuid Id;
		for (const auto& Source:Router->Inputs)
		{
			if (Source.Kind!=ETSAVVideoInputKind::CameraFeed) continue;
			auto* Cam=Cast<ATSAVCameraActor>(Source.ProviderActor.Get());
			if (!IsValid(Cam)) continue;
			if (Cam==Preferred) {Choose(Cam,Source.InputId);return;}
			if (!Best || Source.InputId==Preview) {Best=Cam; Id=Source.InputId;}
		}
		Choose(Best,Id);
	}

	void SCameraDesk::Cue(FGuid Input)
	{
		// Manual Preview selection can nominate the next shot. Never move
		// control to a different camera while the operator is driving.
		if (!bOperating) SelectInput(Input);
	}

	void SCameraDesk::SelectInput(FGuid Input)
	{
		if (bTake || !Router.IsValid()) return;
		for (const auto& Source:Router->Inputs)
			if (Source.InputId==Input && Source.Kind==ETSAVVideoInputKind::CameraFeed)
			{
				auto* Cam=Cast<ATSAVCameraActor>(Source.ProviderActor.Get());
				if (IsValid(Cam) && (!bOperating || Camera::CanDrive(Cam))) Choose(Cam,Input);
				return;
			}
	}

	void SCameraDesk::StepCamera(int32 Direction)
	{
		if (!bOperating || bTake || !Router.IsValid()) return;
		const auto Feeds=TSAVMultiview::OrderedInputs(*Router.Get());
		const int32 Start=Feeds.IndexOfByPredicate([this](const auto* Feed){return Feed->InputId==InputId;});
		if (Start==INDEX_NONE) return;
		for (int32 N=1;N<Feeds.Num();++N)
		{
			const auto& Feed=*Feeds[(Start+N*Direction+Feeds.Num())%Feeds.Num()];
			auto* Cam=Cast<ATSAVCameraActor>(Feed.ProviderActor.Get());
			if (Cam!=Target.Get() && Camera::CanDrive(Cam)) {Choose(Cam,Feed.InputId);return;}
		}
	}

	bool SCameraDesk::OwnsTake() const
	{
		return bTake && Show.IsValid() && Target.IsValid() && Show->RecordingCamera() &&
			Show->RecordingCameraId()==Target->CameraId;
	}

	bool SCameraDesk::Ready() const
	{
		if (!Router.IsValid() || !Target.IsValid() || !Show.IsValid()) return false;
		return Camera::CanDrive(Target.Get()) && !Show->Chase() &&
			!Show->ControlledId().IsValid() && ((!Show->Playing() && !Show->RecordingCamera()) || OwnsTake());
	}

	bool SCameraDesk::HasInput() const
	{
		return Target.IsValid() && Router.IsValid() && Router->Inputs.ContainsByPredicate([this](const FTSAVVideoInput& Source){
			return Source.Kind==ETSAVVideoInputKind::CameraFeed && Source.InputId==InputId && Source.ProviderActor.Get()==Target.Get();
		});
	}

#if !UE_BUILD_SHIPPING
	void SCameraDesk::VerifyMultiviewControl()
	{
		check(FApp::IsUnattended() && CameraSelection && !bOperating && Ready());
		auto& App=FSlateApplication::Get();
		const auto Page=CameraSelection->Multiview.Pin();
		check(Page && !App.FindWidgetWindow(SharedThis(this)));
		const auto Window=App.FindWidgetWindow(Page.ToSharedRef());
		check(Window && VisibleIn(*Window));
		CameraSelection->Multiview.Reset();
		check(!VisibleIn(*Window));
		CameraSelection->Multiview=Page;

		// The offscreen test window cannot be foreground. Use the same
		// visibility check as Focused() and a local, unregistered pad guard.
		ReviewFrame=1;
		bReviewFocus=VisibleIn(*Window);
		bOperating=true;
		SetMonitor(true);
		Guard=MakeShared<FPadGuard>(SharedThis(this));
		const auto Initial=InputId;
		const auto Program=Router->GetBusInputId(TEXT("Program")),Preview=Router->GetBusInputId(TEXT("Preview"));
		const auto Feeds=TSAVMultiview::OrderedInputs(*Router.Get());
		check(Feeds.Num()>=2);
		const FGuid First=Feeds[0]->InputId,Last=Feeds.Last()->InputId;
		const auto Device=FInputDeviceId::CreateFromInternalId(0);
		auto Press=[this,&App,Device](FKey Key,bool bRepeat=false){
			const FKeyEvent Input(Key,FModifierKeysState(),Device,bRepeat,0,0);
			verify(Guard->HandleKeyDownEvent(App,Input));
			UpdatePad(App,.05f);
			verify(Guard->HandleKeyUpEvent(App,Input));
		};
		CameraSelection->Select(First);
		auto* Previous=Target.Get();
		const float OriginalPan=Previous->PanDegrees;
		CameraSelection->Select(Last);
		check(HasInput() && IsControlling() && InputId==Last && Target.Get()!=Previous);
		FTSAVCameraKey Shot;
		Target->CaptureCameraKey(Shot);
		const FAnalogInputEvent Pan(EKeys::Gamepad_RightX,FModifierKeysState(),Device,false,0,0,Shot.Pan>0?-.6f:.6f);
		verify(Guard->HandleAnalogInputEvent(App,Pan));
		UpdatePad(App,.05f);
		check(Target->PanDegrees!=Shot.Pan && Previous->PanDegrees==OriginalPan);
		Target->ApplyCameraKey(Shot);
		Before.Reset();
		Press(EKeys::Gamepad_DPad_Up);
		check(InputId==First && CameraSelection->Input==First);
		Press(EKeys::Gamepad_DPad_Up,true);
		check(InputId==First);
		Press(EKeys::Gamepad_DPad_Down);
		check(InputId==Last && CameraSelection->Input==Last);
		const auto Order=Router->MultiviewOrder;
		verify(Router->SetMultiviewOrder({Last,First}));
		check(TSAVMultiview::OrderedInputs(*Router.Get())[0]->InputId==Last);
		auto* Identity=Previous->FindComponentByClass<UTSAVSceneObjectComponent>();
		{
			TGuardValue<bool> Locked(Identity->bLocked,true);
			CameraSelection->Select(First);
			Press(EKeys::Gamepad_DPad_Up);
			check(InputId!=First && IsControlling());
		}
		CameraSelection->Select(Last);
		Press(EKeys::Gamepad_DPad_Up);
		check(InputId==First);
		verify(Router->SetMultiviewOrder(Order));
		CameraSelection->Select(Initial);
		check(Program==Router->GetBusInputId(TEXT("Program")) && Preview==Router->GetBusInputId(TEXT("Preview")));
		SetMonitor(false);
		Guard.Reset();
		bOperating=false;
		ReviewFrame=0;
		UE_LOG(LogTemp,Display,TEXT("TSAV_MULTIVIEW_CONTROL_PASS click=1 pan=1 wrap=1 repeat=0 locked=1 order=1 buses=1"));
	}
#endif

	void SCameraDesk::Tick(const FGeometry& Geometry,double Time,float Delta)
	{
		SCompoundWidget::Tick(Geometry,Time,Delta);
#if !UE_BUILD_SHIPPING
		if (ReviewFrame && bOperating && Guard && Target.IsValid() && Router.IsValid())
		{
			auto& App=FSlateApplication::Get();
			const auto Device=FInputDeviceId::CreateFromInternalId(0);
			const auto ClickFocus=[this,&App,Device]{
				const FKeyEvent Click(EKeys::Gamepad_RightThumbstick,FModifierKeysState(),Device,false,0,0);
				verify(Guard->HandleKeyDownEvent(App,Click));
				verify(Guard->HandleKeyUpEvent(App,Click));
			};
			if (ReviewLecternCm>0)
			{
				const FAnalogInputEvent Neutral(EKeys::Gamepad_LeftY,FModifierKeysState(),Device,false,0,0,0.f);
				verify(Guard->HandleAnalogInputEvent(App,Neutral));
				if (ReviewFrame==2) ClickFocus();
				UpdatePad(App,.1f);
				if (ReviewFrame==40)
				{
					// Allow for the front surface of the 48 x 59 cm podium.
					UE_LOG(LogTemp,Display,TEXT("TSAV_LECTERN_FOCUS expected=%.1f measured=%.1f lens=%.1f"),ReviewLecternCm,FocusTarget,Target->FocusDistanceCm);
					check(bAutoFocus && Target->FocalLengthMm==250 && Target->GetTSAVVideoTexture());
					check(FMath::Abs(FocusTarget-ReviewLecternCm)<40 && FMath::Abs(Target->FocusDistanceCm-FocusTarget)<1);
					check(ReviewProgram==Router->GetBusInputId(TEXT("Program")) && ReviewPreview==Router->GetBusInputId(TEXT("Preview")));
					UE_LOG(LogTemp,Display,TEXT("TSAV_CAMERA_LECTERN_PASS camera=2 focal=250 focus=%.1f"),Target->FocusDistanceCm);
				}
				++ReviewFrame;
				return;
			}
			const FAnalogInputEvent Gesture(EKeys::Gamepad_LeftY,FModifierKeysState(),Device,false,0,0,ReviewFocal<70?.65f:-.65f);
			const FKeyEvent Button(EKeys::Gamepad_FaceButton_Bottom,FModifierKeysState(),Device,false,0,0);
			if (ReviewFrame==6)
			{
				bReviewFocus=false;
				check(!Guard->HandleAnalogInputEvent(App,Gesture) && !Guard->HandleKeyDownEvent(App,Button));
				UpdatePad(App,Delta);
				check(bOperating && bSuspended && !bTake && !Show->RecordingCamera() && !Connected());
				check(Show->GetData().CameraTracks.ContainsByPredicate([this](const auto& Track){return Track.Id==Target->CameraId;}));
				const float PausedFocal=Target->FocalLengthMm;
				bReviewFocus=true;
				UpdatePad(App,Delta);
				check(!bSuspended && bOperating && !Connected() && Target->FocalLengthMm==PausedFocal);
			}
			verify(Guard->HandleAnalogInputEvent(App,Gesture));
			check(Guard->HandleKeyDownEvent(App,Button) && Guard->HandleKeyUpEvent(App,Button));
			if(ReviewFrame==2 || ReviewFrame==14) ClickFocus();
			if(ReviewFrame==4 || ReviewFrame==5)
			{
				const FAnalogInputEvent Trigger(EKeys::Gamepad_RightTriggerAxis,FModifierKeysState(),Device,false,0,0,ReviewFrame==4?.7f:0.f);
				verify(Guard->HandleAnalogInputEvent(App,Trigger));
			}
			if (ReviewFrame==1 || ReviewFrame==6) StartTake();
			if (ReviewFrame==3)
			{
				check(OwnsTake());
				const auto RecordingInput=InputId;
				for (const auto* Feed:TSAVMultiview::OrderedInputs(*Router.Get())) SelectInput(Feed->InputId);
				StepCamera(1);
				check(OwnsTake() && InputId==RecordingInput);
			}
			if (ReviewFrame==9 || ReviewFrame==12)
			{
				check(OwnsTake());
				EndTake(ReviewFrame==12);
				check(bOperating && !bSuspended && !bTake && Ready() && Connected());
				StartTake();
				check(OwnsTake());
				if (ReviewFrame==12) UE_LOG(LogTemp,Display,TEXT("TSAV_CAMERA_RESUME_PASS suspend=1 release=1 resume=1 keep=1 cancel=1"));
			}
			UpdatePad(App,Delta);
			if(ReviewFrame==2)check(bAutoFocus);
			if(ReviewFrame==36)
			{
				check(bAutoFocus && FocusTarget>0);
				UE_LOG(LogTemp,Display,TEXT("TSAV_AUTOFOCUS_PASS center=%.1f frame=36"),FocusTarget);
			}
			if(ReviewFrame==4)check(!bAutoFocus);
			if (++ReviewFrame==6)
			{
				check(OwnsTake() && Target->GetTSAVVideoTexture() && Target->FocalLengthMm!=ReviewFocal);
				check(ReviewProgram==Router->GetBusInputId(TEXT("Program")) && ReviewPreview==Router->GetBusInputId(TEXT("Preview")));
				UE_LOG(LogTemp,Display,TEXT("TSAV_CAMERA_FALLBACK_PASS record=1 zoom=1 feed=1 buses=1"));
			}
		}
#endif
		if (Time<NextCheck) return;
		NextCheck=Time+.25;
		if (!Router.IsValid()) {Operate(false);return;}
		if (!HasInput())
		{
			Operate(false);
			SelectAvailable();
		}
	}

	void SCameraDesk::Commit()
	{
		if (Before.IsEmpty()) return;
		const auto* World=Target.IsValid()?Target->GetWorld():nullptr;
		if (History.IsValid() && World && !World->bIsTearingDown)
			History->CommitAppliedActorState(Target.Get(),Before,FText::FromString(TEXT("Adjust camera framing")));
		Before.Reset();
	}

	void SCameraDesk::EndTake(bool bKeep)
	{
		if(!bKeep)SetAutoFocus(false);
		const auto* World=OwnsTake()?Show->GetWorld():nullptr;
		if (World && !World->bIsTearingDown)
		{
			Show->EndCameraMove(bKeep);
			Feedback=Show->Status();
		}
		bTake=false;
	}

	bool SCameraDesk::Connected() const
	{
		return Pad.Connected()?Pad.Centered():FTSAVCameraPreferences::Get().Slot<0 && Guard && !Guard->Axes.IsEmpty();
	}

	void SCameraDesk::StartTake()
	{
		if (!Ready() || !bOperating || bSuspended || !Connected() || bTake || !Focused(FSlateApplication::Get())) return;
		Commit();
		bTake=Show->BeginCameraMove(Target.Get());
		Feedback=bTake?FString():Show->Status();
	}

	void SCameraDesk::SetMonitor(bool bEnable)
	{
		// A camera's own capture request is independent of each router's
		// request, so ending control never disables a live Program feed.
		auto* Cam=Target.Get();
		const auto* World=Cam?Cam->GetWorld():nullptr;
		if (World && !World->bIsTearingDown) Cam->SetTSAVRealtimeCapture(Cam,bEnable);
	}

	void SCameraDesk::Operate(bool bEnable)
	{
		if (bEnable==bOperating || (bEnable && !Ready())) return;
		bOperating=bEnable;
		SetAutoFocus(false);
		bSuspended=false;
		SetMonitor(bEnable);
		Pad.Reset();
		if (bEnable)
		{
			Feedback.Reset();
			Guard=MakeShared<FPadGuard>(SharedThis(this));
			FSlateApplication::Get().RegisterInputPreProcessor(Guard,0);
		}
		else
		{
			if (Guard && FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(Guard);
			Guard.Reset();
			EndTake(true);
			Commit();
		}
	}

	bool SCameraDesk::Focused(FSlateApplication& App) const
	{
#if !UE_BUILD_SHIPPING
		if (ReviewFrame) return bReviewFocus;
#endif
		if (!App.IsActive()) return false;
		const auto Window=App.GetActiveTopLevelRegularWindow();
		return Window && Window->IsVisible() && !Window->IsWindowMinimized() && VisibleIn(*Window);
	}

	bool SCameraDesk::VisibleIn(const SWindow& Window) const
	{
		// Only the active tab has an unbroken visible path to this window.
		// Keep one input processor across both tools, including detached windows.
		const auto Visible=[&Window](const SWidget& Widget){
			if (!Widget.GetVisibility().IsVisible()) return false;
			for (auto Parent=Widget.GetParentWidget();Parent;Parent=Parent->GetParentWidget())
			{
				if (!Parent->GetVisibility().IsVisible()) return false;
				if (Parent.Get()==&Window) return true;
			}
			return false;
		};
		if (Visible(*this)) return true;
		if (!CameraSelection || CameraSelection->Desk.Pin().Get()!=this) return false;
		const auto Page=CameraSelection->Multiview.Pin();
		return Page && Visible(*Page);
	}

	void SCameraDesk::Suspend(bool bPause)
	{
		if (bPause==bSuspended) return;
		bSuspended=bPause;
		Pad.Reset();
		Guard->Clear();
		SetMonitor(!bPause);
		if (bPause)
		{
			EndTake(true);
			Commit();
		}
	}

	void SCameraDesk::SetAutoFocus(bool bOn)
	{
		bAutoFocus=bOn;
		FocusTarget=0;
	}

	void SCameraDesk::FrameStage()
	{
		if(!Ready() || bTake || !bOperating || bSuspended)return;
		Commit();
		Before=Target->CaptureTSAVState();
		SetAutoFocus(false);
		Pad.Reset();
		Guard->Clear();
		if(Target->FrameStageForOperator())
		{
			Commit();
			Feedback=TEXT("Stage framed. Center both sticks before moving.");
		}
		else
		{
			Before.Reset();
			Feedback=TEXT("No visible stage found.");
		}
	}

	void SCameraDesk::UpdatePad(FSlateApplication& App,float Delta)
	{
		if (!bOperating) return;
		// The switcher widget stops ticking while its Multiview tab is active.
		if (!HasInput() || !Show.IsValid())
		{
			Operate(false);
			return;
		}
		Suspend(!Focused(App) || !Ready());
		if (bSuspended) return;
		if (bTake && !OwnsTake()) {bTake=false; Feedback=Show->Status();}
		if (App.AnyMenusVisible()) {Guard->Clear();return;}
		const auto& Pref=FTSAVCameraPreferences::Get();
		Pad.PollCamera(Pref.Slot,Pref.Dead);
		const int32 Step=Pad.Connected()?
			int32(Pad.Pressed(EKeys::Gamepad_DPad_Up))-int32(Pad.Pressed(EKeys::Gamepad_DPad_Down)):
			(Pref.Slot<0?Guard->CameraStep:0);
		Guard->CameraStep=0;
		if (Pad.Connected() || Pref.Slot>=0 || (FPlatformTime::Seconds()-Guard->LastEvent>1. && !App.IsGamepadAttached()))
			Guard->Clear();
		if (Step && !bTake) StepCamera(Step);
		if (!Connected()) {EndTake(true);return;}
		const auto Value=[this](const FKey& Input){return Pad.Connected()?Pad.Axis(Input):Guard->Axis(Input);};
		FTSAVCameraKey Pose;
		Target->CaptureCameraKey(Pose);
		if(Pad.Pressed(EKeys::Gamepad_RightThumbstick) || Guard->bFocusPressed)SetAutoFocus(!bAutoFocus);
		Guard->bFocusPressed=false;
		const float LT=Value(EKeys::Gamepad_LeftTriggerAxis),RT=Value(EKeys::Gamepad_RightTriggerAxis);
		if(bAutoFocus && (LT>.07f || RT>.07f))SetAutoFocus(false);
		const bool bChanged=Camera::Drive(Pose,Pref,FMath::Clamp(double(Delta),0.,.1),
			Value(EKeys::Gamepad_RightX),Value(EKeys::Gamepad_RightY),
			Value(EKeys::Gamepad_LeftX),Value(EKeys::Gamepad_LeftY),LT,RT);
		if(bChanged)
		{
			if(!bTake && Before.IsEmpty())Before=Target->CaptureTSAVState();
			Target->ApplyCameraKey(Pose);
		}
		if(!bAutoFocus)return;
		float Distance=0;
		FocusTarget=Target->ResolveCenterFocus(Distance)?Distance:0;
		if(FocusTarget>0 && FMath::Abs(Pose.Focus-FocusTarget)>.5)
		{
			if(!bTake && Before.IsEmpty())Before=Target->CaptureTSAVState();
			Target->CaptureCameraKey(Pose);
			Pose.Focus=FMath::FInterpTo(Pose.Focus,double(FocusTarget),double(Delta),12.*Pref.Focus);
			Target->ApplyCameraKey(Pose);
		}
	}

	TSharedRef<SWidget> SCameraDesk::Choices()
	{
		auto Menu=SNew(SScrollBox);
		if (Router.IsValid())
			for (const auto& Source:Router->Inputs)
			{
				if (Source.Kind!=ETSAVVideoInputKind::CameraFeed) continue;
				auto* Cam=Cast<ATSAVCameraActor>(Source.ProviderActor.Get());
				if (!IsValid(Cam)) continue;
				const TWeakObjectPtr<ATSAVCameraActor> Weak=Cam;
				const auto Id=Source.InputId;
				Menu->AddSlot().Padding(2)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7))
					.ButtonColorAndOpacity(InputId==Id?Camera::Teal:TSAVDialog::Surface)
					.OnClicked_Lambda([this,Weak,Id]{
						if (Weak.IsValid()) Choose(Weak.Get(),Id);
						FSlateApplication::Get().DismissAllMenus();
						return FReply::Handled();
					})[SNew(STextBlock).Text(Cam->GetTSAVVideoSourceName()).Font(Camera::Typeface())
						.ColorAndOpacity(TSAVDialog::Label).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]];
			}
		return SNew(SBox).WidthOverride(320).MaxDesiredHeight(268)[Menu];
	}

	TSharedRef<SWidget> SCameraDesk::Strip()
	{
		const auto Valid=[this]{return Target.IsValid() && Show.IsValid() && Router.IsValid();};
		auto Bar=SNew(SHorizontalBox);
		Bar->AddSlot().FillWidth(1).Padding(0,0,8,0)
		[SNew(SComboButton).ButtonStyle(TSAVDialog::ButtonStyle()).Method(EPopupMethod::UseCurrentWindow)
			.ContentPadding(FMargin(10,6)).ButtonColorAndOpacity(TSAVDialog::Surface).ForegroundColor(TSAVDialog::Label)
			.IsEnabled_Lambda([this,Valid]{return Valid() && !bTake;})
			.ToolTipText(FText::FromString(TEXT("Select the control target without changing any switcher bus.")))
			.OnGetMenuContent(this,&SCameraDesk::Choices)
			.ButtonContent()[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.Text_Lambda([this,Valid]{
					return Valid()?Target->GetTSAVVideoSourceName():FText::FromString(TEXT("No camera inputs"));
				})]];
		Bar->AddSlot().AutoWidth()
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(14,7))
			.ButtonColorAndOpacity_Lambda([this]{return bOperating?TSAVDialog::Surface:Camera::Teal;})
			.IsEnabled_Lambda([this]{return bOperating || Ready();})
			.ToolTipText(FText::FromString(TEXT("Pause the timeline and unlock the selected camera. Controls affect the simulated feed only.")))
			.OnClicked_Lambda([this]{Operate(!bOperating);return FReply::Handled();})
			[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label)
				.Text_Lambda([this]{return FText::FromString(bOperating?TEXT("End control"):TEXT("Control camera"));})]];
		Bar->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12,0)
		[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity_Lambda([this]{
				return Router.IsValid() && InputId.IsValid() && Router->GetBusInputId(TEXT("Program"))==InputId?
					FLinearColor(1.f,.33f,.3f):Camera::Green;})
			.Text_Lambda([this,Valid]{
				if (!Valid()) return FText::GetEmpty();
				const bool bLive=Router->GetBusInputId(TEXT("Program"))==InputId;
				const FString State=bSuspended?TEXT("Paused"):bOperating?(Pad.Connected()?Pad.DeviceName():FString(Connected()?TEXT("Gamepad"):TEXT("Move a stick"))):
					Ready()?TEXT("Ready"):TEXT("Unavailable");
				return FText::FromString((bLive?TEXT("ON AIR   "):TEXT(""))+State);
			})];
		Bar->AddSlot().AutoWidth().Padding(0,0,10,0).VAlign(VAlign_Center)
		[SNew(STextBlock).Font(Camera::Typeface(12)).ColorAndOpacity(TSAVDialog::Label)
			.Text_Lambda([this]{return Show.IsValid()?FText::FromString(Show->Format(Show->Position())):FText::GetEmpty();})];
		Bar->AddSlot().AutoWidth()
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(15,7))
			.IsEnabled_Lambda([this]{return bOperating && Ready() && (bTake || Connected());})
			.ButtonColorAndOpacity_Lambda([this]{return bTake?Camera::Teal:Camera::Red;})
			.ToolTipText(FText::FromString(TEXT("Set the start time in Timeline. Recording runs the show, including armed cues.")))
			.OnClicked_Lambda([this]{
				if (bTake) EndTake(true);
				else StartTake();
				return FReply::Handled();
			})
			[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label)
				.Text_Lambda([this]{return FText::FromString(bTake?TEXT("Keep move"):TEXT("Record move"));})]];
		Bar->AddSlot().AutoWidth()
		[SNew(SBox).Padding(FMargin(6,0,0,0)).Visibility_Lambda([this]{return bTake?EVisibility::Visible:EVisibility::Collapsed;})
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(11,7))
				.ButtonColorAndOpacity(TSAVDialog::Surface)
				.ToolTipText(FText::FromString(TEXT("Discard the current take and return to the starting shot.")))
				.OnClicked_Lambda([this]{EndTake(false);return FReply::Handled();})
				[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label).Text(FText::FromString(TEXT("Cancel")))]]];
		return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(TSAVDialog::Panel).Padding(FMargin(7,5))[Bar];
	}

	TSharedRef<SWidget> SCameraDesk::Monitor()
	{
		auto Info=SNew(SVerticalBox);
		Info->AddSlot().AutoHeight().Padding(0,0,0,9)
		[SNew(STextBlock).Font(Camera::Typeface(12)).ColorAndOpacity_Lambda([this]{
				return bTake?FLinearColor(1.f,.33f,.3f):Camera::Green;})
			.Text_Lambda([this]{
				if (bSuspended) return FText::FromString(TEXT("CONTROL PAUSED"));
				if (Pad.Connected() && !Pad.Centered()) return FText::FromString(TEXT("Center sticks to enable"));
				if (bTake) return FText::FromString(TEXT("RECORDING   /   Keep move to save this take"));
				if(!Connected() && FTSAVCameraPreferences::Get().Slot>=0)return FText::FromString(TEXT("Controller unavailable. Try Auto."));
				return FText::FromString(Connected()?TEXT("CAMERA CONTROL"):TEXT("Connect a controller and move a stick"));
			})];
		Info->AddSlot().AutoHeight()
		[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label)
			.Text_Lambda([this]{
				if (!Target.IsValid()) return FText::GetEmpty();
				return FText::FromString(FString::Printf(TEXT("Pan %.1f°     Tilt %.1f°     %.1f mm     f/%.1f     Focus %s"),
					Target->PanDegrees,Target->TiltDegrees,Target->FocalLengthMm,Target->Aperture,*TSAVUnits::Length(Target->FocusDistanceCm)));
			})];
		Info->AddSlot().AutoHeight().Padding(0,10,0,0)
		[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Muted)
			.Text_Lambda([]{
				const auto& P=FTSAVCameraPreferences::Get();
				return FText::FromString(FString::Printf(TEXT("Right stick   Pan / tilt       Left stick   %s\nLT   %s       RT   %s\nD-pad   Up next camera, down previous"),
					P.bSwapLeft?TEXT("Y iris / X zoom"):TEXT("Y zoom / X iris"),P.bReverseFocus?TEXT("Focus far"):TEXT("Focus near"),
					P.bReverseFocus?TEXT("Focus near"):TEXT("Focus far")));
			})];
		auto Tools=SNew(SHorizontalBox);
		Tools->AddSlot().AutoWidth().Padding(0,0,6,0)
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,6))
			.ButtonColorAndOpacity_Lambda([this]{return bAutoFocus?Camera::Teal:TSAVDialog::Surface;})
			.IsEnabled_Lambda([this]{return !bSuspended && Connected();})
			.ToolTipText(FText::FromString(TEXT("Click the right stick to focus on the center of the shot. Either trigger returns to manual.")))
			.OnClicked_Lambda([this]{SetAutoFocus(!bAutoFocus);return FReply::Handled();})
			[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label)
				.Text_Lambda([this]{return FText::FromString(!bAutoFocus?TEXT("R3   Autofocus"):FocusTarget>0?TEXT("R3   AF on"):TEXT("R3   AF hold"));})]];
		Tools->AddSlot().AutoWidth().Padding(0,0,12,0)
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Surface)
			.ContentPadding(FMargin(10,6)).IsEnabled_Lambda([this]{return !bTake && !bSuspended && Ready();})
			.ToolTipText(FText::FromString(TEXT("Aim at the main stage and restore a wide shot. This also affects a camera on Program.")))
			.OnClicked_Lambda([this]{FrameStage();return FReply::Handled();})
			[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label).Text(FText::FromString(TEXT("Frame stage")))]];
		for(int32 Slot=INDEX_NONE;Slot<4;++Slot)
		{
			Tools->AddSlot().AutoWidth().Padding(1,0)
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(7,6))
				.IsEnabled_Lambda([this]{return !bTake && !bSuspended;})
				.ButtonColorAndOpacity_Lambda([Slot]{return Slot==FTSAVCameraPreferences::Get().Slot?Camera::Teal:TSAVDialog::Surface;})
				.ToolTipText(FText::FromString(Slot<0?TEXT("Detect the active controller"):FString::Printf(TEXT("Only use XInput %d"),Slot+1)))
				.OnClicked_Lambda([this,Slot]{
					auto Pref=FTSAVCameraPreferences::Get();
					Pref.Slot=Slot;
					Pref.Save();
					Pad.Reset();
					Guard->Clear();
					Feedback.Reset();
					return FReply::Handled();
				})[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Label)
					.Text(FText::FromString(Slot<0?TEXT("Auto"):FString::FromInt(Slot+1)))]];
		}
		Info->AddSlot().AutoHeight().Padding(0,9,0,0)[Tools];
		Info->AddSlot().AutoHeight().Padding(0,8,0,0)
		[SNew(STextBlock).Font(Camera::Typeface()).ColorAndOpacity(TSAVDialog::Muted).AutoWrapText(true)
			.Text_Lambda([this]{
				if (bSuspended) return FText::FromString(Ready()?TEXT("Return to this window to resume camera control."):
					TEXT("Pause playback, leave Blocking and unlock the camera to resume."));
				if (!Feedback.IsEmpty()) return FText::FromString(Feedback);
				return FText::FromString(bTake?TEXT("Recording stays on this camera in Multiview. Leaving both pages keeps the take."):
					TEXT("Record move runs the timeline from the playhead, including armed cues."));
			})];
		return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(TSAVDialog::Panel).Padding(9)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(.42f)
					[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
						[SNew(Camera::SIsolatedFeed).Source_Lambda([this]{return Target;}).Paused_Lambda([this]{return bSuspended;})]]
				+SHorizontalBox::Slot().FillWidth(.58f).Padding(14,0,0,0).VAlign(VAlign_Center)[Info]];
	}
}
