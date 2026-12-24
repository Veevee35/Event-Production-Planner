// Copyright TSAV. All Rights Reserved.
#include "UI/STSAVLightingShowPanel.h"

#if !UE_BUILD_SHIPPING
#include "TSAVPrevisRuntime.h"
#include "UI/TSAVLightingShowWidget.h"
#include "Lighting/TSAVLightingShow.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "TSAVDMXFixture.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"

bool STSAVLightingShowPanel::PrepareStackPreview(int32 Step)
{
	// Retain strong references so a rebuilt row cannot accidentally reuse the
	// same address. Poll as the UI does, both before capture and during a fade.
	const auto Stable=[this](int32 Count)
	{
		if (StackRows->NumSlots()!=Count || StackTabs->NumSlots()!=1) return false;
		const auto First=StackRows->GetSlot(0).GetWidget();
		const auto Tab=StackTabs->GetSlot(0).GetWidget();
		for (int32 I=0; I<3; ++I)
		{
			RefreshFixtures();
			RefreshSlots();
			if (StackRows->NumSlots()!=Count || StackTabs->NumSlots()!=1 ||
				StackRows->GetSlot(0).GetWidget()!=First || StackTabs->GetSlot(0).GetWidget()!=Tab) return false;
		}
		return true;
	};
	if (Step==0 && (Show(false) || !Stable(1) || Show(false))) return false;
	auto* S=Show(); if(!S)return false;
	if(Step==0)
	{
		if(CanEdit()||bAdvanced)return false;
		SelectUplights();
		if(Selection().Num()!=8)return false;
		int32 I=0;
		for(const TCHAR* Name:{TEXT("Doors open"),TEXT("Walk on"),TEXT("Opening remarks"),TEXT("Audience Q&A"),TEXT("Walk out")})
		{
			for (auto* Light:Selection())
				Light->ApplyNormalizedDMX(.5f,.5f,I==2?.3f:.7f,I%2?FLinearColor(.55f,.05f,1.f):FLinearColor(.05f,.7f,1.f),.5f);
			SceneNameBox->SetText(FText::FromString(Name));
			SceneFade=I==1?.5f:1.5f; SceneHold=I==1?8.f:2.f; bAutoFollow=I==1;
			if (bCaptureHouseLights) return false;
			bCaptureHouseLights=I==1;
			CaptureDraft(false);
			if(!bStatusOK || !Cue(I+1) || Cue(I+1)->Name!=Name || Cue(I+1)->HouseLights.IsSet()!=(I==1))return false;
			++I;
		}
		if(S->GetData().Cues.Num()!=5||!Cue(2)||Cue(2)->FollowSeconds!=8.f)return false;
		SetDraft(2);
		SceneName=TEXT("Protected"); CaptureDraft(true);
		if(bStatusOK||Cue(2)->Name!=TEXT("Walk on"))return false;
		SetDraft(INDEX_NONE);
		PlayScene(1);
		if(S->GetCurrentCue()!=1)return false;
		const FText Before=PlayTiming();
		S->Advance(.2f);
		if (Before.EqualTo(PlayTiming()) || !Stable(5)) return false;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STACK_STABLE_PASS idle=1 playback=1 timer=1"));
	}
	if(Step==1)
	{
		CopyScene(2);
		if (!bStatusOK || CanEdit() || !Cue(6) || !Cue(6)->HouseLights || Cue(6)->Name==Cue(2)->Name ||
			Cue(6)->FollowSeconds!=8 || Cue(6)->FadeSeconds!=.5f || S->GetCurrentCue()!=1) return false;
		SetEdit(true);
		UndoShow(false); if (Cue(6) || !Cue(2)) return false;
		UndoShow(true); if (!Cue(6) || !Cue(6)->HouseLights) return false;
		SetDraft(6);
		if (!bCaptureHouseLights) return false;
		bCaptureHouseLights=false;
		SceneNameBox->SetText(FText::FromString(TEXT("Walk on alternate")));
		CaptureDraft(true);
		if (!bStatusOK || !Cue(6) || Cue(6)->HouseLights || !Cue(2)->HouseLights || Cue(2)->Name!=TEXT("Walk on")) return false;
		UndoShow(false); UndoShow(false);
		if (Cue(6) || !Stable(5)) return false;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SCENE_COPY_PASS independent=1 protected=1 undo=1 redo=1 toggle=1"));
		SetEdit(true);SetDraft(2);
		if(DraftNumber!=2||SceneName!=TEXT("Walk on")||!bCaptureHouseLights)return false;
		ChangeDraft(1);if(DraftNumber!=3||Cue(3)->Name!=TEXT("Walk on"))return false;
		ChangeDraft(-1);if(DraftNumber!=2)return false;
		SceneHold=6.f; CaptureDraft(false);
		if(Cue(2)->FollowSeconds!=6.f)return false;
		UndoShow(false);if(!Cue(2)||Cue(2)->FollowSeconds!=8.f)return false;
		UndoShow(true);if(!Cue(2)||Cue(2)->FollowSeconds!=6.f)return false;
		UndoShow(false);if(!Cue(2)||Cue(2)->FollowSeconds!=8.f)return false;
		PlayScene(2);SetDraft(2);
	}
	if(Step==2)
	{
		SetEdit(false);
		if(CanEdit()||DraftNumber!=INDEX_NONE)return false;
		bAdvanced=true; SelectUplights();
	}
	if(Step==3)
	{
		const auto Fixtures=Selection();
		if(Fixtures.Num()!=8||S->GetStackCount()!=1)return false;
		auto* Room=World->GetFirstPlayerController()->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
		if(!Room)return false;
		Room->ReplaceSelection({Fixtures[0],Fixtures[1]});
		OpenStackEditor(true);
		if(!StackNameBox||bStackAll||bAdvanced||StackFixtureIds.Num()!=2)return false;
		Room->ClearSelection();
		CloseStackEditor();
		OpenStackEditor(true);
		if(!StackNameBox||StackFixtureIds.Num()!=8)return false;
		StackNameBox->SetText(FText::FromString(TEXT("Perimeter wash")));
	}
	if(Step==4)
	{
		SaveStackEditor();
		if(!bStatusOK||StackNameBox||S->GetStackCount()!=2||S->GetStackIndex()!=1||S->GetStackFixtures(1).Num()!=8||Cue(1))return false;
		SceneNameBox->SetText(FText::FromString(TEXT("Blue room")));
		CaptureDraft(false);
		if(!bStatusOK||!Cue(1)||Cue(1)->Values.Num()!=8)return false;
		PlayScene(1);
		SwitchStack(0);
		if(S->GetStackCue(1)!=1||S->GetData().Cues.Num()!=5||CanEdit())return false;
		PlayScene(1);
		SwitchStack(1);
		if(S->GetStackCue(0)!=1||!Cue(1)||Cue(1)->Name!=TEXT("Blue room"))return false;
		PlayScene(1);
	}
	if(Step==5)
	{
		OpenStackEditor(false);
		if(!StackNameBox||CanEdit())return false;
		StackNameBox->SetText(FText::FromString(TEXT("Uplights")));
		SaveStackEditor();
		if(bStatusOK||S->GetStackName(1)!=TEXT("Perimeter wash"))return false;
		SetEdit(true);
		const auto Fixtures=Selection();
		if(Fixtures.Num()!=8)return false;
		for(int32 I=0;I<4;++I)StackFixtureIds.Remove(ATSAVLightingShow::SceneLightId(Fixtures[I]));
		SaveStackEditor();
		if(!bStatusOK||S->GetStackName(1)!=TEXT("Uplights")||S->GetStackFixtures(1).Num()!=4)return false;
		SetEdit(true);
		OpenStackEditor(false);
		DeleteEditedStack();
		if(!bStackDeleteArmed||S->GetStackCount()!=2)return false;
		DeleteEditedStack();
		if(S->GetStackCount()!=1||S->GetData().Cues.Num()!=5)return false;
		SetEdit(true);
		UndoShow(false);
		if(S->GetStackCount()!=2||S->GetStackFixtures(1).Num()!=4)return false;
		SetEdit(false);
		S->StopAllStacks();
		if(S->GetStackCue(0)!=INDEX_NONE||S->GetStackCue(1)!=INDEX_NONE)return false;
		// The legacy programmer and raw patch rows share the same fader.
		// A periodic refresh during capture must not reset its starting values.
		SelectFixtures({Fixtures[0],Fixtures[1]});
		for(FName Key:{TEXT("Dimmer"),TEXT("Gobo")})
		{
			S->SetProgrammer({Fixtures[0]},{{Key,.15f}});
			S->SetProgrammer({Fixtures[1]},{{Key,.85f}});
			RefreshReadout(Key);
			if(!MixedFaders.Contains(Key) || !Drag.bMixed)return false;
			MoveFader(Key,.65f);
			RefreshFixtures();
			auto Match=[&](float A,float B)
			{
				const auto Looks=S->Capture({Fixtures[0],Fixtures[1]});
				const FName Channel=ATSAVLightingShow::CanonicalAttribute(Key);
				return Looks.Num()==2 && FMath::IsNearlyEqual(Looks[0].Attributes.FindRef(Channel),A,.0001f)
					&& FMath::IsNearlyEqual(Looks[1].Attributes.FindRef(Channel),B,.0001f);
			};
			if(!Match(.45f,1.f))return false;
			MoveFader(Key,.4f);
			EndFader(Key);
			if(!Match(0.f,.65f))return false;
		}
		S->ClearProgrammer();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PROGRAMMER_FADERS_PASS dimmer=1 gobo=1 refresh=1"));
	}
	if(Step==6)
	{
		SwitchStack(0);
		PlayScene(1);
		S->Advance(2.f);
		if(!bStatusOK||CanEdit()||S->GetCurrentCue()!=1)return false;
		// Simulate entering Blind from a separate console while this panel remains open.
		S->SetBlind(true);
		RefreshSlots();
		if(!CanEdit()||!bWasEditing||S->GetLiveCue()!=1)return false;
		PlayScene(2);
		S->Advance(1.f);
		SetDraft(1);
		if(!bStatusOK||S->GetLiveCue()!=1||S->GetCurrentCue()!=2||DraftNumber!=1)return false;
	}
	if(Step==7)
	{
		SceneDelay=.25f;
		CaptureDraft(true);
		if(!bStatusOK||!Cue(1)||Cue(1)->DelaySeconds!=.25f||S->GetLiveCue()!=1)return false;
		S->SetBlind(false);
		RefreshSlots();
		if(S->IsBlind()||CanEdit()||DraftNumber!=INDEX_NONE||S->GetCurrentCue()!=1||S->GetCueTime()!=0.f)return false;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BLIND_PANEL_PASS preview=2 held=1 replace=1 retrigger=1 protected=1"));
	}
	return true;
}

