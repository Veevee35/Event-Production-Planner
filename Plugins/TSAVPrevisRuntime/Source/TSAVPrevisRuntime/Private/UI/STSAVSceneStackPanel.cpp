// Copyright TSAV. All Rights Reserved.
#include "UI/STSAVLightingShowPanel.h"
#include "UI/TSAVCalculation.h"
#include "Lighting/TSAVLightingShow.h"
#include "Lighting/TSAVBasicLights.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Library/DMXEntityFixturePatch.h"
#include "TSAVDMXFixture.h"
#include "UI/TSAVArtNetPanel.h"
#include "UI/TSAVLightingMenu.h"
#include "UI/TSAVDialogStyle.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVSceneUI
{
	static const FLinearColor Ink(.013f,.024f,.041f),Card(.033f,.058f,.086f),Edge(.075f,.119f,.16f),
		Bright(.91f,.95f,1.f),Muted(.57f,.70f,.8f),Mint(.13f,.84f,.68f),Amber(1.f,.63f,.27f),Active(.028f,.18f,.19f);
	static const FSlateBrush* Solid(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
	static FSlateFontInfo Font(int32 Size,bool Bold=false){return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);}
	static TSharedRef<STextBlock> Label(const FString& Title,int32 Size=11,FLinearColor Tint=Bright,bool Bold=false)
	{
		return SNew(STextBlock).Text(FText::FromString(Title)).Font(Font(Size,Bold)).ColorAndOpacity(Tint).AutoWrapText(true);
	}
	static TSharedRef<SButton> Action(const FString& Title,TFunction<void()> Callback,FLinearColor Fill=Edge,FLinearColor Tint=Bright)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Fill)
			.HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(FMargin(12,10))
			.OnClicked_Lambda([Callback=MoveTemp(Callback)]{ Callback(); return FReply::Handled(); })
			[SNew(STextBlock).Text(FText::FromString(Title)).Font(Font(11,true)).ColorAndOpacity(Tint)];
	}
	static TSharedRef<SWidget> Time(const TCHAR* Title,float* Value)
	{
		return SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[Label(Title,10,Muted,true)]
			+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).AllowSpin(true)
				.MinValue(0.f).MaxValue(86400.f).Delta(.1f).Font(Font(12))
				.Value_Lambda([Value]{return *Value;}).OnValueChanged_Lambda([Value](float V){if(FMath::IsFinite(V))*Value=FMath::Clamp(V,0.f,86400.f);})];
	}
	static FString TitleOf(const FTSAVLightingCue& C)
	{
		return FString::Printf(TEXT("%02d    %s"),C.Number,C.Name.IsEmpty()?TEXT("Untitled"):*C.Name);
	}
}

