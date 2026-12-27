// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Interaction/TSAVBlockingPad.h"
#include "Interaction/TSAVCameraPreferences.h"
#include "Timeline/TSAVTimeline.h"
#include "Widgets/SCompoundWidget.h"

class ATSAVCameraActor;
class ATSAVVideoSwitcher;
class FSlateApplication;
class SWindow;
class SVerticalBox;
class SScrollBox;
class UTSAVCommandSubsystem;
class UTSAVCameraControlWidget;
class UTSAVMainWidget;
class UTSAVTimeline;
struct FTSAVCameraSelection;
struct FTSAVVideoInput;

namespace TSAVSwitch
{
	class SCameraDesk final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCameraDesk) {}
			SLATE_ARGUMENT(UTSAVCameraControlWidget*, Owner)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args);
		virtual ~SCameraDesk() override;
		void SelectInput(FGuid Input);
		FGuid SelectedInput() const {return InputId;}
		FGuid StationBInput() const {return bDual && IsControlling()?InputB:FGuid();}
		bool IsControlling() const {return bOperating && !bSuspended;}
		bool IsTaking() const {return bTake;}
		FText SensitivityLabel() const;
		void KeepMove() {if (bTake) EndTake(true);}
#if !UE_BUILD_SHIPPING
		void VerifyMultiviewControl();
		void VerifyOperations();
#endif
		virtual void Tick(const FGeometry& Geometry,double Time,float Delta) override;

	private:
		struct FPadGuard;
		TSharedPtr<FTSAVCameraSelection> CameraSelection;
		TWeakObjectPtr<UTSAVMainWidget> Main;
		TWeakObjectPtr<ATSAVVideoSwitcher> Router;
		TWeakObjectPtr<UTSAVTimeline> Show;
		TWeakObjectPtr<UTSAVCommandSubsystem> History;
		TWeakObjectPtr<ATSAVCameraActor> Target;
		TSharedPtr<FPadGuard> Guard;
		FTSAVBlockingPad Pad;
		FTSAVCameraPreferences::EAxis LastAxis=FTSAVCameraPreferences::EAxis::Pan;
		FTSAVCameraKey Remainder;
		bool bRemainder=false;
		double NextSpeedStep=0;
		bool bPendingSpeed=false;
		void AdjustSpeed(int32 Direction);
		void FlushSpeed();
		FString Before;
		FString Feedback;
		double NextCheck=0;
		bool bOperating=false, bTake=false, bSuspended=false;
		bool bAutoFocus=false;
		float FocusTarget=0;
		void SetAutoFocus(bool bOn);
		void FrameStage();
		FGuid InputId;

		// Per-desk assignments stay independent of the single-user auto-detect slot.
		bool bDual=false;
		int32 SlotA=0,SlotB=1;
		TWeakObjectPtr<ATSAVCameraActor> TargetB;
		FGuid InputB,Request;
		bool bFromB=false;
		FTSAVBlockingPad PadB;
		FTSAVCameraPreferences RatesB;
		FTSAVCameraPreferences::EAxis AxisB=FTSAVCameraPreferences::EAxis::Pan;
		bool bAutoB=false;
		FString BeforeB;
		bool ValidB() const;
		void SetDual(bool bEnable);
		void ChooseB(ATSAVCameraActor* Camera,FGuid Id);
		void StepB(int32 Direction);
		void CommitB();
		void DriveB(float Delta);
		void Assign(ATSAVCameraActor* Camera);
		void HandleTransfer();
		void Transfer(ATSAVCameraActor* Camera);
		FText OperatorStatus() const;

		enum class EDeskPage : uint8 { Controls, Readiness, Presets, Operators };
		EDeskPage DeskPage=EDeskPage::Controls;
		TSharedPtr<SVerticalBox> Extras;
		uint32 ExtrasHash=0;
		void RefreshTools(bool bForce=false);
		TSharedRef<SWidget> Pages();
		void BuildReadiness(const TArray<ATSAVCameraActor*>& Cameras);
		void BuildPresets();
		void BuildOperators(const TArray<ATSAVCameraActor*>& Cameras);
		void Locate(ATSAVCameraActor* Camera);
		void Reconnect(ATSAVCameraActor* Camera);
		const FTSAVVideoInput* InputFor(const ATSAVCameraActor* Camera) const;

		FString ShotDraft,MovingName;
		FTSAVCameraKey StartPose,EndPose;
		float Duration=2,Elapsed=0;
		bool OnProgram() const;
		void Recall(const FString& Name,bool bTimed,bool bFocusOnly=false);
		void StopRecall();
		void AdvanceRecall(float Delta);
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
		TSharedRef<SWidget> Sensitivity();
	};
}
