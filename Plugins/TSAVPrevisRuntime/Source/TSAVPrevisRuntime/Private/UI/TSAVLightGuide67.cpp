// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightGuide67.h"
#include "UI/TSAVLightingShowWidget.h"
#include "UI/STSAVLightingShowPanel.h"
#include "UI/TSAVDialogStyle.h"
#include "Lighting/TSAVLightingShow.h"
#include "Project/TSAVOpening66.h"
#include "Timeline/TSAVTimeline.h"
#include "TSAVOutputPolicy.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVLightGuide67
{
	static TWeakObjectPtr<UTSAVLightingShowWidget> Active;
	static const TCHAR* Prefix=TEXT("Entrance / ");

	// Scene waves are evaluated by the same stack clock used for manual GO,
	// transport, pause, locate and project replay. No timer or external DMX.
	static bool Program(ATSAVLightingShow* Show,int32 Number,float BPM,bool Warm,bool Sweep)
	{
		if (!IsValid(Show) || !Show->IsSceneEditMode() || !FMath::IsFinite(BPM) || BPM<60 || BPM>180) return false;
		const auto* Cue=Show->GetData().Cues.FindByPredicate([Number](const auto& C){return C.bScene && C.Number==Number;});
		if (!Cue) return false;

		TArray<FTSAVSceneFixture> Rear, Perimeter;
		for (const auto& P : Cue->Placements)
		{
			if (!Show->ResolveFixture(P.FixtureId)) continue;
			if (P.Location.Z<140.) Perimeter.Add(P);
			else if (P.Location.X>0.) Rear.Add(P);
		}
		if (Rear.Num()<2) return false;
		Rear.Sort([](const auto& A,const auto& B){return A.Location.Y<B.Location.Y;});
		FVector Center=FVector::ZeroVector;
		for (const auto& P:Perimeter) Center+=P.Location;
		if (!Perimeter.IsEmpty()) Center/=Perimeter.Num();
		Perimeter.Sort([Center](const auto& A,const auto& B){
			const auto L=A.Location-Center,R=B.Location-Center;
			return FMath::Atan2(L.Y,L.X)<FMath::Atan2(R.Y,R.X);
		});

		// Preserve non-tutorial waves and the scene's own base levels and aim.
		TArray<FTSAVLightingEffect> FX=Cue->SceneEffects;
		FX.RemoveAll([](const auto& E){return E.Name.StartsWith(Prefix);});
		const float Beat=60.f/BPM;
		auto Add=[&](const TArray<FTSAVSceneFixture>& Row,const TCHAR* Channel,
			float Lo,float Hi,float Beats,int32 Offset=0)
		{
			if (Row.IsEmpty()) return;
			auto& E=FX.AddDefaulted_GetRef();
			E.Number=FX.Num();
			E.Name=FString(Prefix)+Channel;
			E.Attribute=Channel;
			E.PeriodSeconds=Beats*Beat;
			E.Minimum=Lo; E.Maximum=Hi;
			E.Wave=ETSAVLightingWave::Sine;
			// One full wave around a closed ring, with no duplicate phase at the seam.
			E.SpreadCycles=float(Row.Num()-1)/Row.Num();
			for (int32 I=0;I<Row.Num();++I) E.Fixtures.Add(Row[(I+Offset)%Row.Num()].FixtureId);
		};
		for (const auto* Row : {&Rear,&Perimeter})
		{
			const bool Wall=Row==&Perimeter;
			Add(*Row,TEXT("Dimmer"),Wall?.20f:.042f,Wall?.82f:.24f,2.f);
			Add(*Row,TEXT("Red"),Warm?.82f:.025f,1.f,4.f);
			Add(*Row,TEXT("Green"),.055f,Warm?.58f:.93f,4.f,Row->Num()/2);
			Add(*Row,TEXT("Blue"),Warm?.035f:.92f,1.f,4.f);
		}
		Add(Rear,TEXT("Zoom"),.78f,.91f,8.f);
		if (Sweep)
		{
			auto Midpoint=[Cue,&Rear](FName Key)
			{
				float Total=0;
				for (const auto& P:Rear)
				{
					const auto* Look=Cue->Values.FindByPredicate([&](const auto& L){return L.FixtureId==P.FixtureId;});
					const auto* V=Look ? Look->Attributes.Find(Key) : nullptr;
					Total+=V ? *V : .5f;
				}
				return Total/Rear.Num();
			};
			const float Pan=Midpoint(TEXT("Pan")),Tilt=Midpoint(TEXT("Tilt"));
			Add(Rear,TEXT("Pan"),FMath::Max(0.f,Pan-.026f),FMath::Min(1.f,Pan+.026f),8.f);
			Add(Rear,TEXT("Tilt"),FMath::Max(0.f,Tilt-.031f),FMath::Min(1.f,Tilt+.031f),8.f,Rear.Num()/4);
		}
		return Show->SetSceneWaves(Cue->SceneId,FX);
	}

	bool Install(ATSAVLightingShow* Show)
	{
		if (!IsValid(Show)) return false;
		const bool Editing=Show->IsSceneEditMode();
		Show->SetSceneEditMode(true);
		const bool Saved=Program(Show,2,120.f,false,true);
		Show->SetSceneEditMode(Editing);
		return Saved;
	}

	bool IsOpen(UWorld* World)
	{
		return Active.IsValid() && Active->GetWorld()==World && Active->IsInViewport();
	}

	bool Open(APlayerController* PC,FSimpleDelegate OnBack,FSimpleDelegate OnNext)
	{
		if (!IsValid(PC) || !OnNext.IsBound() || !TSAVOpening66::IsOpening(PC->GetWorld()) || IsOpen(PC->GetWorld())) return false;
		auto* S=ATSAVLightingShow::Find(PC->GetWorld());
		auto* Policy=UTSAVOutputPolicy::Find(PC->GetWorld());
		if (!S || !Policy || S->IsBlind() || S->IsRecording() || S->bNetworkOutput || TSAVOpening66::Playing(PC->GetWorld())) return false;
		Policy->LockAll();
		auto* Widget=CreateWidget<UTSAVLightingShowWidget>(PC);
		if (!Widget) return false;
		Widget->GuideBack=MoveTemp(OnBack);
		Widget->GuideNext=MoveTemp(OnNext);
		Active=Widget;
		Widget->AddToViewport(200);
		return IsOpen(PC->GetWorld());
	}
}