STSAVLightingShowPanel::~STSAVLightingShowPanel()
{
	if (auto* S=LastShow.Get(); S&&!S->IsBlind()) S->SetSceneEditMode(false);
}
bool STSAVLightingShowPanel::CanEdit() const
{
	const auto* S=Show(false); return S && S->IsSceneEditMode();
}
void STSAVLightingShowPanel::SetEdit(bool bEdit)
{
	if(auto* S=Show(bEdit))
	{
		if(S->IsBlind())return;
		S->SetSceneEditMode(bEdit);
		if (GuideStep==1) bGuideDone=bEdit;
	}
	if(!bEdit && DraftNumber!=INDEX_NONE)SetDraft(INDEX_NONE);
	if(!bEdit && !bCreatingStack && StackEditIndex!=INDEX_NONE)CloseStackEditor();
	RefreshSlots();
	Status(bEdit?TEXT("Edit mode is on. Choose Edit beside a scene to change its timing or replace its look."):
		TEXT("Saved looks are protected. You can still play scenes, adjust lights and add new looks."));
}
const FTSAVLightingCue* STSAVLightingShowPanel::Cue(int32 Number) const
{
	const auto* S=Show(false);
	return S?S->GetData().Cues.FindByPredicate([Number](const auto& Entry){return Entry.Number==Number;}):nullptr;
}
void STSAVLightingShowPanel::SetDraft(int32 Number)
{
	const auto* C=Cue(Number);
	DraftNumber=C?C->Number:INDEX_NONE; bDeleteArmed=false;
	SceneName=C?C->Name:FString(); if(SceneNameBox) SceneNameBox->SetText(FText::FromString(SceneName));
	SceneFade=C?C->FadeSeconds:1.f; SceneDelay=C?C->DelaySeconds:0.f;
	bAutoFollow=C && C->FollowSeconds>=0; SceneHold=bAutoFollow?C->FollowSeconds:2.f;
	bCaptureHouseLights=C && C->HouseLights.IsSet();
	LoadWalkOn();
	if (DraftScroll && IsWalkOnDraft()) DraftScroll->ScrollToStart();
}
void STSAVLightingShowPanel::CaptureDraft(bool bReplace)
{
	auto* S=Show(); if(!S)return;
	const bool bNew=DraftNumber==INDEX_NONE;
	if(!bNew && (!CanEdit()||!Cue(DraftNumber))){Status(TEXT("Choose a scene in Edit mode first."),false);return;}
	const int32 Number=bNew?S->NextSceneNumber():DraftNumber;
	if(bNew && (Number<=0||Cue(Number))){Status(TEXT("No more available scene numbers."),false);return;}
	FString Title=SceneName.TrimStartAndEnd();
	if(Title.IsEmpty())Title=FString::Printf(TEXT("Scene %d"),Number);
	const FString Before=S->CaptureTSAVState();
	const float Hold=bAutoFollow?SceneHold:-1.f;
	const bool OK=(bNew||bReplace)?S->CaptureScene(Number,Title,SceneFade,Hold,SceneDelay,bCaptureHouseLights):S->EditScene(Number,Title,SceneFade,Hold,SceneDelay);
	Remember(S,Before,OK);
	if(!OK){Status(TEXT("Unable to save the scene. Check that the room has lights and the times are valid."),false);return;}
	if(bNew)
	{
		SetDraft(INDEX_NONE);
		StackList->ScrollToEnd();
	}
	bDeleteArmed=false;
	Status(FString::Printf(TEXT("%s   /   %s. Save the event to keep your changes."),*Title,
		bNew?TEXT("Scene added"):bReplace?TEXT("Look replaced"):TEXT("Name and timing updated")));
}
void STSAVLightingShowPanel::CopyScene(int32 Number)
{
	auto* S=Show(false);
	if (!S) return;
	const FString Before=S->CaptureTSAVState();
	const int32 Added=S->CopyScene(Number);
	Remember(S,Before,Added!=INDEX_NONE);
	if (Added==INDEX_NONE) { Status(TEXT("Could not copy this scene."),false); return; }
	if (CanEdit()) SetDraft(Added);
	StackList->ScrollToEnd();
	Status(FString::Printf(TEXT("Copied scene %d to %d. %s"),Number,Added,
		CanEdit()?TEXT("Edit the copy on the right."):TEXT("Use Edit mode to rename or change it.")));
}
void STSAVLightingShowPanel::ChangeDraft(int32 Direction)
{
	auto* S=Show(false); if(!S||!CanEdit())return;
	const auto& Entries=S->GetData().Cues;
	const int32 I=Entries.IndexOfByPredicate([this](const auto& C){return C.Number==DraftNumber;});
	if(I<0||!Entries.IsValidIndex(I+Direction)){Status(TEXT("The scene is already at that end of the stack."),false);return;}
	const int32 Target=Entries[I+Direction].Number;
	const FString Before=S->CaptureTSAVState();
	const bool OK=S->MoveScene(DraftNumber,Direction);
	Remember(S,Before,OK);
	if(OK)
	{
		DraftNumber=Target; bDeleteArmed=false;
		if(const auto Row=SceneLinks.FindRef(Target).Pin())StackList->ScrollDescendantIntoView(Row,false);
		Status(TEXT("Scene moved. Check auto-follow links in the new order."));
	}
}
void STSAVLightingShowPanel::DeleteDraft()
{
	auto* S=Show(false); if(!S||!CanEdit()||!Cue(DraftNumber))return;
	if(!bDeleteArmed){bDeleteArmed=true; Status(TEXT("Choose Confirm delete to remove this scene or Cancel to keep it."),false);return;}
	const FString Before=S->CaptureTSAVState();
	const bool OK=S->DeleteSlot(TEXT("Cue"),DraftNumber);
	Remember(S,Before,OK);
	if(OK)SetDraft(INDEX_NONE);
}
void STSAVLightingShowPanel::PlayScene(int32 Number)
{
	auto* S=Show(false);
	if(S && S->Go(Number))
	{
		if (Number==1) AcceptGuideStep(0);
		if (Number==3) AcceptGuideStep(5);
		Status(S->IsBlind()?TEXT("Previewing in 3D. Choose Edit beside the scene you want to update."):
		TEXT("Adjust lights freely in the room. Replay the scene to restore its saved look."));
	}
	else Status(TEXT("Could not play this scene. Check its fixture assignments."),false);
}
void STSAVLightingShowPanel::StepScene(bool bNext)
{
	auto* S=Show(false);
	if(S && (bNext?S->Next():S->Previous()))Status(TEXT("Select any scene name to replay that look."));
	else Status(bNext?TEXT("End of stack. Choose a scene or turn on Loop."):TEXT("No previous scene."),false);
}
FText STSAVLightingShowPanel::NowPlaying() const
{
	const auto* S=Show(false);
	const auto* C=S?Cue(S->GetCurrentCue()):nullptr;
	if(C)return FText::FromString(TSAVSceneUI::TitleOf(*C));
	return FText::FromString(S&&!S->GetData().Cues.IsEmpty()?TEXT("Ready to play"):TEXT("Your first look"));
}
FText STSAVLightingShowPanel::PlayTiming() const
{
	const auto* S=Show(false);
	const auto* C=S?Cue(S->GetCurrentCue()):nullptr;
	if(!C)return FText::FromString(TEXT("Click a scene to recall it or use GO to start at the top."));
	const float DelayLeft=C->DelaySeconds-S->GetCueTime(), FadeLeft=DelayLeft+C->FadeSeconds;
	const float Remaining=S->GetFollowRemaining();
	FString Timing=DelayLeft>0.f?FString::Printf(TEXT("Delay   %.1f s"),DelayLeft)
		:FadeLeft>0.f?FString::Printf(TEXT("Fading   %.1f s"),FadeLeft)
		:Remaining>=0.f?FString::Printf(TEXT("Next scene in   %.1f s"),Remaining):FString(TEXT("Holding   /   manual GO"));
	if(S->IsPaused())Timing=TEXT("Paused    /    ")+Timing;
	return FText::FromString(Timing);
}
TSharedRef<SWidget> STSAVLightingShowPanel::ShowHeader(FSimpleDelegate Close)
{
	using namespace TSAVSceneUI;
	auto Page=[this](const TCHAR* Title,bool Advanced)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(16,10))
			.IsEnabled_Lambda([this]{return StackEditIndex==INDEX_NONE;})
			.ButtonColorAndOpacity_Lambda([this,Advanced]{return Advanced==bAdvanced?Active:Card;})
			.OnClicked_Lambda([this,Advanced]{bAdvanced=Advanced;Status(TEXT(""));return FReply::Handled();})
			[SNew(STextBlock).Font(Font(11,true)).Text(FText::FromString(Title))
				.ColorAndOpacity_Lambda([this,Advanced]{return Advanced==bAdvanced?Mint:Muted;})];
	};
	return SNew(SHorizontalBox)
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,20,0)[Label(TEXT("Light show"),18,Bright,true)]
		+SHorizontalBox::Slot().AutoWidth()[Page(TEXT("Scene stacks"),false)]
		+SHorizontalBox::Slot().AutoWidth().Padding(5,0)[SNew(SBox).IsEnabled(GuideStep==INDEX_NONE)[Page(TEXT("Advanced console"),true)]]
		+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).IsEnabled(GuideStep==INDEX_NONE)[Action(TEXT("Art-Net output"),[this]{TSAVArtNet::OpenPanel(World.Get());},Card,Mint)]]
		+SHorizontalBox::Slot().AutoWidth().Padding(5,0)
		[SNew(SBox).IsEnabled(GuideStep==INDEX_NONE)[TSAVLightingMenu::BlindButton(World,FSimpleDelegate::CreateSP(this,&STSAVLightingShowPanel::RefreshSlots))]]
		+SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(10,0)
		[GuideTarget(1,SAssignNew(EditModeBox,SCheckBox).IsEnabled_Lambda([this]{return GuideStep==INDEX_NONE || GuideStep==1;}).Visibility_Lambda([this]{return LastShow.IsValid()&&LastShow->IsBlind()?EVisibility::Collapsed:EVisibility::Visible;})
			.IsChecked_Lambda([this]{return CanEdit()?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
			.OnCheckStateChanged_Lambda([this](ECheckBoxState V){SetEdit(V==ECheckBoxState::Checked);})
			.ToolTipText(FText::FromString(TEXT("Allow changes to saved scenes. Uncheck to protect the stack.")))
			[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity_Lambda([this]{return CanEdit()?Amber:Muted;})
			.Text_Lambda([this]{return FText::FromString(CanEdit()?TEXT("Edit mode on"):TEXT("Edit mode"));})])]
		+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).Visibility(Close.IsBound()?EVisibility::Visible:EVisibility::Collapsed)
			[Action(TEXT("Close"),[this,Close]{if(GuideStep!=INDEX_NONE){FinishGuide(false);return;}if(CanEdit())SetEdit(false);Close.ExecuteIfBound();})]];
}

