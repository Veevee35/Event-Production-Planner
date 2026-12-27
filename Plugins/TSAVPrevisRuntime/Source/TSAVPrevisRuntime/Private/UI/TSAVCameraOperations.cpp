// Copyright TSAV. All Rights Reserved.
#include "TSAVSwitcherCamera.h"

#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/App.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Styling/CoreStyle.h"
#include "TSAVDialogStyle.h"
#include "TSAVMultiview.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVSwitcherWidget.h"
#include "Video/TSAVCameraActor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/TSAVWorkbench.h"

namespace TSAVSwitch
{
	namespace DeskTools
	{
		static const FLinearColor Accent(.011f,.225f,.216f),Mint(.32f,.96f,.76f),Amber(1,.68f,.32f);
		static FSlateFontInfo Font(int32 Size=10) {return FCoreStyle::GetDefaultFontStyle("Bold",Size);}
		static TSharedRef<STextBlock> Caption(const FString& Text,FLinearColor Color=TSAVDialog::Muted)
		{
			return SNew(STextBlock).Font(Font()).ColorAndOpacity(Color).AutoWrapText(true).Text(FText::FromString(Text));
		}
		static TSharedRef<SButton> Action(const FString& Title,TFunction<void()> Fn,bool bBright=false)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,6))
				.ButtonColorAndOpacity(bBright?Accent:TSAVDialog::Surface).HAlign(HAlign_Center)
				.OnClicked_Lambda([Fn=MoveTemp(Fn)]{Fn();return FReply::Handled();})
				[SNew(STextBlock).Font(Font()).ColorAndOpacity(TSAVDialog::Label).Text(FText::FromString(Title))];
		}
		static bool Locked(const AActor* Actor)
		{
			if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) return true;
			const auto* Id=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
			return !Id || Id->bLocked;
		}
		static bool Usable(const ATSAVCameraActor* Camera)
		{
			return !Locked(Camera) && Camera->bEnableVideoOutput;
		}
	}

	const FTSAVVideoInput* SCameraDesk::InputFor(const ATSAVCameraActor* Camera) const
	{
		return Router.IsValid() && IsValid(Camera)?Router->Inputs.FindByPredicate([Camera](const auto& Source){
			return Source.Kind==ETSAVVideoInputKind::CameraFeed && Source.ProviderId==Camera->CameraId;
		}):nullptr;
	}

	void SCameraDesk::Locate(ATSAVCameraActor* Camera)
	{
		if (bTake || !IsValid(Camera) || !Main.IsValid()) return;
		auto* Player=Cast<ATSAVPlayerController>(Main->GetOwningPlayer());
		auto* Local=Player?Player->GetLocalPlayer():nullptr;
		auto* Selection=Local?Local->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
		if (!Selection || Player->IsBlocking()) return;
		Operate(false);
		Selection->SelectActorFromOutliner(Camera);
		Player->ReturnToEditorCamera();
		Player->FrameSelection();
		if (auto* Workbench=Main->GetWorkbench()) Workbench->Inspect(Camera);
	}

	void SCameraDesk::Reconnect(ATSAVCameraActor* Camera)
	{
		if (!History.IsValid() || bTake || DeskTools::Locked(Camera)) return;
		if (DeskTools::Locked(Router.Get())) {Feedback=TEXT("Unlock the switcher to reconnect inputs.");return;}
		Commit();
		CommitB();
		const FString CameraBefore=Camera->CaptureTSAVState();
		const FString Prior=Router->CaptureTSAVState();
		if (!Camera->bEnableVideoOutput) Camera->SetOperatorVideoEnabled(true);
		const auto Routes=Router->Buses;
		{
			// A manual reconnect must also work when automatic discovery is off.
			TGuardValue<bool> Manual(Router->bAutoDiscoverSources,true);
			Router->RegisterCameraInput(Camera);
		}
		for (const auto& Bus:Routes)
			if (Bus.SelectedInputId.IsValid() && Router->GetBusInputId(Bus.Name)!=Bus.SelectedInputId)
				Router->SetBusInput(Bus.Name,Bus.SelectedInputId);
		Router->RefreshOutputs();
		History->CommitAppliedActorStates({Camera,Router.Get()},{CameraBefore,Prior},FText::FromString(TEXT("Reconnect camera input")));
		if (const auto* Source=InputFor(Camera); Source && Source->ProviderActor.Get()==Camera)
		{
			SelectInput(Source->InputId);
			Feedback=TEXT("Camera connected. Existing routes preserved.");
		}
		else Feedback=TEXT("Check the camera's source ID.");
	}

	bool SCameraDesk::OnProgram() const
	{
		if (!Target.IsValid() || !Router.IsValid()) return true;
		for (TActorIterator<ATSAVVideoSwitcher> It(Router->GetWorld());It;++It)
		{
			const auto Id=It->GetBusInputId(TEXT("Program"));
			for (const auto& Input:It->Inputs)
				if (Input.InputId==Id && Input.Kind==ETSAVVideoInputKind::CameraFeed &&
					(Input.ProviderId==Target->CameraId || Input.ProviderActor.Get()==Target.Get())) return true;
		}
		return false;
	}

	void SCameraDesk::Recall(const FString& Name,bool bTimed,bool bFocusOnly)
	{
		if (!Ready() || !HasInput() || OnProgram() || bSuspended)
		{
			Feedback=TEXT("Recall blocked. Select a ready camera off Program.");
			return;
		}
		const auto* Shot=Target->Shots.FindByPredicate([&Name](const auto& Item){return Item.Name==Name;});
		if (!Shot) return;
		StopRecall();
		Commit();
		Operate(true);
		if (!bOperating) return;
		SetAutoFocus(false);
		bRemainder=false;
		if (!bTake) Before=Target->CaptureTSAVState();
		Target->CaptureCameraKey(StartPose);
		// A stored shot doubles as a distance mark. Keep both endpoints identical
		// except for focus so a recorded pull retains today's framing, zoom and iris.
		EndPose=bFocusOnly?StartPose:Shot->Pose;
		EndPose.Focus=Shot->Pose.Focus;
		MovingName=bFocusOnly?TEXT("Focus / ")+Name:Name;
		Elapsed=0;
		if (!bTimed) AdvanceRecall(Duration);
	}

	void SCameraDesk::StopRecall()
	{
		if (MovingName.IsEmpty()) return;
		MovingName.Reset();
		Commit();
	}

	void SCameraDesk::AdvanceRecall(float Delta)
	{
		if (MovingName.IsEmpty()) return;
		if (!Ready() || !HasInput() || OnProgram())
		{
			StopRecall();
			Feedback=TEXT("Recall stopped. Check Program and camera status.");
			return;
		}
		Elapsed+=FMath::Max(0.f,Delta);
		if (Elapsed>=Duration)
		{
			Target->ApplyCameraKey(EndPose);
			Feedback=TEXT("Recalled   /   ")+MovingName;
			StopRecall();
			return;
		}
		const double T=double(Elapsed)/Duration;
		const double Alpha=T*T*(3.-2.*T);
		auto Pose=StartPose;
		Pose.Pan=Target->IsPTZ()?FMath::Lerp(StartPose.Pan,EndPose.Pan,Alpha):
			FRotator::NormalizeAxis(StartPose.Pan+FMath::FindDeltaAngleDegrees(StartPose.Pan,EndPose.Pan)*Alpha);
		Pose.Tilt=FMath::Lerp(StartPose.Tilt,EndPose.Tilt,Alpha);
		Pose.Focal=FMath::Lerp(StartPose.Focal,EndPose.Focal,Alpha);
		Pose.Zoom=FMath::Lerp(StartPose.Zoom,EndPose.Zoom,Alpha);
		Pose.Focus=FMath::Lerp(StartPose.Focus,EndPose.Focus,Alpha);
		Pose.Aperture=FMath::Lerp(StartPose.Aperture,EndPose.Aperture,Alpha);
		Target->ApplyCameraKey(Pose);
	}

	bool SCameraDesk::ValidB() const
	{
		if (!bDual) return true;
		const auto* Feed=InputFor(TargetB.Get());
		return SlotA!=SlotB && Feed && Feed->InputId==InputB && Feed->ProviderActor.Get()==TargetB.Get() &&
			DeskTools::Usable(TargetB.Get()) && TargetB->bBankB && Target.IsValid() && !Target->bBankB &&
			TargetB->CameraId!=Target->CameraId;
	}

	void SCameraDesk::SetDual(bool bEnable)
	{
		if (bOperating || bTake || !Router.IsValid()) return;
		Request.Invalidate();
		bDual=false;
		TargetB.Reset();
		InputB.Invalidate();
		if (!bEnable) {Feedback=TEXT("Single operator. Saved banks are inactive.");return;}
		ATSAVCameraActor *First=nullptr,*Second=nullptr;
		FGuid FirstId,SecondId;
		for (const auto* Feed:TSAVMultiview::OrderedInputs(*Router.Get()))
		{
			auto* Cam=Cast<ATSAVCameraActor>(Feed->ProviderActor.Get());
			if (!DeskTools::Usable(Cam)) continue;
			if (Cam->bBankB && (!Second || Cam==Target.Get())) {Second=Cam;SecondId=Feed->InputId;}
			if (!Cam->bBankB && (!First || Cam==Target.Get())) {First=Cam;FirstId=Feed->InputId;}
		}
		if (!First || !Second || SlotA==SlotB)
		{
			Feedback=TEXT("Assign a ready camera to each bank and choose two different controller slots.");
			return;
		}
		Choose(First,FirstId);
		bDual=true;
		ChooseB(Second,SecondId);
		RatesB=FTSAVCameraPreferences::Get();
		Feedback=TEXT("Press Control camera, then center both controllers. Record both starts a synchronized take.");
	}

	void SCameraDesk::CommitB()
	{
		if (BeforeB.IsEmpty()) return;
		const auto* World=TargetB.IsValid()?TargetB->GetWorld():nullptr;
		if (History.IsValid() && World && !World->bIsTearingDown)
			History->CommitAppliedActorState(TargetB.Get(),BeforeB,FText::FromString(TEXT("Adjust operator B framing")));
		BeforeB.Reset();
	}

	void SCameraDesk::ChooseB(ATSAVCameraActor* Camera,FGuid Id)
	{
		if (!bDual || bTake || !DeskTools::Usable(Camera) || !Camera->bBankB || Camera==Target.Get() ||
			(TargetB.Get()==Camera && InputB==Id)) return;
		CommitB();
		if (bOperating && !bSuspended && TargetB.IsValid()) TargetB->SetTSAVRealtimeCapture(TargetB.Get(),false);
		TargetB=Camera;
		InputB=Id;
		bAutoB=false;
		if (bOperating && !bSuspended) Camera->SetTSAVRealtimeCapture(Camera,true);
	}

	void SCameraDesk::StepB(int32 Direction)
	{
		if (!bDual || !bOperating || bTake || !Router.IsValid()) return;
		const auto Feeds=TSAVMultiview::OrderedInputs(*Router.Get());
		const int32 Start=Feeds.IndexOfByPredicate([this](const auto* Feed){return Feed->InputId==InputB;});
		if (Start==INDEX_NONE) return;
		for (int32 N=1;N<Feeds.Num();++N)
		{
			const auto& Feed=*Feeds[(Start+N*Direction+Feeds.Num())%Feeds.Num()];
			auto* Cam=Cast<ATSAVCameraActor>(Feed.ProviderActor.Get());
			if (DeskTools::Usable(Cam) && Cam->bBankB && Cam!=TargetB.Get()) {ChooseB(Cam,Feed.InputId);return;}
		}
	}

	void SCameraDesk::Assign(ATSAVCameraActor* Camera)
	{
		if (bTake || !History.IsValid() || DeskTools::Locked(Camera)) return;
		if (bOperating)
		{
			if (!bDual || bSuspended || !ValidB() || !Ready() || Request.IsValid() || !MovingName.IsEmpty()) return;
			Request=Camera->CameraId;
			bFromB=Camera->bBankB;
			Feedback=FString::Printf(TEXT("Request %s from %s. Owner presses A to accept or B to decline."),
				*Camera->GetTSAVVideoSourceName().ToString(),bFromB?TEXT("B"):TEXT("A"));
			return;
		}
		if (bDual) SetDual(false);
		const FString Old=Camera->CaptureTSAVState();
		Camera->bBankB=!Camera->bBankB;
		History->CommitAppliedActorState(Camera,Old,FText::FromString(TEXT("Assign camera bank")));
		Feedback=TEXT("Bank saved. Enable two operators after assigning both banks.");
	}

	void SCameraDesk::HandleTransfer()
	{
		if (!Request.IsValid()) return;
		const auto& OwnerPad=bFromB?PadB:Pad;
		if (!Connected() || !PadB.Centered() || bTake || !MovingName.IsEmpty() || OwnerPad.Pressed(EKeys::Gamepad_FaceButton_Right))
		{
			Request.Invalidate();
			Feedback=TEXT("Request cancelled. Camera banks unchanged.");
			return;
		}
		if (!OwnerPad.Pressed(EKeys::Gamepad_FaceButton_Bottom)) return;
		const FGuid Id=Request;
		Request.Invalidate();
		for (TActorIterator<ATSAVCameraActor> It(Router->GetWorld());It;++It)
			if (It->CameraId==Id && It->bBankB==bFromB && InputFor(*It)) {Transfer(*It);return;}
		Feedback=TEXT("Camera no longer available.");
	}

	void SCameraDesk::Transfer(ATSAVCameraActor* Camera)
	{
		// Off-duty cameras can move individually. Trading the live target
		// always swaps both active heads so neither station loses its bank.
		if (!bDual || !Ready() || !History.IsValid() || !DeskTools::Usable(Camera) || bTake) return;
		auto* A=Target.Get();
		auto* B=TargetB.Get();
		Commit();
		CommitB();
		if (Camera==A || Camera==B)
		{
			const auto OldA=A->CaptureTSAVState(),OldB=B->CaptureTSAVState();
			A->bBankB=true;
			B->bBankB=false;
			Swap(Target,TargetB);
			Swap(InputId,InputB);
			if (CameraSelection) CameraSelection->Input=InputId;
			History->CommitAppliedActorStates({A,B},{OldA,OldB},FText::FromString(TEXT("Swap camera operators")));
		}
		else
		{
			const auto Old=Camera->CaptureTSAVState();
			Camera->bBankB=!Camera->bBankB;
			History->CommitAppliedActorState(Camera,Old,FText::FromString(TEXT("Hand off standby camera")));
		}
		bRemainder=bAutoB=false;
		SetAutoFocus(false);
		Pad.Reset();
		PadB.Reset();
		Feedback=TEXT("Transfer approved. Center both controllers.");
	}

	FText SCameraDesk::OperatorStatus() const
	{
		if (!bDual) return FText::GetEmpty();
		const auto Device=[](const FTSAVBlockingPad& Controller) -> const TCHAR* {
			return Controller.Centered()?TEXT("ready"):Controller.Connected()?TEXT("center sticks"):TEXT("offline");
		};
		return FText::FromString(FString::Printf(TEXT("A   Pad %d  %s    /    B   Pad %d  %s   %s%s"),
			SlotA+1,bOperating?Device(Pad):TEXT(""),SlotB+1,bOperating?Device(PadB):TEXT(""),
			TargetB.IsValid()?*TargetB->GetTSAVVideoSourceName().ToString():TEXT("Missing"),bAutoB?TEXT("  AF"):TEXT("")));
	}

	TSharedRef<SWidget> SCameraDesk::Pages()
	{
		auto Row=SNew(SHorizontalBox);
		const TCHAR* Labels[]={TEXT("Control"),TEXT("Readiness"),TEXT("Shot presets"),TEXT("Operators")};
		for (int32 I=0;I<4;++I)
		{
			const EDeskPage Section=EDeskPage(I);
			Row->AddSlot().FillWidth(1).Padding(2,0)
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(4,7)).HAlign(HAlign_Center)
				.ButtonColorAndOpacity_Lambda([this,Section]{return DeskPage==Section?DeskTools::Accent:TSAVDialog::Surface;})
				.OnClicked_Lambda([this,Section]{DeskPage=Section;RefreshTools(true);return FReply::Handled();})
				[SNew(STextBlock).Font(DeskTools::Font()).ColorAndOpacity(TSAVDialog::Label)
					.Text(FText::FromString(Labels[I]))]];
		}
		return Row;
	}

	void SCameraDesk::RefreshTools(bool bForce)
	{
		if (!Extras || !Router.IsValid() || DeskPage==EDeskPage::Controls) return;
		uint32 Hash=HashCombine(GetTypeHash(InputId),uint32(DeskPage));
		auto Add=[&](const auto& V){Hash=HashCombine(Hash,GetTypeHash(V));};
		Add(bDual);Add(bOperating);Add(bTake);Add(InputB);Add(Request);
		TArray<ATSAVCameraActor*> Cameras;
		if (DeskPage==EDeskPage::Presets)
		{
			if (Target.IsValid())
			{
				Add(Target.Get());
				for (const auto& Shot:Target->Shots) Add(Shot.Name);
			}
		}
		else
		{
			for (TActorIterator<ATSAVCameraActor> It(Router->GetWorld());It;++It)
				if (!It->IsActorBeingDestroyed()) Cameras.Add(*It);
			Cameras.Sort([](const auto& A,const auto& B){
				return A.GetTSAVVideoSourceName().ToString().Compare(B.GetTSAVVideoSourceName().ToString())<0;
			});
			for (const auto* Camera:Cameras)
			{
				Add(Camera);Add(Camera->CameraId);Add(Camera->GetTSAVVideoSourceName().ToString());
				Add(Camera->bBankB);Add(Camera->bEnableVideoOutput);Add(DeskTools::Locked(Camera));
			}
			for (const auto& Feed:Router->Inputs) if (Feed.Kind==ETSAVVideoInputKind::CameraFeed)
			{
				Add(Feed.InputId);Add(Feed.ProviderActor.Get());Add(Feed.ProviderId);
			}
		}
		if (!bForce && Hash==ExtrasHash) return;
		ExtrasHash=Hash;
		Extras->ClearChildren();
		if (DeskPage==EDeskPage::Readiness) BuildReadiness(Cameras);
		if (DeskPage==EDeskPage::Presets) BuildPresets();
		if (DeskPage==EDeskPage::Operators) BuildOperators(Cameras);
	}

	void SCameraDesk::BuildReadiness(const TArray<ATSAVCameraActor*>& Cameras)
	{
		using namespace DeskTools;
		int32 Count=0;
		for (const auto* Cam:Cameras)
			if (const auto* Source=InputFor(Cam); Source && Source->ProviderActor.Get()==Cam && Usable(Cam)) ++Count;
		Extras->AddSlot().AutoHeight().Padding(0,6)
			[Caption(FString::Printf(TEXT("%d of %d ready   /   Locate selects and frames the camera in 3D."),Count,Cameras.Num()),Count==Cameras.Num()?Mint:Amber)];
		for (auto* Camera:Cameras)
		{
			const auto* Feed=InputFor(Camera);
			const bool bLinked=Feed && Feed->ProviderActor.Get()==Camera;
			const bool bReady=bLinked && Usable(Camera);
			const FGuid Id=Feed?Feed->InputId:FGuid();
			const TWeakObjectPtr<ATSAVCameraActor> Weak=Camera;
			const FString Status=Locked(Camera)?TEXT("Locked"):!Camera->bEnableVideoOutput?TEXT("Output off"):
				!Feed?TEXT("Not patched"):!bLinked?TEXT("Disconnected"):TEXT("Ready");
			auto Select=Action(bReady?TEXT("Select"):Camera->bEnableVideoOutput?TEXT("Reconnect"):TEXT("Enable"),[this,Weak,bReady,Id]{
				if (!Weak.IsValid() || bTake) return;
				if (bReady) SelectInput(Id);
				else Reconnect(Weak.Get());
			},bReady && (Id==InputId || (bDual && Id==InputB)));
			Select->SetEnabled(!bTake && !Locked(Camera));
			auto Find=Action(TEXT("Locate"),[this,Weak]{Locate(Weak.Get());});
			Find->SetEnabled(!bTake);
			const auto Name=Camera->GetTSAVVideoSourceName();
			Extras->AddSlot().AutoHeight().Padding(0,3)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
						[SNew(STextBlock).Font(Font()).Text(Name).ToolTipText(Name).OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(TSAVDialog::Label)]
					+SHorizontalBox::Slot().AutoWidth().Padding(5,0).VAlign(VAlign_Center)
						[SNew(STextBlock).Font(Font(9)).Text(FText::FromString(Status)).ColorAndOpacity(bReady?Mint:Amber)]
					+SHorizontalBox::Slot().AutoWidth()[Select]
					+SHorizontalBox::Slot().AutoWidth().Padding(4,0,0,0)[Find]];
		}
		for (const auto& Feed:Router->Inputs)
			if (Feed.Kind==ETSAVVideoInputKind::CameraFeed &&
				!Cameras.ContainsByPredicate([&](const auto* Cam){return Cam->CameraId==Feed.ProviderId;}))
				Extras->AddSlot().AutoHeight().Padding(0,5)[Caption(Feed.Label.ToString()+TEXT("   /   Missing camera actor"),Amber)];
	}

	void SCameraDesk::BuildPresets()
	{
		using namespace DeskTools;
		if (!Target.IsValid()) {Extras->AddSlot().AutoHeight()[Caption(TEXT("Choose a camera on Readiness."))];return;}
		const TWeakObjectPtr<ATSAVCameraActor> Bound=Target;
		Extras->AddSlot().AutoHeight().Padding(0,6)
			[SNew(STextBlock).Font(Font()).AutoWrapText(true).ColorAndOpacity(Mint)
				.Text_Lambda([this]{
					if (OnProgram()) return FText::FromString(TEXT("On air   /   Recall locked on Program"));
					if (!MovingName.IsEmpty()) return FText::FromString(FString::Printf(TEXT("Moving to %s   %.1f s left"),*MovingName,Duration-Elapsed));
					return FText::FromString(TEXT("Store a shot at each focus mark. Use Focus now for the start, then Pull focus for the end. Record move captures the pull."));
				})];
		auto Input=SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(7,5))
			.HintText(FText::FromString(TEXT("New shot name"))).Text(FText::FromString(ShotDraft))
			.OnTextChanged_Lambda([this](const FText& Text){ShotDraft=Text.ToString();});
		auto Save=Action(TEXT("Store shot"),[this,Bound,Input]{
			if (!Bound.IsValid() || Target!=Bound || !Ready() || bTake || !History.IsValid() || !MovingName.IsEmpty()) return;
			Commit();
			const auto Old=Bound->CaptureTSAVState();
			if (!Bound->StoreShot(ShotDraft)) {Feedback=TEXT("Choose a unique name up to 80 characters. Limit 100 shots per camera.");return;}
			History->CommitAppliedActorState(Bound.Get(),Old,FText::FromString(TEXT("Store camera shot")));
			Feedback=TEXT("Stored   /   ")+ShotDraft;
			ShotDraft.Reset();
			Input->SetText(FText::GetEmpty());
			NextCheck=0;
		},true);
		Save->SetEnabled(TAttribute<bool>::CreateLambda([this]{return Ready() && !bTake && MovingName.IsEmpty();}));
		Extras->AddSlot().AutoHeight().Padding(0,3)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[Input]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0,0,0)[Save]];
		auto Times=SNew(SHorizontalBox);
		Times->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(2,0,6,0)[Caption(TEXT("Travel"))];
		for (const float Seconds:{.5f,1.f,2.f,5.f,10.f})
			Times->AddSlot().FillWidth(1).Padding(2,0)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(4,6)).HAlign(HAlign_Center)
					.IsEnabled_Lambda([this]{return MovingName.IsEmpty();})
					.ButtonColorAndOpacity_Lambda([this,Seconds]{return Duration==Seconds?Accent:TSAVDialog::Surface;})
					.OnClicked_Lambda([this,Seconds]{Duration=Seconds;return FReply::Handled();})
					[SNew(STextBlock).Font(Font()).ColorAndOpacity(TSAVDialog::Label)
						.Text(FText::FromString(FString::Printf(TEXT("%g s"),Seconds)))]];
		auto Stop=Action(TEXT("Stop"),[this]{StopRecall();});
		Stop->SetEnabled(TAttribute<bool>::CreateLambda([this]{return !MovingName.IsEmpty();}));
		Times->AddSlot().AutoWidth()[Stop];
		Extras->AddSlot().AutoHeight().Padding(0,6)[Times];
		for (const auto& Shot:Bound->Shots)
		{
			const FString Name=Shot.Name;
			const auto Detail=FText::FromString(FString::Printf(TEXT("%s   /   %.1f mm   f/%.1f   focus %.2f m"),*Name,Shot.Pose.Focal,Shot.Pose.Aperture,Shot.Pose.Focus*.01));
			auto Line=SNew(SHorizontalBox);
			Line->AddSlot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Font(Font()).Text(FText::FromString(Name))
				.ToolTipText(Detail).ColorAndOpacity(TSAVDialog::Label).OverflowPolicy(ETextOverflowPolicy::Ellipsis)];
			for (const bool bTimed:{false,true})
			{
				auto Button=Action(bTimed?TEXT("Move"):TEXT("Cut"),[this,Bound,Name,bTimed]{
					if (Bound==Target) Recall(Name,bTimed);
				},bTimed);
				Button->SetEnabled(TAttribute<bool>::CreateLambda([this,Bound]{return Ready() && Bound==Target && !bSuspended && !OnProgram() && !Request.IsValid();}));
				Line->AddSlot().AutoWidth().Padding(3,0)[Button];
			}
			auto Remove=Action(TEXT("Delete"),[this,Bound,Name]{
				if (!Bound.IsValid() || Bound!=Target || bTake || !History.IsValid() || Locked(Bound.Get()) || !MovingName.IsEmpty()) return;
				Commit();
				const auto Old=Bound->CaptureTSAVState();
				Bound->Shots.RemoveAll([&Name](const auto& Row){return Row.Name==Name;});
				History->CommitAppliedActorState(Bound.Get(),Old,FText::FromString(TEXT("Delete camera shot")));
				NextCheck=0;
			});
			Remove->SetEnabled(TAttribute<bool>::CreateLambda([this]{return !bTake && MovingName.IsEmpty() && Ready();}));
			Line->AddSlot().AutoWidth().Padding(3,0)[Remove];
			Extras->AddSlot().AutoHeight().Padding(0,6,0,2)[Line];
			auto Marks=SNew(SHorizontalBox);
			Marks->AddSlot().FillWidth(1).VAlign(VAlign_Center)
				[Caption(FString::Printf(TEXT("%.2f m"),Shot.Pose.Focus*.01))];
			for (const bool bTimed:{false,true})
			{
				auto Focus=Action(bTimed?TEXT("Pull focus"):TEXT("Focus now"),[this,Bound,Name,bTimed]{
					if (Bound==Target) Recall(Name,bTimed,true);
				},bTimed);
				Focus->SetEnabled(TAttribute<bool>::CreateLambda([this,Bound]{return Ready() && Bound==Target && !bSuspended && !OnProgram() && !Request.IsValid();}));
				Marks->AddSlot().AutoWidth().Padding(3,0)[Focus];
			}
			Extras->AddSlot().AutoHeight().Padding(0,0,0,6)[Marks];
		}
	}

	void SCameraDesk::BuildOperators(const TArray<ATSAVCameraActor*>& Cameras)
	{
		using namespace DeskTools;
		auto Mode=Action(bDual?TEXT("Return to single operator"):TEXT("Enable two operators"),[this]{SetDual(!bDual);NextCheck=0;},true);
		Mode->SetEnabled(!bOperating);
		Extras->AddSlot().AutoHeight().Padding(0,4)[Mode];
		Extras->AddSlot().AutoHeight().Padding(0,5)[Caption(bOperating?
			bDual?TEXT("D-pad steps within each bank. Requesting an active head swaps both active heads. The current owner confirms on their controller."):
				TEXT("End control to configure banks."):
			TEXT("Assign at least one camera to each bank, choose distinct XInput slots and enable both stations. Banks save with the show."))];
		for (const bool bSecond:{false,true})
		{
			auto Line=SNew(SHorizontalBox);
			Line->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)
				[Caption(bSecond?TEXT("Operator B   /   Pad"):TEXT("Operator A   /   Pad"),TSAVDialog::Label)];
			for (int32 Slot=0;Slot<4;++Slot)
				Line->AddSlot().FillWidth(1).Padding(2,0)
					[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(6,5)).HAlign(HAlign_Center)
						.IsEnabled_Lambda([this]{return !bOperating;})
						.ButtonColorAndOpacity_Lambda([this,bSecond,Slot]{return (bSecond?SlotB:SlotA)==Slot?Accent:TSAVDialog::Surface;})
						.OnClicked_Lambda([this,bSecond,Slot]{
							auto& ThisSlot=bSecond?SlotB:SlotA;
							auto& OtherSlot=bSecond?SlotA:SlotB;
							if (OtherSlot==Slot) OtherSlot=ThisSlot;
							ThisSlot=Slot;
							return FReply::Handled();
						})
						[SNew(STextBlock).Font(Font()).ColorAndOpacity(TSAVDialog::Label).Text(FText::AsNumber(Slot+1))]];
			Extras->AddSlot().AutoHeight().Padding(0,2)[Line];
		}
		if (bDual)
			Extras->AddSlot().AutoHeight().Padding(0,4)
				[SNew(STextBlock).Font(Font()).ColorAndOpacity(Mint).Text_Lambda([this]{
					return FText::FromString(FString::Printf(TEXT("B   LB / RB   %s   %s"),FTSAVCameraPreferences::Name(AxisB),
						*FTSAVCameraPreferences::Percent(RatesB.Rate(AxisB))));
				})];
		if (Request.IsValid())
			Extras->AddSlot().AutoHeight().Padding(0,3)[Action(TEXT("Cancel request"),[this]{Request.Invalidate();Feedback.Reset();NextCheck=0;})];
		for (auto* Camera:Cameras)
		{
			const auto* Feed=InputFor(Camera);
			const bool bReady=Feed && Feed->ProviderActor.Get()==Camera && Usable(Camera);
			const auto Name=Camera->GetTSAVVideoSourceName();
			const TWeakObjectPtr<ATSAVCameraActor> Weak=Camera;
			auto Move=Action(bOperating?(Camera->bBankB?TEXT("Request for A"):TEXT("Request for B")):
				(Camera->bBankB?TEXT("Assign A"):TEXT("Assign B")),[this,Weak]{Assign(Weak.Get());NextCheck=0;});
			Move->SetEnabled(!bTake && !Locked(Camera) && (!bOperating || (bReady && bDual && !Request.IsValid())));
			auto Select=Action(Camera->bBankB?TEXT("B"):TEXT("A"),[this,Weak]{
				if (const auto* Input=InputFor(Weak.Get())) SelectInput(Input->InputId);
			},bDual && (Target==Weak || TargetB==Weak));
			Select->SetEnabled(!bTake && bReady && !Request.IsValid());
			Extras->AddSlot().AutoHeight().Padding(0,3)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Select]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[SNew(STextBlock).Font(Font()).Text(Name).ToolTipText(Name).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.ColorAndOpacity(bReady?TSAVDialog::Label:Amber)]
				+SHorizontalBox::Slot().AutoWidth()[Move]];
		}
	}