TSharedRef<SWidget> STSAVLightingShowPanel::GuideTarget(int32 Step,TSharedRef<SWidget> Control)
{
	if (GuideStep==INDEX_NONE) return Control;
	return SNew(SBorder).Padding(3)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor_Lambda([this,Step]{
			return GuideStep==Step ? (bGuideDone? FLinearColor(.10f,.78f,.48f) : TSAVDialog::WarmAccent) : FLinearColor::Transparent;
		})[Control];
}

void STSAVLightingShowPanel::AcceptGuideStep(int32 Step)
{
	if (GuideStep==Step) bGuideDone=true;
}

void STSAVLightingShowPanel::EnterGuideStep(int32 Step)
{
	if (Step<0 || Step>5) { FinishGuide(Step>5); return; }
	GuideStep=Step;
	bAdvanced=false;
	if (Step<=1 || Step==5)
	{
		if (CanEdit()) SetEdit(false);
		if (Step==5) PlayScene(2);
	}
	else
	{
		if (!CanEdit()) SetEdit(true);
		if (Step==2) SetDraft(INDEX_NONE);
		if (Step>=3 && DraftNumber!=2) SetDraft(2);
		if (DraftScroll) DraftScroll->ScrollToStart();
	}
	bGuideDone=false;
	const auto Target=SceneLinks.FindRef(Step==0 ? 1 : Step==5 ? 3 : 2).Pin();
	if (Target && StackList) StackList->ScrollDescendantIntoView(Target,false);
	Status(TEXT("Orange marks the next control. Green means you completed the step. Skip keeps the stored look."));
}