TSharedRef<SWidget> STSAVLightingShowPanel::SceneRecorder()
{
	using namespace TSAVSceneUI;
	auto Editing=[this]{return DraftNumber!=INDEX_NONE && CanEdit()?EVisibility::Visible:EVisibility::Collapsed;};
	auto NewLook=[this]{return DraftNumber==INDEX_NONE?EVisibility::Visible:EVisibility::Collapsed;};
	auto Form=SNew(SVerticalBox);
	Form->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(10,true))
		.ColorAndOpacity_Lambda([this]{return DraftNumber==INDEX_NONE?Mint:Amber;})
		.Text_Lambda([this]{return FText::FromString(DraftNumber==INDEX_NONE?FString(GuideStep==INDEX_NONE?TEXT("NEW SCENE"):TEXT("OPENING CUES")):FString::Printf(TEXT("EDIT SCENE   /   %02d"),DraftNumber));})];
	Form->AddSlot().AutoHeight()[WalkOnEditor()];
	if (GuideStep!=INDEX_NONE)
	{
		Form->AddSlot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Muted).Font(Font(11))
			.Text_Lambda([this]{return FText::FromString(IsWalkOnDraft() ?
				TEXT("The color wave follows the rear truss and perimeter. Sweep moves the rear heads only. The front lights hold the host in warm white.") :
				TEXT("These three looks are linked to the timeline. Play each scene on the left to check it before rehearsal."));})];
		Form->AddSlot().AutoHeight().Padding(0,15)[Label(TEXT("00 s     Preshow\n04 s     Host entrance\n16 s     Lectern"),11,Mint,true)];
		return Form;
	}
	Form->AddSlot().AutoHeight().Padding(0,6,0,12)[SNew(STextBlock).AutoWrapText(true).Font(Font(11)).ColorAndOpacity(Muted)
		.Text_Lambda([this]{
			if(const auto* S=LastShow.Get(); S&&S->IsBlind()&&DraftNumber!=INDEX_NONE&&DraftNumber==S->GetLiveCue())
				return FText::FromString(TEXT("This scene is live. Replace its look to play the updated scene with its delay and fade when you exit Blind."));
			return FText::FromString(DraftNumber==INDEX_NONE?
			TEXT("Set your lights in the room. Capture saves the look and positions of this stack's fixtures."):
			TEXT("Change the timing without changing the look. To replace it, set the lights in the room first."));})];
	Form->AddSlot().AutoHeight().Padding(0,0,0,5)[Label(TEXT("Scene name"),10,Muted,true)];
	Form->AddSlot().AutoHeight()[SAssignNew(SceneNameBox,SEditableTextBox).Style(TSAVDialog::FieldStyle()).Font(Font(12)).Padding(FMargin(8,7))
		.HintText(FText::FromString(TEXT("Opening wash")))
		.OnTextChanged_Lambda([this](const FText& V){SceneName=V.ToString();})];
	Form->AddSlot().AutoHeight().Padding(0,13,0,0)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Time(TEXT("Fade in (s)"),&SceneFade)]
		+SHorizontalBox::Slot().FillWidth(1)[Time(TEXT("Start delay (s)"),&SceneDelay)]];
	Form->AddSlot().AutoHeight().Padding(0,18,0,5)[SNew(SCheckBox)
		.IsChecked_Lambda([this]{return bAutoFollow?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
		.OnCheckStateChanged_Lambda([this](ECheckBoxState V){bAutoFollow=V==ECheckBoxState::Checked;})
		[Label(TEXT("Auto-follow to next scene"),11,Bright,true)]];
	Form->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(10)).AutoWrapText(true).ColorAndOpacity(Muted)
		.Text_Lambda([this]{return FText::FromString(bAutoFollow?
			TEXT("After the fade, hold for this long before starting the next scene."):
			TEXT("Hold this look until you press GO or play another scene."));})];
	Form->AddSlot().AutoHeight().Padding(0,8,0,0)[SNew(SBox)
		.Visibility_Lambda([this]{return bAutoFollow?EVisibility::Visible:EVisibility::Collapsed;})
		[Time(TEXT("Hold after fade (s)"),&SceneHold)]];
	Form->AddSlot().AutoHeight().Padding(0,14,0,4)[SNew(SCheckBox)
		.IsChecked_Lambda([this]{return bCaptureHouseLights?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
		.OnCheckStateChanged_Lambda([this](ECheckBoxState V){bCaptureHouseLights=V==ECheckBoxState::Checked;})
		[Label(TEXT("Capture house lights"),11,Bright,true)]];
	Form->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(10)).AutoWrapText(true).ColorAndOpacity(Muted)
		.Text_Lambda([this]{return FText::FromString(DraftNumber!=INDEX_NONE?
			TEXT("Applies only when replacing the look. Name and timing keep the stored settings."):
			bCaptureHouseLights?TEXT("Save the house master, blackout, grid and zone settings."):TEXT("Leave house lights unchanged during playback."));})];
	Form->AddSlot().AutoHeight().Padding(0,14,0,0)[SNew(SBox).Visibility_Lambda(NewLook)
		[Action(TEXT("+ Capture current look"),[this]{CaptureDraft(false);},Mint,Ink)]];
	auto EditBox=SNew(SVerticalBox).Visibility_Lambda(Editing);
	EditBox->AddSlot().AutoHeight()[Action(TEXT("Save name and timing"),[this]{CaptureDraft(false);},Mint,Ink)];
	EditBox->AddSlot().AutoHeight().Padding(0,7)[Action(TEXT("Replace with current look"),[this]{CaptureDraft(true);},Amber,Ink)];
	EditBox->AddSlot().AutoHeight()[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[Action(TEXT("Move up"),[this]{ChangeDraft(-1);})]
		+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Move down"),[this]{ChangeDraft(1);})]];
	EditBox->AddSlot().AutoHeight().Padding(0,5)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Edge).HAlign(HAlign_Center)
			.ContentPadding(FMargin(7,10)).OnClicked_Lambda([this]{DeleteDraft();return FReply::Handled();})
			[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Amber).Text_Lambda([this]{return FText::FromString(bDeleteArmed?TEXT("Confirm delete"):TEXT("Delete"));})]]
		+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Cancel"),[this]{SetDraft(INDEX_NONE);Status(TEXT("Ready to add a new scene."));})]];
	Form->AddSlot().AutoHeight()[EditBox];
	Form->AddSlot().AutoHeight().Padding(0,12,0,0)[SNew(SHorizontalBox)
		.Visibility_Lambda([this]{return CanEdit()?EVisibility::Visible:EVisibility::Collapsed;})
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[SNew(SBox).IsEnabled_Lambda([this]{return !UndoStates.IsEmpty();})[Action(TEXT("Undo"),[this]{UndoShow(false);})]]
		+SHorizontalBox::Slot().FillWidth(1)[SNew(SBox).IsEnabled_Lambda([this]{return !RedoStates.IsEmpty();})[Action(TEXT("Redo"),[this]{UndoShow(true);})]]];
	Form->AddSlot().AutoHeight().Padding(0,16,0,0)[SNew(SBox).Visibility_Lambda(NewLook)
		[Label(TEXT("Return to this tab after adjusting any light. Replaying a scene restores its saved settings. Save the event to keep your stack."),10,Muted)]];
	return Form;
}