namespace TSAVStackReview
{
	static bool Failed(const TCHAR* Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_STACK_PANEL_FAIL %s"),Detail);
		FPlatformMisc::RequestExit(false);
		return false;
	}
	static FDelayedAutoRegisterHelper Check(EDelayedRegisterRunPhase::EndOfEngineInit,[]{
		if(GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVStackPanelQA")))return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step=0,Tool=TWeakObjectPtr<UTSAVLightingShowWidget>()](float)mutable
		{
			auto* W=GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			if(!W || !W->HasBegunPlay() || !W->GetFirstPlayerController() || !W->GetFirstPlayerController()->GetLocalPlayer())return true;
			if(FScreenshotRequest::IsScreenshotRequested())return true;
			if(Step==0)
			{
				FTSAVEventOptions Options; Options.bAdvanced=true;Options.Guests=96;
				Options.Rig.bPerimeter=true; Options.Rig.UplightCount=8;
				FTSAVEventLayout Layout;FString Message;
				if(!FTSAVEventBuilder::Build(W,Options,Layout,Message))return Failed(*Message);
				Tool=CreateWidget<UTSAVLightingShowWidget>(W->GetFirstPlayerController());
				if(!Tool.IsValid())return Failed(TEXT("No lighting console"));
				Tool->AddToViewport(400);
			}
			if(Step==4)
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SceneEmpty.png")),true,false);
			if(Step>=6&&Step<=76&&Step%10==6)
			{
				const auto Panel=Tool.IsValid()?Tool->Preview.Pin():TSharedPtr<STSAVLightingShowPanel>();
				if(!Panel||!Panel->PrepareStackPreview((Step-6)/10))return Failed(*FString::Printf(TEXT("Step %d"),Step));
			}
			if(Step==12 || Step==22 || Step==32 || Step==42 || Step==52 || Step==72)
			{
				const auto* File=Step==12?TEXT("SceneStack.png"):Step==22?TEXT("SceneEditor.png"):Step==32?TEXT("ShowAdvanced.png"):
					Step==42?TEXT("StackFixtures.png"):Step==52?TEXT("StackPlayback.png"):TEXT("BlindEdit.png");
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),true,false);
			}
			if(++Step<80)return true;
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STACK_PANEL_PASS scenes=5 protected=1 edit=1 reorder=1 undo=1 redo=1 uplights=8 stacks=2 room=2 console=8 concurrent=1 delete=1"));
			FPlatformMisc::RequestExit(false);return false;
		}));
	});
}
#endif