void STSAVLightingShowPanel::FinishGuide(bool bForward)
{
	// Copy the callbacks before detaching this Slate tree.
	const auto Done=bForward ? GuideNext : GuideBack;
	const auto Close=GuideClose;
	if (CanEdit()) SetEdit(false);
	if (auto* S=Show(false); S && !S->IsBlind()) S->Go(bForward ? 3 : 1);
	Close.ExecuteIfBound();
	Done.ExecuteIfBound();
}

TSharedRef<SWidget> STSAVLightingShowPanel::GuideHeader()
{
	if (GuideStep==INDEX_NONE) return SNullWidget::NullWidget;
	namespace D=TSAVDialog;
	auto Nav=[this](int32 Direction)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center)
			.ButtonColorAndOpacity(Direction==1?TSAVDialog::Action:TSAVDialog::Surface).ContentPadding(FMargin(13,9))
			.IsEnabled_Lambda([this,Direction]{return Direction!=1 || bGuideDone;})
			.OnClicked_Lambda([this,Direction]{EnterGuideStep(GuideStep+(Direction<0?-1:1));return FReply::Handled();})
			[SNew(STextBlock).TextStyle(TSAVDialog::CaptionStyle()).Text_Lambda([this,Direction]{
				return FText::FromString(Direction<0?TEXT("Back"):Direction==0?TEXT("Skip"):GuideStep==5?TEXT("Video switcher"):TEXT("Next"));
			})];
	};
	return SNew(SBorder).Visibility(EVisibility::Visible).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(D::Surface).Padding(FMargin(14,10))
		[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,16,0)[SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",12))
				.ColorAndOpacity(D::Accent).Text_Lambda([this]{
					static const TCHAR* Titles[]={TEXT("Preshow"),TEXT("Unlock the stack"),TEXT("Edit the entrance"),
						TEXT("Design a chase"),TEXT("Store the effect"),TEXT("Bring up the host")};
					return FText::FromString(FString::Printf(TEXT("LIGHT SHOW    %d / 6      %s"),GuideStep+1,Titles[GuideStep]));
				})]
			+SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
				.AutoWrapText(true).ColorAndOpacity(D::Label).Text_Lambda([this]{
					static const TCHAR* Copy[]={
						TEXT("Click scene 01 to recall the welcome look. A scene stores the level, color and aim of each light."),
						TEXT("Turn on Edit mode at the upper right. This lets you change a saved scene."),
						TEXT("Choose Edit beside scene 02. The timeline calls this look as the host enters at 4 seconds."),
						TEXT("Pick a color pair on the right. Set the pace in beats per minute and try a moving sweep. The front lights stay steady."),
						TEXT("Click Save chase and play. Watch the rear lights change color. This previews the lighting alone."),
						TEXT("Click scene 03 to stop the chase and light the lectern. The timeline does this automatically at 16 seconds.")};
					return FText::FromString(Copy[GuideStep]);
				})]]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Nav(-1)]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6,0)[Nav(0)]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Nav(1)]];
}

bool STSAVLightingShowPanel::IsWalkOnDraft() const
{
	if (DraftNumber==INDEX_NONE || !World.IsValid() || !CanEdit() || !TSAVOpening66::IsOpening(World.Get())) return false;
	const auto* C=Cue(DraftNumber);
	const auto* TL=World->GetSubsystem<UTSAVTimeline>();
	return C && C->bScene && TL && TL->GetCues().ContainsByPredicate([C](const auto& Event){
		return Event.Type==ETSAVCueType::Lighting && Event.Seconds==4. && Event.SceneId==C->SceneId;
	});
}