TSharedRef<SWidget> STSAVLightingShowPanel::SceneStack()
{
	using namespace TSAVSceneUI;
	auto Info=SNew(SVerticalBox);
	Info->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(10,true))
		.ColorAndOpacity_Lambda([this]{return LastShow.IsValid()&&LastShow->IsBlind()?Amber:Mint;})
		.Text_Lambda([this]{const auto* S=LastShow.Get();return FText::FromString(S&&S->IsBlind()?TEXT("3D PREVIEW"):
			S&&S->GetCurrentCue()!=INDEX_NONE?TEXT("NOW PLAYING"):TEXT("PLAYBACK"));})];
	Info->AddSlot().AutoHeight().Padding(0,3)[SNew(STextBlock).Font(Font(19,true)).ColorAndOpacity(Bright)
		.OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text(this,&STSAVLightingShowPanel::NowPlaying)];
	Info->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Muted).Text(this,&STSAVLightingShowPanel::PlayTiming)];
	auto Controls=SNew(SHorizontalBox)
		+SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)[Action(TEXT("Previous"),[this]{StepScene(false);})]
		+SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)[SNew(SBox).WidthOverride(105)
			[Action(TEXT("GO next"),[this]{StepScene(true);},Mint,Ink)]]
		+SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Edge).ContentPadding(FMargin(14,10))
			.OnClicked_Lambda([this]{if(auto* S=Show(false))S->SetPaused(!S->IsPaused());return FReply::Handled();})
			[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(Bright).Text_Lambda([this]{const auto* S=LastShow.Get();return FText::FromString(S&&S->IsPaused()?TEXT("Resume"):TEXT("Pause"));})]]
		+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Stop"),[this]{if(auto* S=Show(false))S->Stop();Status(TEXT("This stack stopped. GO starts from the top."));})];
	auto Left=SNew(SVerticalBox);
	Left->AddSlot().AutoHeight().Padding(0,0,0,10)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).ColorAndOpacity(Bright).Font(Font(14,true))
			.Text_Lambda([this]{const auto* S=LastShow.Get();return FText::FromString(FString::Printf(TEXT("Scenes   /   %d"),S?S->GetData().Cues.Num():0));})]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8,0)[SNew(SCheckBox)
			.IsChecked_Lambda([this]{const auto* S=LastShow.Get();return S&&S->bLoop?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
			.OnCheckStateChanged_Lambda([this](ECheckBoxState V){if(auto* S=Show())S->SetSceneLoop(V==ECheckBoxState::Checked);RefreshSlots();})
			[Label(TEXT("Loop stack"),10,Muted,true)]]
		+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).Visibility_Lambda([this]{return DraftNumber!=INDEX_NONE && GuideStep==INDEX_NONE?EVisibility::Visible:EVisibility::Collapsed;})
			[Action(TEXT("+ New scene"),[this]{SetDraft(INDEX_NONE);Status(TEXT("Capture a new look from the lights in the room."));})]]];
	Left->AddSlot().FillHeight(1)[SAssignNew(StackList,SScrollBox)+SScrollBox::Slot()[SAssignNew(StackRows,SVerticalBox)]];
	Left->AddSlot().AutoHeight().Padding(0,8,0,0)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)
		.Text_Lambda([this]{return FText::FromString(LastShow.IsValid()&&LastShow->IsBlind()?
			TEXT("GO and scene names preview in 3D. Choose Edit to replace a saved look."):
			CanEdit()?TEXT("Choose Edit beside a scene to make changes without playing it."):
			TEXT("Saved scenes are protected. Turn on Edit mode to change timing, replace a look or reorder scenes."));})];
	return SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(20)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,10,0)[Info]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Controls]]]
		+SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,14,0)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(18)[Left]]
			+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(352)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(18)
				[SAssignNew(DraftScroll,SScrollBox)+SScrollBox::Slot()[SceneRecorder()]]]]];
}
void STSAVLightingShowPanel::RebuildStack()
{
	using namespace TSAVSceneUI;
	if(!StackRows)return;
	RebuildStackTabs();
	StackRows->ClearChildren();SceneLinks.Reset();GuideSceneButtons.Reset();WalkEdit.Reset();bWasEditing=CanEdit();
	const auto* S=Show(false);
	if(!S||S->GetData().Cues.IsEmpty())
	{
		// Auto-wrapping measures one frame after paint. Give the first layout pass
		// a known column width, including in the scaled, detached show window.
		static constexpr float Inset=22.f;
		auto Hint=[this](const TCHAR* Copy,int32 Size,FLinearColor Tint,bool Bold=false)
		{
			return SNew(STextBlock).Text(FText::FromString(Copy)).Font(Font(Size,Bold)).ColorAndOpacity(Tint)
				.WrapTextAt_Lambda([this]{
					const float Width=float(StackRows->GetCachedGeometry().GetLocalSize().X);
					return Width>0.f ? FMath::Clamp(Width-2.f*Inset,80.f,640.f) : 640.f;
				});
		};
		StackRows->AddSlot().AutoHeight().Padding(0,12)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(Inset)
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[Hint(TEXT("Start with the lights in your room"),15,Bright,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,5)[Hint(TEXT("1    Choose your lights"),11,Mint,true)]
				+SVerticalBox::Slot().AutoHeight()[Hint(TEXT("Select fixtures in the Light console and set their color, aim and brightness."),11,Muted)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,5)[Hint(TEXT("2    Capture the look"),11,Mint,true)]
				+SVerticalBox::Slot().AutoHeight()[Hint(TEXT("Return here, enter a scene name and choose Capture current look."),11,Muted)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,5)[Hint(TEXT("3    Play your show"),11,Mint,true)]
				+SVerticalBox::Slot().AutoHeight()[Hint(TEXT("Press GO next for each change or turn on Auto-follow to advance automatically."),11,Muted)]]];
		return;
	}
	for(const auto& C:S->GetData().Cues)
	{
		const int32 N=C.Number;
		auto SelectedCue=[this,N]{const auto* Current=LastShow.Get();return Current&&Current->GetCurrentCue()==N;};
		auto Blind=[this]{return LastShow.IsValid()&&LastShow->IsBlind();};
		auto Held=[this,N,Blind]{return Blind()&&LastShow->GetLiveCue()==N;};
		const FString Description=FString::Printf(TEXT("%s     /     Fade %.2g s%s"),
			C.HouseLights?TEXT("Scene + house"):C.bScene?TEXT("Scene"):TEXT("Console cue"),C.FadeSeconds,
			C.DelaySeconds>0?*FString::Printf(TEXT("     /     Delay %.2g s"),C.DelaySeconds):TEXT(""));
		const FString Step=C.FollowSeconds>=0?FString::Printf(TEXT("Auto   + %.3g s"),C.FollowSeconds):FString(TEXT("Manual GO"));
		auto Row=SNew(SHorizontalBox);
		auto PlayButton=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
			.ButtonColorAndOpacity_Lambda([this,N,SelectedCue]{return SelectedCue()?Active:DraftNumber==N?Edge:Ink;})
			.HAlign(HAlign_Fill).ContentPadding(FMargin(14,11))
			.ToolTipText_Lambda([Blind,Title=TitleOf(C)]{return FText::FromString((Blind()?TEXT("Preview in 3D   /   "):TEXT("Play scene   /   "))+Title);})
			.OnClicked_Lambda([this,N]{PlayScene(N);return FReply::Handled();})
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(60)[SNew(STextBlock)
					.Font(Font(10,true)).ColorAndOpacity_Lambda([SelectedCue,Held]{return Held()?Amber:SelectedCue()?Mint:Muted;})
					.Text_Lambda([SelectedCue,Blind,Held]{
						if(Held())return FText::FromString(SelectedCue()?TEXT("HELD / 3D"):TEXT("HELD"));
						return FText::FromString(SelectedCue()?(Blind()?TEXT("3D"):TEXT("LIVE")):TEXT("PLAY"));})]]
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,7,0)[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TitleOf(C))).Font(Font(13,true)).ColorAndOpacity(Bright).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)[Label(Description,10,Muted)]]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(Step,10,C.FollowSeconds>=0?Mint:Muted,true)]];
		GuideSceneButtons.Add(N,PlayButton);
		Row->AddSlot().FillWidth(1)[GuideTarget(N==1?0:N==3?5:-2,PlayButton)];
		if(C.bScene && GuideStep==INDEX_NONE)Row->AddSlot().AutoWidth().Padding(6,0,0,0)[Action(TEXT("Copy scene"),[this,N]{CopyScene(N);})];
		if(bWasEditing && (GuideStep==INDEX_NONE || N==2))
		{
			auto EditButton=Action(TEXT("Edit"),[this,N]{
				SetDraft(N);
				if (N==2 && IsWalkOnDraft()) AcceptGuideStep(2);
				Status(TEXT("Editing the stored scene. Press its name to recall it first if needed."));
			});
			if (N==2) WalkEdit=EditButton;
			Row->AddSlot().AutoWidth().Padding(6,0,0,0)[GuideTarget(N==2?2:-2,EditButton)];
		}
		SceneLinks.Add(N,Row);
		StackRows->AddSlot().AutoHeight().Padding(0,0,0,7)[Row];
	}
}

