// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Interaction/TSAVBlockingPad.h"
#include "Widgets/SCompoundWidget.h"

class ATSAVCameraActor;
class ATSAVVideoSwitcher;
class FSlateApplication;
class SWindow;
class UTSAVCommandSubsystem;
class UTSAVSwitcherWidget;
class UTSAVTimeline;
struct FTSAVCameraSelection;

namespace TSAVSwitch
{
	class SCameraDesk final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCameraDesk) {}
			SLATE_ARGUMENT(UTSAVSwitcherWidget*, Owner)
			SLATE_DEFAULT_SLOT(FArguments, Routing)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args);
		virtual ~SCameraDesk() override;
		void Cue(FGuid Input);
		void SelectInput(FGuid Input);
		FGuid SelectedInput() const {return InputId;}
		bool IsControlling() const {return bOperating && !bSuspended;}
		bool IsTaking() const {return bTake;}
		void KeepMove() {if (bTake) EndTake(true);}
#if !UE_BUILD_SHIPPING
		void VerifyMultiviewControl();
#endif
		virtual void Tick(const FGeometry& Geometry,double Time,float Delta) override;

	private:
		struct FPadGuard;
		TSharedPtr<FTSAVCameraSelection> CameraSelection;
		TWeakObjectPtr<ATSAVVideoSwitcher> Router;
		TWeakObjectPtr<UTSAVTimeline> Show;
		TWeakObjectPtr<UTSAVCommandSubsystem> History;
		TWeakObjectPtr<ATSAVCameraActor> Target;
		TSharedPtr<FPadGuard> Guard;
		FTSAVBlockingPad Pad;
		FString Before;
		FString Feedback;
		double NextCheck=0;
		bool bOperating=false, bTake=false, bSuspended=false;
		bool bAutoFocus=false;
		float FocusTarget=0;
		void SetAutoFocus(bool bOn);
		void FrameStage();
		FGuid InputId;
#if !UE_BUILD_SHIPPING
		int32 ReviewFrame=0;
		bool bReviewFocus=true;
		FGuid ReviewProgram,ReviewPreview;
		float ReviewFocal=0;
		double ReviewLecternCm=0;
#endif

		bool Ready() const;
		bool HasInput() const;
		void StepCamera(int32 Direction);
		bool OwnsTake() const;
		void Choose(ATSAVCameraActor* Camera,FGuid Id);
		void SelectAvailable(ATSAVCameraActor* Preferred=nullptr);
		void Commit();
		void Operate(bool bEnable);
		void SetMonitor(bool bEnable);
		bool Focused(FSlateApplication& App) const;
		bool VisibleIn(const SWindow& Window) const;
		void Suspend(bool bPause);
		bool Connected() const;
		void StartTake();
		void EndTake(bool bKeep);
		void UpdatePad(FSlateApplication& App,float Delta);
		TSharedRef<SWidget> Choices();
		TSharedRef<SWidget> Strip();
		TSharedRef<SWidget> Monitor();
	};
}