void STSAVLightingShowPanel::LoadWalkOn()
{
	if (!IsWalkOnDraft()) return;
	const auto* Scene=Cue(DraftNumber);
	bWarmChase=false;
	bSweep=false;
	WalkBPM=120.f;
	ChaseStrip.Reset();
	for (const auto& SceneWave:Scene->SceneEffects)
	{
		if (!SceneWave.Name.StartsWith(TSAVLightGuide67::Prefix)) continue;
		if (SceneWave.Attribute==TEXT("Dimmer") && ChaseStrip.IsEmpty())
		{
			ChaseStrip=SceneWave.Fixtures;
			WalkBPM=FMath::Clamp(120.f/SceneWave.PeriodSeconds,60.f,180.f);
		}
		if (SceneWave.Attribute==TEXT("Pan")) bSweep=true;
		if (SceneWave.Attribute==TEXT("Red")) bWarmChase=SceneWave.Minimum>.5f;
	}
	if (ChaseStrip.IsEmpty()) bSweep=true;
}

void STSAVLightingShowPanel::WriteWalkOn()
{
	auto* S=Show(false);
	if (!S || !IsWalkOnDraft()) { Status(TEXT("Edit the walk-on scene in this opening first."),false); return; }
	const FString Before=S->CaptureTSAVState();
	const bool Saved=TSAVLightGuide67::Program(S,DraftNumber,WalkBPM,bWarmChase,bSweep);
	Remember(S,Before,Saved);
	if (!Saved) { Status(TEXT("The chase needs at least two rear moving lights in this scene."),false); return; }
	LoadWalkOn();
	if (!S->Go(DraftNumber)) {Status(TEXT("Effect saved. Check fixture assignments before playback."),false);return;}
	AcceptGuideStep(4);
	Status(TEXT("Chase saved to the entrance scene. Save your event to keep this change."));
}

TSharedRef<SWidget> STSAVLightingShowPanel::WalkOnEditor()
{
	namespace D=TSAVDialog;
	auto ColorPair=[this](bool Warm)
	{
		auto Choice=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(7,7)).HAlign(HAlign_Center)
			.ButtonColorAndOpacity_Lambda([this,Warm]{return Warm==bWarmChase?TSAVDialog::Action:TSAVDialog::Surface;})
			.OnClicked_Lambda([this,Warm]{bWarmChase=Warm;AcceptGuideStep(3);return FReply::Handled();})
			[SNew(STextBlock).TextStyle(TSAVDialog::CaptionStyle())
				.Text(FText::FromString(Warm?TEXT("Gold + pink"):TEXT("Aqua + violet")))];
		if (!Warm) ChaseChoice=Choice;
		return Choice;
	};
	auto Save=SNew(SButton).ButtonStyle(D::ButtonStyle()).ButtonColorAndOpacity(D::Action)
		.HAlign(HAlign_Center).ContentPadding(FMargin(8,9))
		.OnClicked_Lambda([this]{WriteWalkOn();return FReply::Handled();})
		[SNew(STextBlock).TextStyle(D::CaptionStyle()).Text(FText::FromString(TEXT("Save chase and play")))];
	ChaseSave=Save;
	// The six swatches read the actual pre-master values from the stack on every repaint.
	auto Strip=SNew(SHorizontalBox);
	for (int32 I=0;I<6;++I)
	{
		Strip->AddSlot().FillWidth(1).Padding(2,0)[SNew(SBox).HeightOverride(15)
			[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([this,I]{
					const auto* S=LastShow.Get();
					const auto* Output=S && ChaseStrip.IsValidIndex(I) ? S->OutputLook(ChaseStrip[I]) : nullptr;
					if (!Output) return TSAVDialog::EdgeColor;
					const auto& A=Output->Attributes;
					const float Gain=FMath::Clamp(A.FindRef(TEXT("Dimmer"))*4.f,0.f,1.f);
					return FLinearColor(Gain*A.FindRef(TEXT("Red")),Gain*A.FindRef(TEXT("Green")),Gain*A.FindRef(TEXT("Blue")));
				})]];
	}
	return SNew(SBox).Visibility_Lambda([this]{return IsWalkOnDraft()?EVisibility::Visible:EVisibility::Collapsed;})
		[SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,3)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
				.ColorAndOpacity(D::Accent).Text(FText::FromString(TEXT("Walk-on chase")))]
			+SVerticalBox::Slot().AutoHeight()[GuideTarget(3,SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(D::Panel).Padding(7)[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[ColorPair(false)]
						+SHorizontalBox::Slot().FillWidth(1)[ColorPair(true)]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,0)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).TextStyle(D::CaptionStyle()).Text(FText::FromString(TEXT("BPM")))]
						+SHorizontalBox::Slot().FillWidth(1).Padding(6,0)[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(D::NumericStyle())
							.MinValue(60.f).MaxValue(180.f).AllowSpin(true).Delta(1.f)
							.Value_Lambda([this]{return WalkBPM;})
							.OnValueChanged_Lambda([this](float V){if(FMath::IsFinite(V))WalkBPM=FMath::Clamp(V,60.f,180.f);})]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SCheckBox)
							.IsChecked_Lambda([this]{return bSweep?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
							.OnCheckStateChanged_Lambda([this](ECheckBoxState V){bSweep=V==ECheckBoxState::Checked;})
							[SNew(STextBlock).TextStyle(D::CaptionStyle()).Text(FText::FromString(TEXT("Sweep")))]]]
				])]
			+SVerticalBox::Slot().AutoHeight().Padding(0,4,0,3)[GuideTarget(4,Save)]
			+SVerticalBox::Slot().AutoHeight().Padding(0,3,0,4)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
				.ColorAndOpacity(D::Muted).Text(FText::FromString(TEXT("Rear lights   /   before master")))]
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Strip]];
}