TSharedRef<SWidget> STSAVLightingShowPanel::StackBar()
{
	using namespace TSAVSceneUI;
	auto Browsing=[this]{return StackEditIndex==INDEX_NONE;};
	auto MoreThanOne=[this]{const auto* S=LastShow.Get();return S&&S->GetStackCount()>1?EVisibility::Visible:EVisibility::Collapsed;};
	return SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,10,0)
		[SNew(SBox).HeightOverride(66).IsEnabled_Lambda(Browsing)
			[SAssignNew(StackTabs,SScrollBox).Orientation(Orient_Horizontal)]]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)
		[SNew(SBox).Visibility_Lambda([this]{return bAdvanced?EVisibility::Visible:EVisibility::Collapsed;})
			[Action(TEXT("Select stack lights"),[this]
			{
				const auto* S=LastShow.Get();
				if(!World.IsValid())return;
				const auto Ids=S?S->GetStackFixtures(S->GetStackIndex()):TArray<FGuid>();
				TSet<FGuid> Members;
				for(const FGuid& Id:Ids)Members.Add(Id);
				TArray<ATSAVDMXFixture*> Lights;
				for(TActorIterator<ATSAVDMXFixture> It(World.Get());It;++It)
				{
					const auto Id=ATSAVLightingShow::SceneLightId(*It);
					if(Id.IsValid()&&(Members.IsEmpty()||Members.Contains(Id)))Lights.Add(*It);
				}
				SelectFixtures(Lights);
				Status(FString::Printf(TEXT("Selected %d DMX fixtures in this stack. House lights use the room controls."),Lights.Num()));
			},Card,Mint)]]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(SBox).IsEnabled_Lambda(Browsing)[Action(TEXT("+ New stack"),[this]{OpenStackEditor(true);},Active,Mint)]]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
		[SNew(SBox).IsEnabled_Lambda(Browsing)[Action(TEXT("Stack settings"),[this]{OpenStackEditor(false);})]]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
		[SNew(SBox).Visibility_Lambda(MoreThanOne)[Action(TEXT("Stop all stacks"),[this]{
			if(auto* S=Show(false))S->StopAllStacks();
			Status(TEXT("All scene stacks stopped."));
		},Card,Amber)]];
}