#if !UE_BUILD_SHIPPING
	void SCameraDesk::VerifyOperations()
	{
		check(FApp::IsUnattended() && !bOperating && !bDual && Ready() && Router.IsValid());
		const auto Original=InputId,Program=Router->GetBusInputId(TEXT("Program"));
		const auto Preview=Router->GetBusInputId(TEXT("Preview"));
		const auto Feeds=TSAVMultiview::OrderedInputs(*Router.Get());
		check(Feeds.Num()>=2);
		const auto First=Feeds[0]->InputId,Second=Feeds[1]->InputId;
		auto* A=CastChecked<ATSAVCameraActor>(Feeds[0]->ProviderActor.Get());
		auto* B=CastChecked<ATSAVCameraActor>(Feeds[1]->ProviderActor.Get());
		const auto OldA=A->CaptureTSAVState(),OldB=B->CaptureTSAVState();
		FTSAVCameraKey Mark;
		A->CaptureCameraKey(Mark);
		Mark.Pan=12.;Mark.Aperture=5.;Mark.Focus=2300.;
		A->ApplyCameraKey(Mark);
		verify(A->StoreShot(TEXT("Podium")) && !A->StoreShot(TEXT("podium")));
		const auto Saved=A->CaptureTSAVState();
		A->Shots.Reset();
		verify(A->RestoreTSAVState(Saved) && A->Shots.Num()==1);
		Mark.Pan=0.;Mark.Aperture=2.;Mark.Focus=400.;
		A->ApplyCameraKey(Mark);
		SelectInput(First);
		verify(Router->SetBusInput(TEXT("Program"),First));
		Recall(TEXT("Podium"),false);
		check(A->PanDegrees==0.f && !bOperating);
		verify(Router->SetBusInput(TEXT("Program"),Second));
		FTSAVCameraKey Prior;
		A->CaptureCameraKey(Prior);
		Recall(TEXT("Podium"),true,true);
		AdvanceRecall(1.f);
		check(A->FocusDistanceCm==1350.f);
		AdvanceRecall(1.f);
		FTSAVCameraKey After;
		A->CaptureCameraKey(After);
		check(After.Focus==2300. && Prior.Pan==After.Pan && Prior.Tilt==After.Tilt && Prior.Focal==After.Focal &&
			Prior.Aperture==After.Aperture && Prior.Zoom==After.Zoom && MovingName.IsEmpty());
		UE_LOG(LogTemp,Display,TEXT("TSAV_FOCUS_PULL_PASS duration=2 iris=1 zoom=1 pan=1 tilt=1"));
		A->ApplyCameraKey(Prior);
		Recall(TEXT("Podium"),true);
		AdvanceRecall(1.f);
		check(A->PanDegrees==6.f && A->Aperture==3.5f && A->FocusDistanceCm==1350.f);
		verify(Router->SetBusInput(TEXT("Program"),First));
		AdvanceRecall(1.f);
		check(A->PanDegrees==6.f && MovingName.IsEmpty());
		verify(Router->SetBusInput(TEXT("Program"),Second));
		Recall(TEXT("Podium"),false);
		check(A->PanDegrees==12.f && A->FocusDistanceCm==2300.f);
		Operate(false);
		A->bBankB=false;
		B->bBankB=true;
		SetDual(true);
		check(Ready() && Target.Get()==A && TargetB.Get()==B && InputB==Second);
		Operate(true);
		for (int32 I=0;I<3;++I)
		{
			Pad.ReviewCameraSample(SlotA,0.f,false);
			PadB.ReviewCameraSample(SlotB,0.f,false);
		}
		check(Pad.Centered() && PadB.Centered());
		const float InitialB=B->PanDegrees;
		PadB.ReviewCameraSample(SlotB,InitialB>0?-.8f:.8f,false);
		DriveB(.1f);
		check(A->PanDegrees==12.f && B->PanDegrees!=InitialB);
		Assign(B);
		check(Request==B->CameraId);
		Pad.ReviewCameraSample(SlotA,0.f,true);
		HandleTransfer();
		check(Target.Get()==A && TargetB.Get()==B && Request.IsValid());
#if PLATFORM_WINDOWS
		PadB.ReviewCameraSample(SlotB,0.f,true);
		HandleTransfer();
		check(Target.Get()==B && TargetB.Get()==A && !Request.IsValid());
#endif
		Operate(false);
		SetDual(false);
		verify(A->RestoreTSAVState(OldA) && B->RestoreTSAVState(OldB));
		verify(Router->SetBusInput(TEXT("Program"),Program));
		SelectInput(Original);
		check(InputId==Original && Router->GetBusInputId(TEXT("Preview"))==Preview && Ready());
		UE_LOG(LogTemp,Display,TEXT("TSAV_CAMERA_OPERATIONS_PASS shot=1 onair=1 timed=1 two_pads=1 handoff=1"));
	}
#endif
}