#if !UE_BUILD_SHIPPING
bool TSAVLightGuide67::Review(UWorld* World,int32 Step)
{
	if (!IsOpen(World)) return false;
	auto P=Active->Preview.Pin();
	return P && P->CheckLightingGuide(Step);
}

bool STSAVLightingShowPanel::CheckLightingGuide(int32 Step)
{
	auto* S=Show(false);
	if (!S || !GuideNext.IsBound()) return false;
	auto Press=[](const TWeakPtr<SButton>& Ref)
	{
		auto Button=Ref.Pin();
		if (!Button) return false;
		Button->SimulateClick();
		return true;
	};
	if (Step==0) return GuideStep==0 && Cue(1) && Cue(2) && Cue(3) && Cue(1)->SceneEffects.IsEmpty() &&
		Cue(2)->SceneEffects.Num()>=6 && Cue(3)->SceneEffects.IsEmpty();
	if (Step<1 || Step>7) return false;
	if (Step>1 && !bGuideDone) return false;
	if (Step>1) EnterGuideStep(Step-1);
	switch (Step)
	{
	case 1: return Press(GuideSceneButtons.FindRef(1)) && S->GetCurrentCue()==1 && bGuideDone;
	case 2: EditModeBox->ToggleCheckedState(); return CanEdit() && bGuideDone;
	case 3: return Press(WalkEdit) && IsWalkOnDraft() && bGuideDone;
	case 4: return Press(ChaseChoice) && bGuideDone;
	case 5:
	{
		if (!Press(ChaseSave) || !bGuideDone || ChaseStrip.Num()<2 || S->GetCurrentCue()!=2) return false;
		auto Sample=[this,S](float Seconds,FName Key){
			S->Seek(Seconds);
			const auto* Output=S->OutputLook(ChaseStrip[0]);
			return Output ? Output->Attributes.FindRef(Key) : -10.f;
		};
		const float P=Sample(1.f,TEXT("Pan"));
		const float R=Sample(1.f,TEXT("Red"));
		const float NextPan=Sample(2.f,TEXT("Pan"));
		const float NextRed=Sample(2.f,TEXT("Red"));
		return P>=0 && R>=0 && FMath::Abs(P-NextPan)>.001f && FMath::Abs(R-NextRed)>.1f &&
			FMath::IsNearlyEqual(P,Sample(1.f,TEXT("Pan")));
	}
	case 6: return Press(GuideSceneButtons.FindRef(3)) && S->GetCurrentCue()==3 && bGuideDone;
	case 7: return true;
	default: return false;
	}
}
#endif