void STSAVLightingShowPanel::RebuildStackTabs()
{
	using namespace TSAVSceneUI;
	StackTabs->ClearChildren();
	const auto* S=LastShow.Get();
	const int32 Count=S?S->GetStackCount():1, Current=S?S->GetStackIndex():0;
	for(int32 I=0;I<Count;++I)
	{
		const FString Name=S?S->GetStackName(I):FString(TEXT("Main"));
		const int32 N=S?S->GetStackFixtures(I).Num():0;
		const FString Scope=N?FString::Printf(TEXT("%d %s"),N,N==1?TEXT("light"):TEXT("lights")):FString(TEXT("All lights"));
		const bool bHere=I==Current;
		auto Tab=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(bHere?Active:Card)
			.HAlign(HAlign_Fill).VAlign(VAlign_Center).ContentPadding(FMargin(12,6))
			.ToolTipText(FText::FromString(Name+TEXT("   /   ")+Scope+TEXT("\nSwitch stacks without interrupting playback.")))
			.OnClicked_Lambda([this,I]{SwitchStack(I);return FReply::Handled();})
			[SNew(SBox).WidthOverride(164)[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(bHere?Mint:Bright)
					.Text(FText::FromString(Name)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[SNew(STextBlock).Font(Font(9,true))
					.ColorAndOpacity_Lambda([this,I]{
						const auto* ShowActor=LastShow.Get();
						if(!ShowActor||I>=ShowActor->GetStackCount()||ShowActor->GetStackCue(I)==INDEX_NONE)return Muted;
						return ShowActor->IsStackPaused(I)?Amber:Mint;
					})
					.Text_Lambda([this,I,Scope]{
						const auto* ShowActor=LastShow.Get();
						const int32 Number=ShowActor&&I<ShowActor->GetStackCount()?ShowActor->GetStackCue(I):INDEX_NONE;
						return FText::FromString(Number==INDEX_NONE?Scope:FString::Printf(TEXT("%s %02d   /   %s"),
							ShowActor->IsStackPaused(I)?TEXT("PAUSED"):ShowActor->IsBlind()?TEXT("3D"):TEXT("LIVE"),Number,*Scope));
					})]]];
		StackTabs->AddSlot().Padding(0,0,5,0)[Tab];
		if(bHere)StackTabs->ScrollDescendantIntoView(Tab,false);
	}
}

void STSAVLightingShowPanel::SwitchStack(int32 Index)
{
	auto* S=Show(false);
	if(!S||StackEditIndex!=INDEX_NONE||S->GetStackIndex()==Index)return;
	if(!S->SelectStack(Index)){Status(TEXT("Unable to change stacks. Check the current recording."),false);return;}
	SetDraft(INDEX_NONE); ShownCue=INDEX_NONE;
	RefreshSlots(); StackList->ScrollToStart();
	Status(FString::Printf(TEXT("%s selected. Other stacks keep playing. The latest GO takes shared fixtures."),*S->GetStackName(Index)));
}

void STSAVLightingShowPanel::CloseStackEditor()
{
	StackEditIndex=INDEX_NONE;
	bStackDeleteArmed=false; bCreatingStack=false;
	StackEditor->ClearChildren();
	StackNameBox.Reset(); StackFixtureIds.Reset();
}

void STSAVLightingShowPanel::SaveStackEditor()
{
	auto* S=Show(false);
	if(!S||!StackNameBox||S->GetStackIndex()!=StackEditIndex)return;
	if(!bCreatingStack&&!CanEdit()){Status(TEXT("Turn on Edit mode to change this stack."),false);return;}
	if(!bStackAll&&StackFixtureIds.IsEmpty()){Status(TEXT("Choose at least one light or click All lights."),false);return;}
	const FString Title=StackNameBox->GetText().ToString().TrimStartAndEnd();
	if(Title.Len()>64){Status(TEXT("Use a stack name up to 64 characters."),false);return;}
	auto Members=bStackAll?TArray<FGuid>():StackFixtureIds.Array();
	if(!bCreatingStack&&!bStackAll)
	{
		// Renaming a live stack must not look like a membership change.
		const auto Existing=S->GetStackFixtures(StackEditIndex);
		if(Existing.Num()==Members.Num()&&!Existing.ContainsByPredicate([this](const FGuid& Id){return !StackFixtureIds.Contains(Id);}))
			Members=Existing;
	}
	const bool bAdding=bCreatingStack;
	const FString Before=S->CaptureTSAVState();
	const bool OK=bAdding?S->CreateStack(Title,Members):S->EditStack(Title,Members);
	if(!OK){Status(TEXT("Could not save the stack. Check the fixtures and use a unique name."),false);return;}
	CloseStackEditor();
	SetDraft(INDEX_NONE); ShownCue=INDEX_NONE;
	Remember(S,Before,true); StackList->ScrollToStart();
	Status(bAdding?TEXT("Stack created. Set a look, name the scene and capture it. Save the event to keep your stacks."):
		TEXT("Stack updated. Capture a new look or replace a scene to include newly assigned lights."));
}

void STSAVLightingShowPanel::DeleteEditedStack()
{
	auto* S=Show(false);
	if(!S||bCreatingStack||!CanEdit()||S->GetStackIndex()!=StackEditIndex||S->GetStackCount()<2)return;
	if(!bStackDeleteArmed){bStackDeleteArmed=true;Status(TEXT("Confirm to delete the selected stack and all its scenes. The fixtures stay in the room."),false);return;}
	const FString Before=S->CaptureTSAVState();
	if(!S->DeleteStack()){Status(TEXT("This stack could not be deleted."),false);return;}
	CloseStackEditor();
	SetDraft(INDEX_NONE); ShownCue=INDEX_NONE;
	Remember(S,Before,true);
	Status(TEXT("Stack removed. Use Undo in Edit mode to restore it."));
}

// The draft stays local until Save. A checked All lights scope includes future fixtures.
// A hand-picked list is fixed, even if every light in the room is checked today.
void STSAVLightingShowPanel::OpenStackEditor(bool bNew)
{
	using namespace TSAVSceneUI;
	auto* S=Show();
	if(!S||!World.IsValid()||StackEditIndex!=INDEX_NONE)return;
	RefreshSlots();
	bCreatingStack=bNew; bStackAll=false; bStackDeleteArmed=false; bAdvanced=false;
	StackEditIndex=S->GetStackIndex();
	StackFixtureIds.Reset();
	const FString Title=bNew?FString():S->GetStackName(StackEditIndex);
	using FIds=TSet<FGuid>;
	auto RoomIds=[](UWorld* W)
	{
		FIds Ids;
		const auto* PC=W?W->GetFirstPlayerController():nullptr;
		auto* LP=PC?PC->GetLocalPlayer():nullptr;
		const auto* Sel=LP?LP->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
		if(Sel)for(auto* Actor:Sel->GetSelectedActors())
			if(auto Id=ATSAVLightingShow::SceneLightId(Actor);Id.IsValid())Ids.Add(Id);
		return Ids;
	};
	struct FItem { FGuid Id; FString Name,Address; int32 Universe=0,Channel=0; };
	auto Items=MakeShared<TArray<FItem>>();
	auto Available=MakeShared<FIds>();
	auto Perimeter=MakeShared<FIds>();
	auto Add=[&](AActor* Actor)
	{
		const auto Id=ATSAVLightingShow::SceneLightId(Actor);
		if(!Id.IsValid())return;
		const auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		const auto* Light=Cast<ATSAVDMXFixture>(Actor);
		const auto* Patch=Light?Light->GetFixturePatch():nullptr;
		auto& Item=Items->AddDefaulted_GetRef(); Item.Id=Id;
		Item.Name=Meta&&!Meta->DisplayName.IsEmpty()?Meta->DisplayName.ToString():Actor->GetActorNameOrLabel();
		Item.Universe=Patch?Patch->GetUniverseID():MAX_int32; Item.Channel=Patch?Patch->GetStartingChannel():0;
		Item.Address=Patch?FString::Printf(TEXT("U%d.%03d"),Item.Universe,Item.Channel):
			FString(Light?TEXT("Unpatched"):TEXT("House"));
		Available->Add(Id);
		if(Item.Name.StartsWith(TEXT("Uplight ")))Perimeter->Add(Id);
	};
	for(TActorIterator<ATSAVDMXFixture> It(World.Get());It;++It)Add(*It);
	for(TActorIterator<ATSAVBasicLight> It(World.Get());It;++It)Add(*It);
	Items->Sort([](const FItem& A,const FItem& B)
	{
		if(A.Universe!=B.Universe)return A.Universe<B.Universe;
		if(A.Channel!=B.Channel)return A.Channel<B.Channel;
		return A.Name<B.Name;
	});
	if(bNew)
	{
		StackFixtureIds=RoomIds(World.Get()).Intersect(*Available);
		if(StackFixtureIds.IsEmpty())StackFixtureIds=Selected.Intersect(*Available);
	}
	else
	{
		const auto Ids=S->GetStackFixtures(StackEditIndex);
		bStackAll=Ids.IsEmpty();
		if(bStackAll)StackFixtureIds=*Available;
		for(const auto& Id:Ids)
		{
			StackFixtureIds.Add(Id);
			if(!Available->Contains(Id))
				Items->Add(FItem{Id,TEXT("Missing light   /   ")+Id.ToString().Left(8),TEXT("Missing")});
		}
	}
	auto Editable=[this]{const auto* ShowActor=LastShow.Get();return bCreatingStack||(ShowActor&&ShowActor->IsSceneEditMode());};
	auto Pick=[this,Available](const FIds& Source,bool bAll=false)
	{
		StackFixtureIds=Source.Intersect(*Available);
		bStackAll=bAll; bStackDeleteArmed=false;
		Status(StackFixtureIds.IsEmpty()?TEXT("No lights selected. Choose fixtures from the list."):TEXT(""));
	};
	auto Matches=MakeShared<FString>();
	auto Match=[Matches](const FItem& Item){return Matches->IsEmpty()||Item.Name.Contains(*Matches)||Item.Address.Contains(*Matches);};
	auto ToggleMatches=[this,Items,Match](bool bAdd)
	{
		for(const auto& Item:*Items)if(Match(Item))
		{
			if(bAdd)StackFixtureIds.Add(Item.Id);
			else StackFixtureIds.Remove(Item.Id);
		}
		bStackAll=false; bStackDeleteArmed=false;
	};

	auto List=SNew(SVerticalBox);
	List->AddSlot().AutoHeight()[Label(TEXT("Choose fixtures"),16,Bright,true)];
	List->AddSlot().AutoHeight().Padding(0,12,0,10)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1)[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(9,7)).Font(Font(11))
			.HintText(FText::FromString(TEXT("Search name or DMX address")))
			.OnTextChanged_Lambda([Matches](const FText& Text){*Matches=Text.ToString().TrimStartAndEnd();})]
		+SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)[SNew(SBox).IsEnabled_Lambda(Editable)[Action(TEXT("Add shown"),[ToggleMatches]{ToggleMatches(true);})]]
		+SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)[SNew(SBox).IsEnabled_Lambda(Editable)[Action(TEXT("Remove shown"),[ToggleMatches]{ToggleMatches(false);})]]];
	auto Rows=SNew(SScrollBox);
	if(Items->IsEmpty())Rows->AddSlot()[Label(TEXT("Add lights to your room first. You can also create an All lights stack now."),11,Muted)];
	for(int32 I=0;I<Items->Num();++I)
	{
		const auto& Item=(*Items)[I];
		const FGuid Id=Item.Id;
		const bool Missing=!Available->Contains(Id);
		Rows->AddSlot().Padding(0,0,0,4)[SNew(SBorder).BorderImage(Solid()).Padding(FMargin(12,9))
			.Visibility_Lambda([Items,I,Match]{return Match((*Items)[I])?EVisibility::Visible:EVisibility::Collapsed;})
			.BorderBackgroundColor_Lambda([this,Id]{return StackFixtureIds.Contains(Id)?Active:Ink;})
			[SNew(SCheckBox).IsEnabled_Lambda(Editable).HAlign(HAlign_Fill)
				.IsChecked_Lambda([this,Id]{return StackFixtureIds.Contains(Id)?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
				.OnCheckStateChanged_Lambda([this,Id](ECheckBoxState State)
				{
					bStackAll=false; bStackDeleteArmed=false;
					if(State==ECheckBoxState::Checked)StackFixtureIds.Add(Id);
					else StackFixtureIds.Remove(Id);
				})
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(8,0)[Label(Item.Name,11,Bright,true)]
					+SHorizontalBox::Slot().AutoWidth()[Label(Item.Address,10,Missing?Amber:Muted,true)]]]];
	}
	List->AddSlot().FillHeight(1)[Rows];

	auto Form=SNew(SVerticalBox);
	Form->AddSlot().AutoHeight()[Label(bNew?TEXT("NEW STACK"):TEXT("STACK SETTINGS"),10,Mint,true)];
	Form->AddSlot().AutoHeight().Padding(0,5,0,10)[SNew(STextBlock).Font(Font(16,true)).ColorAndOpacity(Bright)
		.Text_Lambda([this]{
			return FText::FromString(bStackAll?FString(TEXT("All lights")):FString::Printf(TEXT("%d %s assigned"),StackFixtureIds.Num(),StackFixtureIds.Num()==1?TEXT("light"):TEXT("lights")));
		})];
	Form->AddSlot().AutoHeight().Padding(0,0,0,5)[Label(TEXT("Stack name"),10,Muted,true)];
	Form->AddSlot().AutoHeight()[SAssignNew(StackNameBox,SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(9,8)).Font(Font(12)).IsEnabled_Lambda(Editable)
		.Text(FText::FromString(Title)).HintText(FText::FromString(TEXT("Perimeter wash")))
		.OnTextChanged_Lambda([this](const FText&){bStackDeleteArmed=false;})];
	Form->AddSlot().AutoHeight().Padding(0,16,0,7)[Label(TEXT("Replace selection with"),10,Muted,true)];
	auto Options=SNew(SVerticalBox).IsEnabled_Lambda(Editable);
	Options->AddSlot().AutoHeight()[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Action(TEXT("Room selection"),[this,RoomIds,Pick]{Pick(RoomIds(World.Get()));})]
		+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Console checks"),[this,Pick]{Pick(Selected);})]];
	Options->AddSlot().AutoHeight().Padding(0,5,0,0)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Action(TEXT("All lights"),[Available,Pick]{Pick(*Available,true);})]
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Action(TEXT("Uplights"),[Perimeter,Pick]{Pick(*Perimeter);})]
		+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Clear"),[Pick]{Pick(FIds{});})]];
	Form->AddSlot().AutoHeight()[Options];
	Form->AddSlot().AutoHeight().Padding(0,12,0,0)[Label(
		TEXT("Each stack plays independently. The most recent GO controls shared lights. All lights includes fixtures added later."),10,Muted)];
	if(!bNew)Form->AddSlot().AutoHeight().Padding(0,10,0,0)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Amber).AutoWrapText(true)
		.Text_Lambda([this]{return FText::FromString(CanEdit()?TEXT("Recapture existing scenes to include newly assigned lights."):
			TEXT("Turn on Edit mode above to change this stack."));})];
	Form->AddSlot().AutoHeight().Padding(0,15,0,0)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[SNew(SBox).IsEnabled_Lambda(Editable)
			[Action(bNew?TEXT("Create stack"):TEXT("Save changes"),[this]{SaveStackEditor();},Mint,Ink)]]
		+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Cancel"),[this]{CloseStackEditor();Status(TEXT("Stack unchanged."));})]];
	if(!bNew&&S->GetStackCount()>1)
	{
		Form->AddSlot().AutoHeight().Padding(0,12,0,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
			.IsEnabled_Lambda(Editable).HAlign(HAlign_Center).ContentPadding(FMargin(8,10)).ButtonColorAndOpacity(Ink)
			.OnClicked_Lambda([this]{DeleteEditedStack();return FReply::Handled();})
			[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Amber)
				.Text_Lambda([this]{return FText::FromString(bStackDeleteArmed?TEXT("Confirm delete stack and scenes"):TEXT("Delete stack"));})]];
	}
	StackEditor->AddSlot().FillHeight(1)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,14,0)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(18)[List]]
		+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(392)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(18)
			[SNew(SScrollBox)+SScrollBox::Slot()[Form]]]]];
	Status(bNew?TEXT("Start with your room selection or console checks. Use search to pick more fixtures."):TEXT(""));
}

