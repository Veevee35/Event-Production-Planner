// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVSwitcherWidget.h"

#include "Engine/GameInstance.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Imports/TSAVFilePicker.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Misc/App.h"
#include "Rendering/DrawElements.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVBackdropWall.h"
#include "Project/TSAVOpening66.h"
#include "Timeline/TSAVTimeline.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVDialogStyle.h"
#include "TSAVSwitcherCamera.h"
#include "TSAVContentProof.h"
#include "Video/TSAVScreens66.h"
#include "TSAVMultiview.h"
#include "UI/TSAVMainWidget.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SWindow.h"
#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#endif
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVSwitcherWidget)

namespace TSAVSwitch
{
	static const FLinearColor Ink(.012f,.022f,.037f), Card(.035f,.056f,.081f), Key(.081f,.135f,.18f),
		Text(.90f,.95f,1.f), Muted(.58f,.70f,.82f), Live(.91f,.14f,.12f), Next(.055f,.77f,.47f), Aux(.17f,.61f,.94f);
	static const FName Buses[] = { TEXT("Preview"), TEXT("Program"), TEXT("Aux 1"), TEXT("Aux 2") };
	static const TCHAR* Keys[] = { TEXT("PVW"), TEXT("PGM"), TEXT("AUX 1"), TEXT("AUX 2") };

	static const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }
	static FSlateFontInfo Font(int32 Size, bool Bold=false) { return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular", Size); }
	static TSharedRef<STextBlock> Label(const FString& S, FLinearColor Color=Text, int32 Size=11)
	{
		return SNew(STextBlock).Text(FText::FromString(S)).ColorAndOpacity(Color).Font(Font(Size,true))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(FText::FromString(S));
	}
	static FString NameOf(AActor* Actor)
	{
		const auto* Id = IsValid(Actor) ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		return Id && !Id->DisplayName.IsEmpty() ? Id->DisplayName.ToString() : GetNameSafe(Actor);
	}
	static bool Editable(AActor* Actor)
	{
		const auto* Id = IsValid(Actor) ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		return Id && !Id->bLocked;
	}
	static FGuid ConfidenceId(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Target)
	{
		if (!Editable(Switcher) || !Editable(Target) || !Target->IsA<ATSAVConfidenceMonitor>() ||
			Switcher->GetWorld()!=Target->GetWorld()) return {};
		return Target->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId;
	}
	static FTransform Socket(const ATSAVEventScenery* Desk)
	{
		// The console's origin is 6 cm above its bottom. The desk is 76 cm tall.
		FTransform Pose = Desk->GetActorTransform();
		Pose.SetLocation(Pose.TransformPosition(FVector(-12,0,82 + Desk->GetFOHHeightCm())));
		return Pose;
	}

	class SFeed final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFeed) {}
			SLATE_ARGUMENT(ATSAVVideoSwitcher*, Router)
			SLATE_ARGUMENT(FName, Bus)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Router = Args._Router;
			Bus = Args._Bus;
			if (Router.IsValid()) Feed = Router->AcquireBusFeed(Bus);
			Brush.DrawAs = ESlateBrushDrawType::Image;
			SetCanTick(true);
		}

		virtual void Tick(const FGeometry& Geometry, const double Time, const float Delta) override
		{
			SLeafWidget::Tick(Geometry,Time,Delta);
			auto* Device = Router.Get();
			FString Caption = TEXT("No signal");
			UTexture* Texture = Device ? Device->SampleBusFeed(Feed, Caption) : nullptr;
			if (Texture != HeldTexture.Get() || Status != Caption)
			{
				HeldTexture.Reset(Texture);
				Brush.SetResourceObject(Texture);
				Status = Caption;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}
		bool IsAuxMonitor() const { return Bus==Buses[2] || Bus==Buses[3]; }
		virtual FVector2D ComputeDesiredSize(float) const override { return IsAuxMonitor()?FVector2D(84,47.25):FVector2D(368,207); }
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& Geometry,const FSlateRect&,FSlateWindowElementList& Elements,
			int32 Layer,const FWidgetStyle&,bool) const override
		{
			// Final-color scene captures may contain transparency in their alpha channel.
			FSlateDrawElement::MakeBox(Elements,Layer,Geometry.ToPaintGeometry(),HeldTexture.IsValid() ? &Brush : White(),
				ESlateDrawEffect::IgnoreTextureAlpha,HeldTexture.IsValid() ? FLinearColor::White : FLinearColor::Black);
			if (!Status.IsEmpty())
			{
				const bool Small=IsAuxMonitor();
				const auto Origin=Small?FVector2f(7,16):FVector2f(12,10);
				const FString Caption=Small && Status==TEXT("Input unavailable") ? TEXT("Unavailable") : Status;
				FSlateDrawElement::MakeText(Elements,++Layer,Geometry.ToPaintGeometry(Small?FVector2f(77,18):FVector2f(275,28),FSlateLayoutTransform(Origin)),
					Caption,Font(Small?8:12,true),ESlateDrawEffect::None,Text);
			}
			return Layer;
		}
	private:
		FSlateBrush Brush;
		FString Status = TEXT("No signal");
		FName Bus;
		TWeakObjectPtr<ATSAVVideoSwitcher> Router;
		TSharedPtr<FTSAVBusFeed> Feed;
		TStrongObjectPtr<UTexture> HeldTexture;
	};

	static TSharedRef<SButton> Button(const TCHAR* Title, TFunction<void()> Fn, FLinearColor Tint=Key)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Tint)
			.ContentPadding(FMargin(13,8)).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.OnClicked_Lambda([Fn=MoveTemp(Fn)]{Fn();return FReply::Handled();})
			[Label(Title,Tint==Next?Ink:Text,Tint==Live?16:10)];
	}

	static TSharedRef<SWidget> SpeakerTools(TWeakObjectPtr<ATSAVConfidenceMonitor> Monitor)
	{
		auto Body=SNew(SVerticalBox);
		Body->AddSlot().AutoHeight()[Label(TEXT("Speaker timer   /   Private to this monitor"),Aux,12)];
		Body->AddSlot().AutoHeight().Padding(0,8)[SNew(STextBlock).Font(Font(19,true))
			.ColorAndOpacity_Lambda([Monitor]{return FSlateColor(Monitor.IsValid() && Monitor->IsOverrun()?Live:Next);})
			.Text_Lambda([Monitor]{
				if (!Monitor.IsValid() || !Monitor->SpeakerActive()) return FText::FromString(TEXT("Hidden"));
				return FText::FromString(Monitor->SpeakerClock()+(Monitor->SpeakerRunning()?TEXT(""):TEXT("   /   Hold")));
			})];
		auto Minutes=SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(8,5))
			.Text(FText::FromString(TEXT("10"))).ToolTipText(FText::FromString(TEXT("Whole minutes, 1 to 1440. Start replaces this monitor's timer.")));
		Body->AddSlot().AutoHeight()[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1)[Minutes]
			+SHorizontalBox::Slot().AutoWidth().Padding(4,0).VAlign(VAlign_Center)[Label(TEXT("min"),Muted,10)]
			+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Start"),[Monitor,Minutes]{
				const auto Value=Minutes->GetText().ToString().TrimStartAndEnd();
				if (!Value.IsNumeric() || Value.Contains(TEXT(".")) || Value.Len()>4 || FCString::Atoi(*Value)<1 || FCString::Atoi(*Value)>1440)
				{ Minutes->SetText(FText::GetEmpty()); Minutes->SetHintText(FText::FromString(TEXT("1-1440"))); return; }
				if (Editable(Monitor.Get())) Monitor->StartSpeaker(60*FCString::Atoi(*Value));
			},Next)]
			+SHorizontalBox::Slot().AutoWidth().Padding(4,0)[Button(TEXT("Hold / Go"),[Monitor]{if (Editable(Monitor.Get())) Monitor->PauseSpeaker();})]
			+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("+2 min"),[Monitor]{if (Editable(Monitor.Get())) Monitor->ExtendSpeaker(120);})]];
		auto Prompt=SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(8,6))
			.Text(FText::FromString(Monitor.IsValid()?Monitor->SpeakerPrompt():FString()))
			.HintText(FText::FromString(TEXT("Wrap after this slide.")));
		Body->AddSlot().AutoHeight().Padding(0,10,0,5)[Prompt];
		Body->AddSlot().AutoHeight()[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("Show prompt"),[Monitor,Prompt]{
				if (Editable(Monitor.Get()))
				{
					Monitor->PromptSpeaker(Prompt->GetText().ToString());
					Prompt->SetText(FText::FromString(Monitor->SpeakerPrompt()));
				}
			},Next)]
			+SHorizontalBox::Slot().AutoWidth().Padding(4,0)[Button(TEXT("Clear text"),[Monitor,Prompt]{
				if (Editable(Monitor.Get())) Monitor->PromptSpeaker(FString());
				Prompt->SetText(FText::GetEmpty());
			})]
			+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("End & hide"),[Monitor,Prompt]{
				if (Editable(Monitor.Get())) Monitor->ClearSpeaker();
				Prompt->SetText(FText::GetEmpty());
			})]];
		Body->AddSlot().AutoHeight().Padding(0,8,0,0)[Label(TEXT("96 characters max. Prompts are omitted from captures."),Muted,9)];
		return SNew(SBox).WidthOverride(438).IsEnabled_Lambda([Monitor]{return Editable(Monitor.Get());})
			[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(12)[Body]];
	}

	// Discovery lives only as long as the menu. An offline selection stays in the
	// show until the operator explicitly removes it, so its input ID survives.
	class SExternalPicker final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SExternalPicker) {}
			SLATE_ARGUMENT(ATSAVVideoSwitcher*, Router)
			SLATE_ARGUMENT(TFunction<void(FString,FGuid)>, Change)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Device=Args._Router;
			Change=Args._Change;
			ChildSlot[SNew(SBox).WidthOverride(438)
				[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(14)
					[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()[Label(TEXT("External sources"),Text,14)]
						+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,4)
							[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(7).HintText(FText::FromString(TEXT("Find a sender")))
								.OnTextChanged_Lambda([this](const FText& Value){Filter=Value.ToString();Rebuild();})]
						+SVerticalBox::Slot().AutoHeight()[SNew(SBox).MaxDesiredHeight(330)[SAssignNew(List,SScrollBox)]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
							[Label(TEXT("Refreshes every second. Unpatch a routed input before removing it."),Muted,9)]
					]]];
			Scan(true);
			RegisterActiveTimer(1.f,FWidgetActiveTimerDelegate::CreateSP(this,&SExternalPicker::Poll));
		}
	private:
		TWeakObjectPtr<ATSAVVideoSwitcher> Device;
		TFunction<void(FString,FGuid)> Change;
		TSharedPtr<SScrollBox> List;
		FString Filter,NdiStatus,SpoutStatus;
		TArray<FString> Ndi,Spout;
		EActiveTimerReturnType Poll(double,float)
		{
			if (!Device.IsValid()) return EActiveTimerReturnType::Stop;
			Scan(false);
			return EActiveTimerReturnType::Continue;
		}
		void Scan(bool Force)
		{
			if (!Device.IsValid()) return;
			TArray<FString> A,B;
			FString C,D;
			Device->ListExternalSources(A,B,C,D);
			A.Sort();B.Sort();
			if (!Force && A==Ndi && B==Spout && C==NdiStatus && D==SpoutStatus) return;
			Ndi=MoveTemp(A);Spout=MoveTemp(B);NdiStatus=C;SpoutStatus=D;
			Rebuild();
		}
		void Rebuild()
		{
			if (!List || !Device.IsValid()) return;
			List->ClearChildren();
			Group(TEXT("NDI  /  Network"),TEXT("ndi://"),Ndi,NdiStatus);
			Group(TEXT("Spout  /  This PC"),TEXT("spout://"),Spout,SpoutStatus);
		}
		void Group(const FString& Title,const FString& Prefix,const TArray<FString>& Found,const FString& Status)
		{
			List->AddSlot().Padding(0,11,0,5)[Label(Title,Aux)];
			TArray<FString> Names=Found;
			TMap<FString,FGuid> Added;
			for (const auto& Input:Device->Inputs)
				if (Input.Kind==ETSAVVideoInputKind::StreamUrl && Input.StreamUrl.StartsWith(Prefix))
				{
					const auto Name=Input.StreamUrl.Mid(Prefix.Len());
					Added.Add(Name,Input.InputId);
					Names.AddUnique(Name);
				}
			if (Found.IsEmpty()) List->AddSlot().Padding(0,2,0,5)
				[SNew(STextBlock).AutoWrapText(true).Font(Font(10)).ColorAndOpacity(Muted)
					.Text(FText::FromString(Status.IsEmpty()?FString(TEXT("Looking for senders...")):Status))];
			bool Visible=false;
			for (const auto& Name:Names)
			{
				if (!Filter.IsEmpty() && !Name.Contains(Filter)) continue;
				Visible=true;
				const FGuid Id=Added.FindRef(Name);
				const bool OnBus=Id.IsValid() && Device->Buses.ContainsByPredicate([Id](const FTSAVVideoBus& Bus){return Bus.SelectedInputId==Id;});
				const auto Action=Button(OnBus?TEXT("Routed"):Id.IsValid()?TEXT("Remove"):TEXT("+ Add"),
					[Weak=SharedThis(this).ToWeakPtr(),Url=Prefix+Name,Id]{
						if (auto Self=Weak.Pin()) { Self->Change(Url,Id);Self->Rebuild(); }
					},Id.IsValid()?Key:Aux);
				Action->SetEnabled(!OnBus && Editable(Device.Get()));
				List->AddSlot().Padding(0,2,4,2)
					[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Card).Padding(6,3)
						[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(3,0,4,0)[Label(Name,Text,10)]
							+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
								[Found.Contains(Name)?Label(TEXT("Live"),Next,9):Label(TEXT("Offline"),Muted,9)]
							+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(84)[Action]]]];
			}
			if (!Names.IsEmpty() && !Visible) List->AddSlot()[Label(TEXT("No matching senders"),Muted,10)];
		}
	};

	// Store object identities, never a scene's row numbers. The same panel can
	// refresh while cameras and outputs are being enumerated in a different order.
	struct FOpeningLesson
	{
		static constexpr int32 Last=8;
		int32 Step=0;
		bool Accepted=false;
		FGuid Shots[3], Cues[3], OldPreview;
		TWeakObjectPtr<ATSAVMediaSurfaceActor> Walls[3];
		FSimpleDelegate Complete,Previous;
		TMap<int32,TWeakPtr<SButton>> FocusKeys;
		TWeakPtr<SButton> CutKey,NextKey,BackKey,SkipKey;
		FString Hint;

		static bool CutStep(int32 I){return I==6 || I==8;}
		bool IsCut() const {return CutStep(Step) && !Accepted;}
		static int32 BusIndex(int32 I){return I<2 || I==4 ? 1 : I<4 ? 2 : 0;}
		static int32 ShotIndex(int32 I){return I<=4 ? 0 : I<=6 ? 1 : 2;}
		static bool StoreStep(int32 I){return I==4 || CutStep(I);}
		bool HasInput(FGuid Id) const {return Id==Shots[0] || Id==Shots[1] || Id==Shots[2];}
		bool HasOutput(ATSAVMediaSurfaceActor* Wall) const
		{
			return Wall && (Wall==Walls[0].Get() || Wall==Walls[1].Get() || Wall==Walls[2].Get());
		}
		bool Matches(int32 I,FGuid Input,ATSAVMediaSurfaceActor* Screen,int32 Bus) const
		{
			if (CutStep(I) || BusIndex(I)!=Bus) return false;
			return I<3 ? Screen && Screen==Walls[I].Get() : Input==Shots[ShotIndex(I)];
		}
		TSharedPtr<SButton> Target() const {return CutStep(Step)?CutKey.Pin():FocusKeys.FindRef(Step).Pin();}
		bool Linked(ATSAVVideoSwitcher* R) const
		{
			if (!IsValid(R)) return false;
			if (Step<3)
			{
				auto* Screen=Walls[Step].Get();
				return Screen && Screen->GetVideoSwitcher()==R && Screen->VideoBusName==Buses[BusIndex(Step)];
			}
			return R->GetBusInputId(Buses[CutStep(Step)?1:BusIndex(Step)])==Shots[ShotIndex(Step)];
		}
		bool Collect(ATSAVVideoSwitcher* R)
		{
			auto* T=R->GetWorld()->GetSubsystem<UTSAVTimeline>();
			if (!T || T->Playing() || R->IsNDIProgramActive() || !Editable(R)) return false;
			OldPreview=R->GetBusInputId(Buses[0]);
			const double Marks[]={0.,4.,16.};
			for(int32 I=0; I<3; ++I)
			{
				const auto* Cue=T->GetCues().FindByPredicate([&](const auto& C){
					return C.Type==ETSAVCueType::Video && C.SwitcherId==R->SwitcherId &&
						C.Seconds==Marks[I] && C.Action==TEXT("Program");
				});
				if (!Cue || !R->Inputs.ContainsByPredicate([Cue](const FTSAVVideoInput& S){
					return S.InputId==Cue->InputId && !S.NotesOwnerId.IsValid() && !S.bStillUnavailable;
				})) return false;
				Shots[I]=Cue->InputId;
				Cues[I]=Cue->Id;
			}
			if(Shots[0]==Shots[1] || Shots[1]==Shots[2] || Shots[0]==Shots[2]) return false;
			TArray<ATSAVMediaSurfaceActor*> Sides;
			for(TActorIterator<ATSAVMediaSurfaceActor> It(R->GetWorld());It;++It)
			{
				if(It->GetVideoSwitcher()!=R || It->IsA<ATSAVConfidenceMonitor>()) continue;
				if (!Editable(*It)) return false;
				if (It->IsA<ATSAVBackdropWall>())
				{
					if (Walls[2].IsValid()) return false;
					Walls[2]=*It;
				}
				else Sides.Add(*It);
			}
			if (!Walls[2].IsValid() || Sides.Num()!=2) return false;
			const bool bForward=Sides[0]->GetActorLocation().Y<Sides[1]->GetActorLocation().Y;
			Walls[0]=Sides[bForward?0:1];
			Walls[1]=Sides[bForward?1:0];
			return true;
		}
		FString Heading() const
		{
			static const TCHAR* Steps[]={
				TEXT("Connect the left screen"),TEXT("Connect the right screen"),TEXT("Keep the backdrop independent"),
				TEXT("Send the graphic to the backdrop"),TEXT("0 s   /   Hold the welcome graphic"),
				TEXT("Preview the wide shot"),TEXT("4 s   /   Take the wide camera"),
				TEXT("Preview the lectern"),TEXT("16 s   /   Take the close camera")};
			return FString::Printf(TEXT("VIDEO SWITCHER     %d / 9       %s"),Step+1,Steps[Step]);
		}
		FString Instruction() const
		{
			static const TCHAR* Steps[]={
				TEXT("Under Screens, click PGM on the left wall. Program is the picture the audience sees. Click even if it is already red."),
				TEXT("Click PGM on the right wall. Both sides will now follow every Program cut together."),
				TEXT("Click AUX 1 on the stage backdrop. This separate feed keeps the camera off the wall behind the host."),
				TEXT("Under Inputs, click AUX 1 beside the background graphic. Check the small AUX 1 monitor under CUT."),
				TEXT("Click PGM beside the same graphic. Check the red Program monitor, then store this first picture at zero seconds."),
				TEXT("Click PVW on Camera 1. Preview is the green monitor. Check the host's entrance path before switching the audience picture."),
				TEXT("Press CUT between the monitors. The wide shot goes to both side walls. Store this change at four seconds."),
				TEXT("Click PVW on Camera 2. Check the speaker's headroom and microphone in green. The audience still sees Camera 1."),
				TEXT("Press CUT to put Camera 2 on Program. Store the shot at 16 seconds, then rehearse all three changes with the music.")};
			return Steps[Step];
		}
		FString ForwardLabel() const
		{
			return Step==4 ? TEXT("Store at 0 s") : Step==6 ? TEXT("Store at 4 s") :
				Step==8 ? TEXT("Store at 16 s") : TEXT("Next");
		}
	};
	static TWeakObjectPtr<UTSAVSwitcherWidget> GuidedSwitcher;
	class SPanel final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPanel) {} SLATE_ARGUMENT(UTSAVSwitcherWidget*, Owner) SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Owner = Args._Owner;
			Router = Owner->Router;
			Lesson=Owner->OpeningLesson;
			if (Owner->Selection) Owner->Selection->Switcher=SharedThis(this);
			History = Owner->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
			auto Root = SNew(SVerticalBox);
			auto CutButton = Button(TEXT("CUT"),[this] {
				if (CanCut() && (!Lesson || (Ready() && Lesson->IsCut()))) Edit(TEXT("Cut Preview to Program"),[this](ATSAVVideoSwitcher* R){
					R->Cut();
					if (Lesson) ConfirmAction();
					if (Loss.IsValid()) Message=TEXT("Backup taken live. Drill complete.");
					Loss.Invalidate();
				});
			},Live);
			CutButton->SetToolTipText(FText::FromString(TEXT("Swap Preview and Program")));
			CutButton->SetEnabled(TAttribute<bool>::CreateLambda([this]{ return (!Lesson || Lesson->IsCut()) && CanCut(); }));
			if (Lesson)
			{
				Lesson->CutKey=CutButton;
				Root->AddSlot().AutoHeight().Padding(0,0,0,12)[TutorialHeader()];
			}
			else
			{
			Root->AddSlot().AutoHeight().Padding(0,0,0,12)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[Label(NameOf(Router.Get()), Text, 18)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[Button(TEXT("Camera control"),[this]{
						if (Owner.IsValid() && Owner->Main.IsValid()) Owner->Main->OpenVideoPanel(Router.Get(),ETSAVMenuAction::CameraControl);
					})]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[Button(TEXT("Multiview"),[this]{
						if (Owner.IsValid() && Owner->Main.IsValid()) Owner->Main->OpenVideoPanel(Router.Get(),ETSAVMenuAction::Multiview);
					},Aux)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle())
						.Method(EPopupMethod::UseCurrentWindow).ButtonColorAndOpacity(Key).ContentPadding(FMargin(10,6))
						.ToolTipText(FText::FromString(TEXT("Pair Program with a backup and rehearse a simulated loss.")))
						.OnGetMenuContent(this,&SPanel::StandbyMenu)
						.ButtonContent()[Label(TEXT("Backup drill"))]]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[Button(TEXT("Load still..."),[this]{LoadStill();})]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Button(TEXT("Refresh inputs"),[this]
				{
					Edit(TEXT("Refresh video inputs"),[](ATSAVVideoSwitcher* R) { R->DiscoverSources(); });
					Refresh(true);
				})]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Close"),[this] { if (Owner.IsValid()) Owner->RemoveFromParent(); })]];
			Root->AddSlot().AutoHeight().Padding(0,0,0,10)[NDIControls()];
			}
			Root->AddSlot().AutoHeight()
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[Monitor(0)]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(14,0)
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(60)
						[GuideOutline(CutButton,[this]{return Lesson && Lesson->IsCut();})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
						[SNew(STextBlock).Font(Font(10)).Justification(ETextJustify::Center).ColorAndOpacity(Muted)
							.AutoWrapText(true).Text_Lambda([this] {
								if (!Router.IsValid()) return FText::FromString(TEXT("Switcher removed"));
								if (!Editable(Router.Get())) return FText::FromString(TEXT("Switcher locked"));
								if (Loss.IsValid()) return FText::FromString(CanCut()?TEXT("Confirm backup live"):TEXT("Restore backup on PVW or end drill"));
								if (!CanCut()) return FText::FromString(TEXT("Select another input on PVW"));
								return FText::FromString(TEXT("Take preview live"));
							})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,18,0,0)
						[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[AuxMonitor(2)]
							+SHorizontalBox::Slot().FillWidth(1).Padding(4,0,0,0)[AuxMonitor(3)]]]
				+SHorizontalBox::Slot().AutoWidth()[Monitor(1)]];
			Root->AddSlot().AutoHeight()[SAssignNew(CameraKeys,SHorizontalBox)];
			auto Patch=SNew(SVerticalBox);
			Patch->AddSlot().AutoHeight().Padding(0,10,0,7)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(.52f).VAlign(VAlign_Center)[Label(TEXT("Inputs"), Text, 13)]
				+SHorizontalBox::Slot().FillWidth(.48f).Padding(12,0,0,0).VAlign(VAlign_Center)
					[SNew(STextBlock).Font(Font(12,true)).ColorAndOpacity_Lambda([this]{return ProgramCount+PreviewCount+AuxCount+DirectCount ? Text : FLinearColor(1.f,.63f,.27f);})
						.Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("Screens    %d PGM    %d PVW    %d Aux    %d Direct"),ProgramCount,PreviewCount,AuxCount,DirectCount));})]];
			Patch->AddSlot().FillHeight(1)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(.52f).Padding(0,0,10,0)[SAssignNew(Inputs,SScrollBox)]
				+SHorizontalBox::Slot().FillWidth(.48f).Padding(12,0,0,0)[SAssignNew(Outputs,SScrollBox)]];
			Patch->AddSlot().AutoHeight().Padding(0,10,0,10)
			[SNew(STextBlock).ColorAndOpacity(Muted).Font(Font(10)).AutoWrapText(true)
				.Text_Lambda([this]{return FText::FromString(!Router.IsValid() ? TEXT("This switcher was removed. Reopen Video switcher from Quick tools.") :
					Message.IsEmpty() ? TEXT("Choose a bus beside each screen, then press the same key beside an input. CUT swaps PVW and PGM. AUX stays independent.") : Message);})];
			if (!Lesson) Patch->AddSlot().AutoHeight()
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,9,0)
					[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Key)
						.ContentPadding(FMargin(11,7)).VAlign(VAlign_Center)
						.ToolTipText(FText::FromString(TEXT("Choose NDI network senders or Spout senders running on this PC.")))
						.OnGetMenuContent_Lambda([this]{
							TWeakPtr<SPanel> Weak=SharedThis(this);
							return SNew(SExternalPicker).Router(Router.Get()).Change([Weak](FString Url,FGuid Id){
								if (auto Panel=Weak.Pin()) Panel->External(Url,Id);
							});
						}).ButtonContent()[Label(TEXT("External sources"),Text,11)]]
				+SHorizontalBox::Slot().FillWidth(.27f).Padding(0,0,6,0)
					[SAssignNew(SourceName,SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(9).HintText(FText::FromString(TEXT("Input name")))]
				+SHorizontalBox::Slot().FillWidth(.73f).Padding(0,0,8,0)
					[SAssignNew(Address,SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(9).HintText(FText::FromString(TEXT("Stream URL, ndi://name or spout://name")))]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Add input"),[this]{AddStream();},Next)]];
			Root->AddSlot().FillHeight(1)[Patch];
			ChildSlot[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(0)
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
					[SNew(SBox).WidthOverride(990).HeightOverride(722)
						[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(18)[Root]]]]];
			Refresh(true);
		}

		virtual void Tick(const FGeometry& Geometry, const double Time, const float Delta) override
		{
			SCompoundWidget::Tick(Geometry,Time,Delta);
			if (Loss.IsValid() && (!Router.IsValid() || Router->GetBusInputId(Buses[1])!=Loss || Router->GetStandby(Loss)!=Backup))
				Loss.Invalidate();
			if (Lesson && (!Router.IsValid() || !TSAVOpening66::IsOpening(Router->GetWorld())))
			{
				Leave(Owner.IsValid() && Owner->GetWorld() && TSAVOpening66::IsOpening(Owner->GetWorld()) ?
					Lesson->Complete : FSimpleDelegate());
				return;
			}
			if (Time >= NextRefresh) { NextRefresh = Time + .25; Refresh(false); }
		}
	private:
		TWeakObjectPtr<UTSAVSwitcherWidget> Owner;
		TWeakObjectPtr<ATSAVVideoSwitcher> Router;
		TWeakObjectPtr<UTSAVCommandSubsystem> History;
		TSharedPtr<FOpeningLesson> Lesson;
		TSharedPtr<SScrollBox> Inputs, Outputs;
		TSharedPtr<SHorizontalBox> CameraKeys;
		TSharedPtr<SEditableTextBox> SourceName, Address;
		FString Message;
		uint32 ListHash = 0;
		double NextRefresh = 0.;
		int32 ProgramCount = 0, PreviewCount = 0, AuxCount = 0, DirectCount = 0;
		FString SenderName;

		TSharedRef<SWidget> GuideOutline(TSharedRef<SButton> Control,TFunction<bool()> Focus)
		{
			if (!Lesson) return Control;
			return SNew(SBorder).BorderImage(White()).Padding(3)
				.BorderBackgroundColor_Lambda([Focus]{
					return Focus()?FSlateColor(FLinearColor(1.f,.55f,.055f)):FSlateColor(FLinearColor::Transparent);
				})[Control];
		}
		bool Ready() const
		{
			return Lesson && Router.IsValid() && Owner.IsValid() && History.IsValid() &&
				!History->ShowLocked() && Editable(Router.Get()) && !Router->IsNDIProgramActive() &&
				TSAVOpening66::IsOpening(Router->GetWorld()) && !TSAVOpening66::Playing(Router->GetWorld());
		}
		void ConfirmAction()
		{
			Lesson->Accepted=Lesson->Linked(Router.Get());
			Lesson->Hint=Lesson->Accepted ? FString() : TEXT("The route did not take. Check the selected screen or source.");
		}
		void MarkTarget()
		{
			if (!Lesson || FOpeningLesson::CutStep(Lesson->Step)) return;
			if (auto Target=Lesson->Target())
				(Lesson->Step<3?Outputs:Inputs)->ScrollDescendantIntoView(Target,false,EDescendantScrollDestination::IntoView);
		}
		void GoToMark(int32 Step)
		{
			if (!Ready()) {Lesson->Hint=TEXT("Pause the timeline and unlock the switcher to continue."); return;}
			auto* R=Router.Get();
			const int32 Shot=Lesson->ShotIndex(Step);
			// Freeze the host at a useful framing mark. Keep the previous
			// picture on Program until the operator actually presses CUT.
			FString Why;
			if (!TSAVOpening66::Recall(R->GetWorld(),Shot==2 ? 16. : Shot==1 ? 9.6 : 0.,false,Why))
			{
				Lesson->Hint=Why;
				return;
			}
			if (Shot>0)
			{
				const bool bCut=Lesson->CutStep(Step);
				if (!R->SetBusInput(Buses[1],Lesson->Shots[Shot-1]) ||
					!R->SetBusInput(Buses[0],Lesson->Shots[bCut ? Shot : Shot==1 ? 2 : 0]))
				{
					Lesson->Hint=TEXT("A camera is unavailable. Restore the opening sources before continuing.");
					return;
				}
			}
			else if (Lesson->OldPreview.IsValid()) R->SetBusInput(Buses[0],Lesson->OldPreview);
			Lesson->Accepted=false;
			Lesson->Step=Step;
			Lesson->Hint.Reset();
			Message.Reset();
			MarkTarget();
		}
		void Leave(FSimpleDelegate After)
		{
			if (Ready())
			{
				FString Ignored;
				if (TSAVOpening66::Recall(Router->GetWorld(),0,false,Ignored) && Lesson->OldPreview.IsValid())
					Router->SetBusInput(Buses[0],Lesson->OldPreview);
			}
			GuidedSwitcher.Reset();
			if (Owner.IsValid()) Owner->RemoveFromParent();
			After.ExecuteIfBound();
		}
		void Forward(bool Skip)
		{
			if (!Ready()) {Lesson->Hint=TEXT("Pause the timeline and unlock the switcher to continue."); return;}
			auto* R=Router.Get();
			const int32 I=Lesson->Step;
			if (Skip && !Lesson->Linked(R))
			{
				const FName Bus=Buses[Lesson->BusIndex(I)];
				if (I<3) SetOutput(Lesson->Walls[I].Get(),Bus);
				else Route(Lesson->Shots[Lesson->ShotIndex(I)],Lesson->CutStep(I)?Buses[1]:Bus);
			}
			if ((!Lesson->Accepted && !Skip) || !Lesson->Linked(R))
			{
				Lesson->Hint=TEXT("Select the amber control to confirm the route.");
				return;
			}
			if (!Skip && Lesson->StoreStep(I))
			{
				auto* T=R->GetWorld()->GetSubsystem<UTSAVTimeline>();
				const auto* Prior=T ? T->FindCue(Lesson->Cues[Lesson->ShotIndex(I)]) : nullptr;
				if (!Prior) {Lesson->Hint=TEXT("This opening cue is missing. Check the timeline."); return;}
				FTSAVTimelineCue Cue=*Prior;
				Cue.InputId=R->GetBusInputId(Buses[1]);
				if (!T->SaveCue(Cue)) {Lesson->Hint=TEXT("Pause playback and timecode before storing the shot."); return;}
			}
			if (I==FOpeningLesson::Last) Leave(Lesson->Complete);
			else GoToMark(I+1);
		}
		TSharedRef<SWidget> TutorialHeader()
		{
			auto Back=Button(TEXT("Back"),[this]{
				if (Lesson->Step>0) GoToMark(Lesson->Step-1);
				else Leave(Lesson->Previous.IsBound()?Lesson->Previous:Lesson->Complete);
			});
			auto Skip=Button(TEXT("Skip"),[this]{Forward(true);});
			auto Advance=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Action)
				.ContentPadding(FMargin(8,9)).HAlign(HAlign_Center)
				.IsEnabled_Lambda([this]{return Lesson->Accepted && Lesson->Linked(Router.Get());})
				.OnClicked_Lambda([this]{Forward(false);return FReply::Handled();})
				[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Text)
					.Text_Lambda([this]{return FText::FromString(Lesson->ForwardLabel());})];
			Lesson->BackKey=Back;
			Lesson->SkipKey=Skip;
			Lesson->NextKey=Advance;
			return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Card).Padding(13)
				[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,10,0)
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()
					[SNew(STextBlock).Font(Font(13,true)).ColorAndOpacity(Aux)
						.Text_Lambda([this]{return FText::FromString(Lesson->Heading());})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
					[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Text).WrapTextAt(570)
						.Text_Lambda([this]{return FText::FromString(Lesson->Instruction());})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
					[SNew(STextBlock).Font(Font(10,true)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.ColorAndOpacity_Lambda([this]{return FSlateColor(Lesson->Accepted?Next:TSAVDialog::WarmAccent);})
						.Text_Lambda([this]{
							if (!Lesson->Hint.IsEmpty()) return FText::FromString(Lesson->Hint);
							return FText::FromString(Lesson->Accepted ?
								(Lesson->StoreStep(Lesson->Step)?TEXT("Program ready. Store the shot on the timeline."):TEXT("Route confirmed. Continue with Next.")) :
								TEXT("Use the amber outline. Skip applies the suggested route."));
						})]]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().Padding(3,0)[Back]
					+SHorizontalBox::Slot().AutoWidth().Padding(3,0)[Skip]
					+SHorizontalBox::Slot().AutoWidth().Padding(3,0)[SNew(SBox).WidthOverride(120)[Advance]]
					+SHorizontalBox::Slot().AutoWidth().Padding(3,0)[Button(TEXT("Exit"),[this]{Leave(Lesson->Complete);})]]];
		}
		TSharedRef<SWidget> NDIControls()
		{
			SenderName = Router.IsValid() ? Router->GetNDIProgramName() : FString();
			const auto Running = [this] { return Router.IsValid() && Router->IsNDIProgramActive(); };
			const auto Status = [this] {
				return Router.IsValid() ? FText::FromString(Router->GetNDIProgramStatus()) : FText::GetEmpty();
			};
			return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Card).Padding(FMargin(10,5))
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
						[Label(TEXT("NDI   /   Program"), Aux)]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[SNew(SBox).WidthOverride(250)
							[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(8,6)).HintText(FText::FromString(TEXT("NDI sender name")))
								.ToolTipText(FText::FromString(TEXT("Choose this name in your NDI receiver.")))
								.IsEnabled_Lambda([this,Running]{return !Running() && Editable(Router.Get());})
								.Text_Lambda([this,Running]{return FText::FromString(Running()?Router->GetNDIProgramName():SenderName);})
								.OnTextChanged_Lambda([this](const FText& Value){SenderName=Value.ToString();})]]
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(14,0)
						[SNew(STextBlock).Font(Font(10,true)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							.ColorAndOpacity_Lambda([Running]{return Running()?Next:Text;})
							.Text_Lambda(Status).ToolTipText_Lambda(Status)]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(16,7))
							.ToolTipText(FText::FromString(TEXT("Share Program video on the network at 1080p30. Closing this panel leaves the sender running. Stop NDI here to end the feed.")))
							.IsEnabled_Lambda([this,Running]{return Running() || Editable(Router.Get());})
							.ButtonColorAndOpacity_Lambda([Running]{return Running()?Live:Next;})
							.OnClicked_Lambda([this,Running]{
								if (Running()) Router->StopNDIProgram();
								else if (Editable(Router.Get())) Router->StartNDIProgram(SenderName);
								return FReply::Handled();
							})
							[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Ink)
								.Text_Lambda([Running]{return FText::FromString(Running()?TEXT("Stop NDI"):TEXT("Start NDI"));})]]];
		}

		FGuid Loss, Backup, OriginalPreview;

		void StartDrill(FGuid Primary)
		{
			Edit(TEXT("Rehearse source loss"),[this,Primary](ATSAVVideoSwitcher* R){
				const FGuid Before=R->GetBusInputId(Buses[0]);
				if (!R->CueStandby(Primary))
				{
					Message=TEXT("Unable to cue backup. Check the pair and Program source.");
					return;
				}
				Loss=Primary;
				Backup=R->GetStandby(Primary);
				OriginalPreview=Before;
				Message=TEXT("Simulated loss on this monitor only. Verify the backup on Preview. CUT changes real Program.");
			});
			FSlateApplication::Get().DismissAllMenus();
		}

		void CancelDrill()
		{
			if (Router.IsValid() && Router->GetBusInputId(Buses[1])==Loss && Router->GetBusInputId(Buses[0])==Backup)
				Edit(TEXT("End loss rehearsal"),[this](ATSAVVideoSwitcher* R){
					const auto* Previous=R->Inputs.FindByPredicate([this](const auto& I){return I.InputId==OriginalPreview;});
					if (Previous && (Previous->Kind!=ETSAVVideoInputKind::CameraFeed || IsValid(Previous->ProviderActor.Get())))
						R->SetBusInput(Buses[0],OriginalPreview);
				});
			Loss.Invalidate();
			Message=TEXT("Drill ended. Program was not taken.");
			FSlateApplication::Get().DismissAllMenus();
		}

		TSharedRef<SWidget> StandbyMenu()
		{
			auto Menu=SNew(SVerticalBox);
			if (!Router.IsValid()) return Menu;
			const auto Primary=Router->GetBusInputId(Buses[1]);
			const auto BackupId=Router->GetStandby(Primary);
			Menu->AddSlot().AutoHeight().Padding(3)[Label(TEXT("PROGRAM   /   ")+Router->GetBusInputLabel(Buses[1]).ToString(),Aux)];
			Menu->AddSlot().AutoHeight().Padding(3,6)
				[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Text).AutoWrapText(true)
					.Text(FText::FromString(TEXT("Pair the current Program input below. Simulating loss masks this local monitor and routes the backup to real Preview. CUT is the only step here that changes Program.")))];
			if (Loss.IsValid())
				Menu->AddSlot().AutoHeight().Padding(3)[Button(TEXT("End drill without taking"),[this]{CancelDrill();},Next)];
			else if (Editable(Router.Get()) && Primary.IsValid())
			{
				if (BackupId.IsValid())
				{
					Menu->AddSlot().AutoHeight().Padding(3)[Button(TEXT("Simulate loss   /   cue backup on PVW"),[this,Primary]{StartDrill(Primary);},Next)];
					Menu->AddSlot().AutoHeight().Padding(3)[Button(TEXT("Unpair backup"),[this,Primary]{
						Edit(TEXT("Clear backup"),[Primary](auto* R){R->SetStandby(Primary,{});});
						FSlateApplication::Get().DismissAllMenus();
					})];
				}
				auto List=SNew(SScrollBox);
				int32 Count=0;
				for (const auto& Input:Router->Inputs)
				{
					if (Input.InputId==Primary || Input.NotesOwnerId.IsValid()) continue;
					++Count;
					const auto Id=Input.InputId;
					const FString Title=(Id==BackupId?TEXT("PAIRED   /   "):TEXT("Pair   /   "))+Input.Label.ToString();
					List->AddSlot().Padding(3)[Button(*Title,[this,Primary,Id]{
						Edit(TEXT("Pair backup"),[this,Primary,Id](auto* R){
							Message=R->SetStandby(Primary,Id)?TEXT("Backup paired. Open Backup drill to rehearse."):TEXT("Input not available.");
						});
						FSlateApplication::Get().DismissAllMenus();
					},Id==BackupId?Aux:Key)];
				}
				if (Count) Menu->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(230)[List]];
				else Menu->AddSlot().AutoHeight()[Label(TEXT("Add another public input to pair."),Muted)];
			}
			else Menu->AddSlot().AutoHeight()[Label(TEXT("Unlock the switcher and select Program."),Muted)];
			return SNew(SBox).WidthOverride(394)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Card).Padding(10)[Menu]];
		}

		bool CanCut() const
		{
			return Router.IsValid() && Editable(Router.Get()) && Router->GetBusInputId(Buses[0]).IsValid()
				&& Router->GetBusInputId(Buses[0]) != Router->GetBusInputId(Buses[1])
				&& (!Loss.IsValid() || (Router->GetBusInputId(Buses[1])==Loss && Router->GetBusInputId(Buses[0])==Backup &&
					Router->GetStandby(Loss)==Backup));
		}
		TSharedRef<SWidget> Monitor(int32 Index)
		{
			const auto Color = Index ? Live : Next;
			const auto Bus = Buses[Index];
			return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Color).Padding(2)
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()
					[SNew(SOverlay)
						+SOverlay::Slot()[SNew(SFeed).Router(Router.Get()).Bus(Bus)]
						+SOverlay::Slot()[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor::Black)
							.Visibility_Lambda([this,Index]{return Index==1 && Loss.IsValid()?EVisibility::Visible:EVisibility::Collapsed;})
							.HAlign(HAlign_Center).VAlign(VAlign_Center)
							[SNew(SVerticalBox)
								+SVerticalBox::Slot().AutoHeight()[Label(TEXT("SIMULATED LOSS   /   Monitor only"),Live,12)]
								+SVerticalBox::Slot().AutoHeight().Padding(0,9)[Button(TEXT("End drill"),[this]{CancelDrill();})]]]]
					+SVerticalBox::Slot().AutoHeight()
						[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Card).Padding(FMargin(10,6))
							[SNew(SBox).WidthOverride(348)[SNew(STextBlock).Font(Font(11,true))
								.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(Text).Text_Lambda([this,Bus]
								{
									return FText::FromString(Bus.ToString().ToUpper() + TEXT("     ") +
										(Router.IsValid()? Router->GetBusInputLabel(Bus).ToString() : FString()));
								})]]]];
		}
		TSharedRef<SWidget> AuxMonitor(int32 Index)
		{
			const auto Bus=Buses[Index];
			return SNew(SVerticalBox)
				.ToolTipText_Lambda([this,Bus]{
					return FText::FromString(Bus.ToString()+TEXT("   /   ")+
						(Router.IsValid()?Router->GetBusInputLabel(Bus).ToString():FString()));})
				+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,0,0,4)
					[Label(Keys[Index],Aux,10)]
				+SVerticalBox::Slot().AutoHeight()
					[SNew(SBox).HeightOverride(50)
						[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Aux).Padding(1)
							[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
								[SNew(SFeed).Router(Router.Get()).Bus(Bus)]]]];
		}
		void Edit(const TCHAR* Title,TFunctionRef<void(ATSAVVideoSwitcher*)> Fn)
		{
			if (!History.IsValid() || !Router.IsValid()) return;
			if (!Editable(Router.Get())) { Message=TEXT("Unlock the switcher to change its inputs."); return; }
			const auto Before = Router->CaptureTSAVState();
			Message.Reset();
			Fn(Router.Get());
			History->CommitAppliedActorState(Router.Get(),Before,FText::FromString(Title));
		}
		void RouteMonitor(ATSAVMediaSurfaceActor* Target, FGuid Input, const FString& NotesPath=FString())
		{
			if (!History.IsValid() || !Router.IsValid() || !IsValid(Target)) return;
			if (!Editable(Router.Get()) || !Editable(Target)) { Message=TEXT("Unlock the switcher and confidence monitor first."); return; }
			auto* Device = Router.Get();
			const TArray<FString> Before = {Device->CaptureTSAVState(),Target->CaptureTSAVState()};
			const bool bNotes = !NotesPath.IsEmpty();
			Message.Reset();
			const bool bRouted = bNotes ? UTSAVSwitcherWidget::LoadConfidenceNotes(Device,Target,NotesPath,Message) :
				UTSAVSwitcherWidget::RouteConfidenceInput(Device,Target,Input);
			History->CommitAppliedActorStates({Device,Target},Before,FText::FromString(bNotes?TEXT("Load speaker notes"):TEXT("Route confidence monitor")));
			if (bRouted)
				Message=NameOf(Target)+(bNotes?TEXT(" is showing notes. Keep the image in place to reopen this show."):
					TEXT(" follows this input directly. Select a bus to follow the switcher again."));
			else if (Message.IsEmpty()) Message=TEXT("Input unavailable. Refresh inputs to find active sources.");
			Refresh(false);
		}
		void LoadStill(TWeakObjectPtr<ATSAVMediaSurfaceActor> Target={})
		{
			if(FApp::IsUnattended())return;
			if(!Editable(Router.Get())){Message=TEXT("Unlock the switcher before adding an image.");return;}
			const bool bNotes=!Target.IsExplicitlyNull();
			if(bNotes && !Editable(Target.Get())){Message=TEXT("Unlock the confidence monitor before loading notes.");return;}
			FString Selected;
#if PLATFORM_WINDOWS
			const auto Window=FSlateApplication::Get().FindWidgetWindow(AsShared());
			if(!Window || !Window->GetNativeWindow())return;
			WCHAR Filename[4096]={};
			OPENFILENAMEW File={};
			File.lStructSize=sizeof(File);
			File.hwndOwner=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
			File.lpstrFile=Filename;
			File.nMaxFile=UE_ARRAY_COUNT(Filename);
			File.lpstrTitle=bNotes?L"Show speaker notes on this confidence monitor":L"Load a local still image";
			File.lpstrFilter=L"PNG or JPEG image\0*.png;*.jpg;*.jpeg\0";
			File.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST;
			if(!::GetOpenFileNameW(&File))return;
			Selected=Filename;
#elif PLATFORM_MAC || PLATFORM_LINUX
			if(!TSAVFiles::Choose(Selected,Message))return;
#else
			return;
#endif
			if(bNotes)
			{
				RouteMonitor(Target.Get(),FGuid(),Selected);
				return;
			}
			Edit(TEXT("Load still image"),[this,Selected](ATSAVVideoSwitcher* R){
				if(!R->AddStillInput(Selected,Message).IsValid())return;
				Refresh(true);
				Inputs->ScrollToEnd();
				Message=TEXT("Still loaded. Press its AUX 1 key for the default backdrop. Keep the image in place when reopening the show.");
			});
		}
		void External(const FString& Url,FGuid Id)
		{
			Edit(Id.IsValid()?TEXT("Remove external input"):TEXT("Add external input"),[&](ATSAVVideoSwitcher* R){
				if (Id.IsValid())
				{
					if (R->Buses.ContainsByPredicate([Id](const FTSAVVideoBus& Bus){return Bus.SelectedInputId==Id;}))
					{ Message=TEXT("Choose another input for this bus first."); return; }
					R->RemoveInput(Id);
				}
				else if (!R->AddExternalInput(Url).IsValid()) {Message=TEXT("Unable to add this sender.");return;}
				Refresh(true);
				if (!Id.IsValid()) Inputs->ScrollToEnd();
			});
		}
		void AddStream()
		{
			const FString Url = Address->GetText().ToString().TrimStartAndEnd();
			if (Url.IsEmpty()) { Message=TEXT("Enter a stream URL or choose External sources."); return; }
			Edit(TEXT("Add video input"),[this,&Url](ATSAVVideoSwitcher* R)
			{
				if (R->AddStreamInput(SourceName->GetText(),Url).IsValid())
				{
					SourceName->SetText(FText::GetEmpty());
					Address->SetText(FText::GetEmpty());
					Refresh(true);
					Inputs->ScrollToEnd();
				}
			});
		}

		void SetOutput(ATSAVMediaSurfaceActor* Surface,FName Bus)
		{
			if (!History.IsValid() || !IsValid(Surface) || !Router.IsValid()) return;
			if (!Editable(Surface)) { Message=TEXT("Unlock this screen to change its routing."); return; }
			const FString Before = Surface->CaptureTSAVState();
			Surface->SetVideoRoute(Router.Get(),Bus);
			History->CommitAppliedActorState(Surface,Before,FText::FromString(TEXT("Route screen video")));
			Message = Surface->IsCanvasMappingValid() ? FString() : TEXT("This screen is outside its processor canvas. Check the wall settings.");
			Refresh(false);
		}
		void Route(FGuid Input,FName Bus)
		{
			Edit(TEXT("Route video input"),[this,Bus,Input](ATSAVVideoSwitcher* R) {
				if (!R->SetBusInput(Bus,Input)) Message=TEXT("Input unavailable. Refresh inputs to find active sources.");
			});
		}
		// Keep all twelve camera choices visible above the scrolling patch list.
		// Cueing is deliberately Preview-only. Taking the shot live still needs CUT.
		void BuildCameraKeys()
		{
			CameraKeys->ClearChildren();
			TArray<const FTSAVVideoInput*> Cameras;
			for (const auto& Source : Router->Inputs)
			{
				if (Source.Kind==ETSAVVideoInputKind::CameraFeed) Cameras.Add(&Source);
				if (Cameras.Num()==FTSAVEventVideo::MaxFeeds) break;
			}
			if (Lesson || Cameras.Num()<=4) return;
			CameraKeys->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,12,10,0)[Label(TEXT("Cue preview"),Next,11)];
			for (const auto* Source : Cameras)
			{
				const FGuid Id=Source->InputId;
				const FString Name=Source->Label.ToString();
				int32 Divider;
				const FString Caption=Name.FindChar(TEXT('|'),Divider) && Divider>0 ? Name.Left(Divider).TrimEnd() : Name;
				CameraKeys->AddSlot().FillWidth(1).Padding(2,12,2,0)
					[SNew(SBox).HeightOverride(34)
						[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.ContentPadding(FMargin(2))
							.ToolTipText(FText::FromString(TEXT("Cue on Preview   /   ")+Name))
							.ButtonColorAndOpacity_Lambda([this,Id] {
								if (Router.IsValid() && Router->GetBusInputId(Buses[0])==Id) return Next;
								if (Router.IsValid() && Router->GetBusInputId(Buses[1])==Id) return Live;
								return Key;
							})
							.OnClicked_Lambda([this,Id]{Route(Id,Buses[0]);return FReply::Handled();})
							[SNew(STextBlock).Text(FText::FromString(Caption)).Font(Font(10,true))
								.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity_Lambda([this,Id]{
									return Router.IsValid() && Router->GetBusInputId(Buses[0])==Id ? Ink : Text;
								})]]];
			}
		}
		TSharedRef<SWidget> DirectInputs(TWeakObjectPtr<ATSAVMediaSurfaceActor> Target)
		{
			auto List = SNew(SScrollBox);
			bool bAny = false;
			if (Target.IsValid() && Router.IsValid())
			{
				const bool bDirect=Target->GetVideoSwitcher()==Router.Get() && ATSAVVideoSwitcher::IsConfidenceBus(Target->VideoBusName);
				const auto Selected=bDirect ? Router->GetBusInputId(Target->VideoBusName) : FGuid();
				for (const auto& Source : Router->Inputs)
				{
					const FGuid Id=Source.InputId;
					if (Source.NotesOwnerId.IsValid() && Source.NotesOwnerId!=ConfidenceId(Router.Get(),Target.Get())) continue;
					const auto Title=Source.bStillUnavailable ? TEXT("Missing / ")+Source.Label.ToString() : Source.Label.ToString();
					auto Choice=Button(*Title,[this,Target,Id]{
						RouteMonitor(Target.Get(),Id);
						FSlateApplication::Get().DismissAllMenus();
					},Selected==Id ? Next : Key);
					Choice->SetEnabled(!Source.bStillUnavailable);
					if (!Source.StillPath.IsEmpty()) Choice->SetToolTipText(FText::FromString(Source.StillPath));
					List->AddSlot().Padding(0,2,4,2)[Choice];
					bAny=true;
				}
			}
			if (!bAny) List->AddSlot()[Label(TEXT("Add an input or load notes first."),Muted,10)];
			return SNew(SBox).WidthOverride(300).MaxDesiredHeight(280)
				[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(6)[List]];
		}
		TSharedRef<SWidget> Row(const FString& Title,FGuid Input,TWeakObjectPtr<ATSAVMediaSurfaceActor> Target={})
		{
			auto Line = SNew(SHorizontalBox);
			auto Name=SNew(SVerticalBox);
			Name->AddSlot().AutoHeight()[Label(Title,Text,10)];
			if (Input.IsValid() && Router.IsValid() && Router->Inputs.ContainsByPredicate([Input](const FTSAVVideoInput& Source){
				return Source.InputId==Input && Source.Kind==ETSAVVideoInputKind::StreamUrl &&
					(Source.StreamUrl.StartsWith(TEXT("ndi://")) || Source.StreamUrl.StartsWith(TEXT("spout://")));
			}))
				Name->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(Aux)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text_Lambda([this,Input]{
						return Router.IsValid()?FText::FromString(Router->GetExternalStatus(Input)):FText::GetEmpty();
					})];
			if (Target.IsValid())
			{
				Name->AddSlot().AutoHeight().Padding(0,1,0,0)
					[SNew(STextBlock).Font(Font(9)).ColorAndOpacity_Lambda([Target]{
						return Target.IsValid() && Target->HasDiagnosticTexture()?TSAVDialog::WarmAccent:Muted;
					})
						.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.Text_Lambda([this,Target]{
							if (Target.IsValid() && Target->HasDiagnosticTexture())
								return FText::FromString(TEXT("Test pattern active"));
							if (!Target.IsValid() || !Router.IsValid() || Target->GetVideoSwitcher()!=Router.Get())
								return FText::FromString(TEXT("Choose an output"));
							const auto Bus=Target->VideoBusName;
							if (ATSAVVideoSwitcher::IsConfidenceBus(Bus))
								return FText::FromString(Router->GetBusInputId(Bus).IsValid() ?
									TEXT("Direct / ")+Router->GetBusInputLabel(Bus).ToString() : FString(TEXT("Choose a new input")));
							if (!Router->GetBusInputId(Bus).IsValid())
								return FText::FromString(TEXT("Choose an input for ")+Bus.ToString());
							return Router->GetBusInputLabel(Bus);
						})];
			}
			Line->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(8,0,6,0)[Name];
			for (int32 Index=0; Index<4; ++Index)
			{
				const FName Bus = Buses[Index];
				const FLinearColor Active = Index==0 ? Next : Index==1 ? Live : Aux;
				auto IsActive = [this,Bus,Input,Target] {
					if (!Router.IsValid()) return false;
					return Input.IsValid() ? Router->GetBusInputId(Bus)==Input :
						Target.IsValid() && Target->GetVideoSwitcher()==Router.Get() && Target->VideoBusName==Bus;
				};
				auto Highlight=[this,Input,Target,Index]{
					return Lesson && !Lesson->Accepted && Lesson->Matches(Lesson->Step,Input,Target.Get(),Index);
				};
				auto RouteButton=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.ButtonColorAndOpacity_Lambda([IsActive,Active] { return IsActive()?Active:Key; })
					.ToolTipText(FText::FromString(Title+TEXT("   /   ")+Bus.ToString()))
					.OnClicked_Lambda([this,Input,Target,Bus,Highlight]{
						if (Lesson && (!Ready() || !Highlight()))
						{
							Lesson->Hint=Lesson->Accepted ? TEXT("Route confirmed. Advance to the next instruction.") :
								TEXT("Follow the amber outline to match the opening cue.");
							return FReply::Handled();
						}
						if (Input.IsValid()) Route(Input,Bus);
						else SetOutput(Target.Get(),Bus);
						if (Lesson) ConfirmAction();
						return FReply::Handled();
					})
					[SNew(STextBlock).Font(Font(10,true)).Text(FText::FromString(Keys[Index]))
						.ColorAndOpacity_Lambda([IsActive]{return IsActive()?Ink:Text;})];
				if (Lesson)
					for(int32 I=0;I<=FOpeningLesson::Last;++I)
						if (Lesson->Matches(I,Input,Target.Get(),Index)) Lesson->FocusKeys.Add(I,RouteButton);
				Line->AddSlot().AutoWidth().Padding(2,0)
					[SNew(SBox).WidthOverride(Lesson?61:55).HeightOverride(Lesson?40:34)[GuideOutline(RouteButton,Highlight)]];
			}
			auto Body=SNew(SVerticalBox);
			Body->AddSlot().AutoHeight()[Line];
			if (Target.IsValid() && Target->IsA<ATSAVConfidenceMonitor>())
			{
				auto Controls=SNew(SHorizontalBox);
				Controls->AddSlot().FillWidth(1).Padding(2,0)[Button(TEXT("Load notes..."),[this,Target]{LoadStill(Target);})];
				Controls->AddSlot().FillWidth(1).Padding(2,0)
					[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Key)
						.ContentPadding(FMargin(10,5)).HAlign(HAlign_Center)
						.ToolTipText(FText::FromString(TEXT("Pin a camera, image or media feed to this screen only.")))
						.OnGetMenuContent_Lambda([this,Target]{return DirectInputs(Target);})
						.ButtonContent()[Label(TEXT("Direct input"),Text,10)]];
				const TWeakObjectPtr<ATSAVConfidenceMonitor> Stage=Cast<ATSAVConfidenceMonitor>(Target.Get());
				Controls->AddSlot().FillWidth(1).Padding(2,0)
					[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle())
						.Method(EPopupMethod::UseCurrentWindow).ButtonColorAndOpacity(Key).ContentPadding(FMargin(6,5)).HAlign(HAlign_Center)
						.ToolTipText(FText::FromString(TEXT("Private timer and prompts for this speaker. Keep Program clean.")))
						.OnGetMenuContent_Lambda([Stage]{return SpeakerTools(Stage);})
						.ButtonContent()[SNew(STextBlock).Font(Font(10,true))
							.Text_Lambda([Stage]{return FText::FromString(Stage.IsValid() && Stage->SpeakerActive()?Stage->SpeakerClock():FString(TEXT("Timer")));})
							.ColorAndOpacity_Lambda([Stage]{return FSlateColor(Stage.IsValid() && Stage->IsOverrun()?Live:Text);})]];
				Body->AddSlot().AutoHeight().Padding(0,4,0,0)[Controls];
			}
			return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Card).Padding(4)[Body];
		}
		void Refresh(bool Force)
		{
			ProgramCount = PreviewCount = AuxCount = DirectCount = 0;
			if (!Router.IsValid())
			{
				CameraKeys->ClearChildren();
				Inputs->ClearChildren();
				Outputs->ClearChildren();
				return;
			}
			TArray<ATSAVMediaSurfaceActor*> Screens;
			uint32 Hash = 0;
			for (const auto& Source : Router->Inputs)
			{
				Hash=HashCombineFast(Hash,HashCombineFast(GetTypeHash(Source.InputId),GetTypeHash(Source.Label.ToString())));
				if(Source.bStillUnavailable)Hash=HashCombineFast(Hash,1u);
			}
			for (TActorIterator<ATSAVMediaSurfaceActor> It(Router->GetWorld()); It; ++It)
			{
				if (!It->FindComponentByClass<UTSAVSceneObjectComponent>()) continue;
				Screens.Add(*It);
				if (It->GetVideoSwitcher()==Router.Get())
				{
					if (It->VideoBusName==Buses[0]) ++PreviewCount;
					if (It->VideoBusName==Buses[1]) ++ProgramCount;
					if (It->VideoBusName==Buses[2] || It->VideoBusName==Buses[3]) ++AuxCount;
					if (ATSAVVideoSwitcher::IsConfidenceBus(It->VideoBusName)) ++DirectCount;
				}
				Hash=HashCombineFast(Hash,HashCombineFast(GetTypeHash(*It),GetTypeHash(NameOf(*It))));
			}
			if (!Force && Hash==ListHash) return;
			ListHash = Hash;
			BuildCameraKeys();
			Inputs->ClearChildren();
			Outputs->ClearChildren();
			if (Lesson) Lesson->FocusKeys.Reset();
			if (!Lesson) Outputs->AddSlot().Padding(0,0,3,6)
				[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
				[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle())
					.Method(EPopupMethod::UseCurrentWindow).ButtonColorAndOpacity(TSAVDialog::Action).ContentPadding(FMargin(10,6))
					.ToolTipText(FText::FromString(TEXT("Preview screen IDs, test patterns and LED processor port maps.")))
					.OnGetMenuContent_Lambda([this]{return TSAVScreens66::Open(Router.Get());})
					.ButtonContent()[Label(TEXT("Test patterns"),Text,10)]]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
				[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle())
					.Method(EPopupMethod::UseCurrentWindow).ButtonColorAndOpacity(Key).ContentPadding(FMargin(10,6))
					.ToolTipText(FText::FromString(TEXT("Preview a loaded still across all configured displays.")))
					.OnGetMenuContent_Lambda([this]{return TSAVProof::Open(Router.Get());})
					.ButtonContent()[Label(TEXT("Content proof"),Text,10)]]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Restore all"),[this]{
					if (Router.IsValid()) TSAVScreens66::Restore(Router->GetWorld());
				},TSAVDialog::Action)]];
			bool bHasPublicInput=false;
			for (const auto& Source : Router->Inputs)
			{
				if (Source.NotesOwnerId.IsValid()) continue;
				if (Lesson && !Lesson->HasInput(Source.InputId)) continue;
				bHasPublicInput=true;
				const FString Title=Source.bStillUnavailable?TEXT("Missing  /  ")+Source.Label.ToString():Source.Label.ToString();
				auto SourceRow=Row(Title,Source.InputId);
				if(!Source.StillPath.IsEmpty())SourceRow->SetToolTipText(FText::FromString(Source.StillPath));
				Inputs->AddSlot().Padding(0,0,3,4)[SourceRow];
			}
			Screens.StableSort([](const ATSAVMediaSurfaceActor& A,const ATSAVMediaSurfaceActor& B){
				return A.IsA<ATSAVConfidenceMonitor>() && !B.IsA<ATSAVConfidenceMonitor>();
			});
			for (auto* Screen : Screens)
				if (!Lesson || Lesson->HasOutput(Screen)) Outputs->AddSlot().Padding(0,0,3,4)[Row(NameOf(Screen),FGuid(),Screen)];
			if (!bHasPublicInput) Inputs->AddSlot()[Label(TEXT("Add a camera or enter a stream below."),Muted,10)];
			if (Screens.IsEmpty()) Outputs->AddSlot()[Label(TEXT("Add an LED wall or projection screen."),Muted,10)];
			MarkTarget();
		}
	};
}

bool UTSAVSwitcherWidget::IsOpeningGuideOpen(UWorld* World)
{
	auto* Guide=TSAVSwitch::GuidedSwitcher.Get();
	return Guide && Guide->GetWorld()==World && Guide->IsInViewport();
}

bool UTSAVSwitcherWidget::StartOpeningGuide(APlayerController* PC,FSimpleDelegate OnComplete,FSimpleDelegate OnBack)
{
	if (!IsValid(PC)) return false;
	auto* World=PC->GetWorld();
	if (!World || IsOpeningGuideOpen(World) || !TSAVOpening66::IsOpening(World)) return false;
	auto* R=FindRouter(World);
	auto Lesson=MakeShared<TSAVSwitch::FOpeningLesson>();
	if (!R || !Lesson->Collect(R)) return false;
	FString Why;
	if (!TSAVOpening66::Recall(World,0,false,Why)) return false;
	auto* Guide=CreateWidget<UTSAVSwitcherWidget>(PC);
	if (!Guide) return false;
	Lesson->Complete=MoveTemp(OnComplete);
	Lesson->Previous=MoveTemp(OnBack);
	Guide->Router=R;
	Guide->OpeningLesson=Lesson;
	TSAVSwitch::GuidedSwitcher=Guide;
	Guide->AddToViewport(240);
	return Guide->IsInViewport();
}

#if !UE_BUILD_SHIPPING
bool UTSAVSwitcherWidget::GuideCheck(int32 Action,FString& Error)
{
	auto* Guide=TSAVSwitch::GuidedSwitcher.Get();
	if (!Guide || !Guide->IsInViewport() || !Guide->OpeningLesson || !Guide->Router.IsValid())
	{
		Error=TEXT("No active opening switcher.");
		return false;
	}
	auto Lesson=Guide->OpeningLesson;
	auto* R=Guide->Router.Get();
	auto Fail=[&](const TCHAR* Problem){
		Error=FString::Printf(TEXT("Video lesson %d. %s %s"),Lesson->Step+1,Problem,*Lesson->Hint);
		return false;
	};
	auto Click=[](const TSharedPtr<SButton>& Button){
		if (!Button) return false;
		// This check can drive more than one instruction within a frame.
		Button->UpdateAllAttributes();
		if (!Button->IsEnabled()) return false;
		Button->SimulateClick();
		return true;
	};
	auto DoStep=[&]{
		const int32 Old=Lesson->Step;
		if (!Click(Lesson->Target()) || !Lesson->Accepted || !Lesson->Linked(R)) return false;
		if (!Click(Lesson->NextKey.Pin())) return false;
		return Old==TSAVSwitch::FOpeningLesson::Last ? !Guide->IsInViewport() : Lesson->Step==Old+1;
	};
	switch (Action)
	{
	case 0:
		if (auto Advance=Lesson->NextKey.Pin()) Advance->UpdateAllAttributes();
		if (Lesson->Step!=0 || Lesson->FocusKeys.Num()!=7 || !Lesson->CutKey.IsValid() ||
			!Lesson->NextKey.IsValid() || Lesson->NextKey.Pin()->IsEnabled()) return Fail(TEXT("Missing guided keys."));
		return true;
	case 1:
		if (Lesson->Step!=0 || !Click(Lesson->SkipKey.Pin()) || Lesson->Step!=1 ||
			!Click(Lesson->BackKey.Pin()) || Lesson->Step!=0) return Fail(TEXT("Skip or Back failed."));
		for(int32 I=0;I<6;++I) if (!DoStep()) return Fail(TEXT("Route or store failed."));
		if (Lesson->Step!=6 || R->GetBusInputId(TEXT("Preview"))!=Lesson->Shots[1] ||
			R->GetBusInputId(TEXT("Program"))!=Lesson->Shots[0]) return Fail(TEXT("Wide shot not cued."));
		return true;
	case 2:
		if (Lesson->Step!=6 || !DoStep() || R->GetBusInputId(TEXT("Program"))!=Lesson->Shots[1])
			return Fail(TEXT("Wide take failed."));
		if (!DoStep() || !DoStep()) return Fail(TEXT("Lectern take failed."));
		return true;
	default: return Fail(TEXT("Unknown check."));
	}
}
#endif

TSharedRef<SWidget> UTSAVSwitcherWidget::RebuildWidget()
{
	return SNew(TSAVSwitch::SPanel).Owner(this);
}

void FTSAVCameraSelection::Select(FGuid Id)
{
	if (auto LiveDesk=Desk.Pin()) LiveDesk->SelectInput(Id);
	else Input=Id;
}

TSharedRef<SWidget> UTSAVCameraControlWidget::RebuildWidget()
{
	using namespace TSAVSwitch;
	if (!Router.IsValid() || !Selection) return SNullWidget::NullWidget;
	const TWeakObjectPtr<UTSAVCameraControlWidget> Weak=this;
	auto Open=[Weak](ETSAVMenuAction Page){
		if (Weak.IsValid() && Weak->Main.IsValid()) Weak->Main->OpenVideoPanel(Weak->Router.Get(),Page);
	};
	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(14)
		[SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight()
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("Camera control"),Text,17)]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(14,0)[Label(NameOf(Router.Get()),Muted,11)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[Button(TEXT("Multiview"),[Open]{Open(ETSAVMenuAction::Multiview);},Aux)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[Button(TEXT("Video switcher"),[Open]{Open(ETSAVMenuAction::SelectSwitcher);})]
				+SHorizontalBox::Slot().AutoWidth()
					[Button(TEXT("Close"),[Weak]{if (Weak.IsValid()) Weak->RemoveFromParent();})]]
			+SVerticalBox::Slot().FillHeight(1)[SNew(SCameraDesk).Owner(this)]];
}

void UTSAVMultiviewWidget::ReleaseFeeds()
{
	if (auto Grid=View.Pin())
	{
		if (Selection && Selection->Multiview.Pin()==Grid) Selection->Multiview.Reset();
		Grid->ReleaseFeeds();
	}
	View.Reset();
}

void UTSAVMultiviewWidget::NativeDestruct()
{
	ReleaseFeeds();
	Super::NativeDestruct();
}

TSharedRef<SWidget> UTSAVMultiviewWidget::RebuildWidget()
{
	using namespace TSAVSwitch;
	if (!Router.IsValid() || !Selection) return SNullWidget::NullWidget;
	const auto Choice=Selection;
	const auto Device=Router;
	const auto Select=[Choice,Device](FGuid Id)
	{
		if (Device.IsValid() && Device->Inputs.ContainsByPredicate([Id](const auto& Source){
			return Source.InputId==Id && Source.Kind==ETSAVVideoInputKind::CameraFeed && IsValid(Source.ProviderActor.Get());
		})) Choice->Select(Id);
	};
	if (!Choice->Input.IsValid()) Select(Router->GetBusInputId(TEXT("Preview")));
	const auto Recording=[Choice]{const auto Desk=Choice->Desk.Pin();return Desk && Desk->IsTaking();};
	auto Grid=SNew(STSAVMultiview).Router(Router.Get()).Owner(GetOwningPlayer())
		.Controlling_Lambda([Choice]{const auto Desk=Choice->Desk.Pin();return Desk && Desk->IsControlling();})
		.Recording_Lambda(Recording)
		.Secondary_Lambda([Choice]{const auto Desk=Choice->Desk.Pin();return Desk?Desk->StationBInput():FGuid();})
		.Selected_Lambda([Choice]{return Choice->Input;}).OnSelect(Select);
	View=Grid;
	Choice->Multiview=Grid;
#if !UE_BUILD_SHIPPING
	if (FApp::IsUnattended() && !Choice->Desk.IsValid())
	{
		const auto Preview=Router->GetBusInputId(TEXT("Preview"));
		const auto Program=Router->GetBusInputId(TEXT("Program"));
		const auto Initial=Choice->Input;
		// Exercise both tools together without opening a second window.
		auto* TestDesk=CreateWidget<UTSAVCameraControlWidget>(GetOwningPlayer());
		TestDesk->Router=Router;
		TestDesk->Selection=Choice;
		const auto DeskWidget=TestDesk->TakeWidget();
		check(DeskWidget->GetVisibility().IsVisible());
		const auto Desk=Choice->Desk.Pin();
		check(Desk);
		for (const auto& Source:Router->Inputs)
		{
			if (Source.Kind!=ETSAVVideoInputKind::CameraFeed || Source.InputId==Initial) continue;
			Select(Source.InputId);
			check(Desk->SelectedInput()==Source.InputId && Choice->Input==Source.InputId);
			check(Preview==Router->GetBusInputId(TEXT("Preview")) && Program==Router->GetBusInputId(TEXT("Program")));
			Select(Initial);
			UE_LOG(LogTemp,Display,TEXT("TSAV_MULTIVIEW_SELECTION_PASS camera=1 buses=1"));
			// Only the grid is attached to a window. Test input after its first layout.
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Desk,DeskWidget](float){
				check(DeskWidget->GetVisibility().IsVisible());
				Desk->VerifyMultiviewControl();
				return false;
			}));
			break;
		}
	}
#endif
	const TWeakObjectPtr<UTSAVMultiviewWidget> Weak=this;
	const auto ActionButton=[](const TCHAR* Caption,TFunction<void()> Run)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
			.ButtonColorAndOpacity(TSAVDialog::Surface).ContentPadding(FMargin(14,8))
			.OnClicked_Lambda([Run]{Run();return FReply::Handled();})[Label(Caption,Text,11)];
	};
	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Ink).Padding(14)
		[SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("Multiview"),Text,17)]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(14,0)
					[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(Muted).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.Text_Lambda([Choice,Device]{
							const auto Desk=Choice->Desk.Pin();
							return Desk && Desk->IsControlling()?Desk->SensitivityLabel():FText::FromString(NameOf(Device.Get()));
						})]
				+SHorizontalBox::Slot().AutoWidth()
					[SNew(SBox).Padding(FMargin(0,0,8,0)).Visibility_Lambda([Recording]{
						return Recording()?EVisibility::Visible:EVisibility::Collapsed;
					})[ActionButton(TEXT("Keep move"),[Choice]{
						if (auto Desk=Choice->Desk.Pin()) Desk->KeepMove();
					})]]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[ActionButton(TEXT("Camera control"),[Weak]{
						if (Weak.IsValid() && Weak->Main.IsValid()) Weak->Main->OpenVideoPanel(Weak->Router.Get(),ETSAVMenuAction::CameraControl);
					})]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
					[ActionButton(TEXT("Video switcher"),[Weak]{
						if (Weak.IsValid() && Weak->Main.IsValid()) Weak->Main->OpenVideoPanel(Weak->Router.Get(),ETSAVMenuAction::SelectSwitcher);
					})]
				+SHorizontalBox::Slot().AutoWidth()
					[ActionButton(TEXT("Close"),[Weak]{
						if (Weak.IsValid()) {Weak->ReleaseFeeds();Weak->RemoveFromParent();}
					})]]
			+SVerticalBox::Slot().FillHeight(1)[Grid]];
}

bool UTSAVSwitcherWidget::RouteConfidenceInput(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor, FGuid InputId)
{
	const auto MonitorId=TSAVSwitch::ConfidenceId(Switcher,Monitor);
	if (!MonitorId.IsValid()) return false;
	const auto Bus=Switcher->SetConfidenceInput(MonitorId,InputId);
	if (Bus.IsNone()) return false;
	Monitor->SetVideoRoute(Switcher,Bus);
	return true;
}

bool UTSAVSwitcherWidget::LoadConfidenceNotes(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor,
	const FString& ImagePath, FString& Error)
{
	const auto MonitorId=TSAVSwitch::ConfidenceId(Switcher,Monitor);
	if (!MonitorId.IsValid()) { Error=TEXT("Choose an unlocked confidence monitor and switcher."); return false; }
	const auto Notes=Switcher->AddStillInput(ImagePath,Error,MonitorId);
	if (!Notes.IsValid()) return false;
	if (RouteConfidenceInput(Switcher,Monitor,Notes)) return true;
	Error=TEXT("Unable to route the image to this monitor.");
	return false;
}

#if !UE_BUILD_SHIPPING
bool UTSAVSwitcherWidget::ValidateConfidenceNotes(ATSAVVideoSwitcher* Switcher, ATSAVMediaSurfaceActor* Monitor)
{
	if (!TSAVSwitch::ConfidenceId(Switcher,Monitor).IsValid()) return false;
	if (!Switcher->ValidateNDIProgramOffline() || !TSAVProof::Verify()) return false;
	UE_LOG(LogTemp,Display,TEXT("TSAV_CONTENT_PROOF_PASS full=1 clipped=1 remap=1 diagonal=1"));
	if (!TSAVScreens66::Verify(Switcher,Monitor)) return false;
	const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/
		(TEXT("Notes-")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".png")));
	TArray<FColor> Pixels;
	Pixels.Init(FColor(235,240,245,255),64*36);
	if (!FImageUtils::SaveImageByExtension(*File,FImageView(Pixels.GetData(),64,36))) return false;
	const auto OriginalSwitcher=Switcher->CaptureTSAVState();
	const auto OriginalMonitor=Monitor->CaptureTSAVState();
	const auto Shared=Switcher->Buses;
	const FName OriginalBus=Monitor->VideoBusName;
	auto Test=[&]{
		FString Error;
		if (!LoadConfidenceNotes(Switcher,Monitor,File,Error)) return false;
		const FName Bus=Monitor->VideoBusName;
		const auto Notes=Switcher->GetBusInputId(Bus);
		auto Check=[&]{
			auto* Image=Switcher->GetOutputTexture(Bus);
			if (!Image || !Notes.IsValid() || !ATSAVVideoSwitcher::IsConfidenceBus(Bus) ||
				Monitor->GetVideoSwitcher()!=Switcher || Monitor->VideoBusName!=Bus ||
				Switcher->GetBusInputId(Bus)!=Notes || Monitor->GetDisplayedVideoTexture()!=Image) return false;
			for (const auto& Other:Shared)
				if (Other.Name!=Bus && Switcher->GetBusInputId(Other.Name)!=Other.SelectedInputId) return false;
			return true;
		};
		if (!Check() || Switcher->SetBusInput(TEXT("Program"),Notes) ||
			LoadConfidenceNotes(Switcher,Monitor,File+TEXT(".missing"),Error) || !Check()) return false;
		if (!CastChecked<ATSAVConfidenceMonitor>(Monitor)->VerifySpeaker() || !Check()) return false;
		UE_LOG(LogTemp,Display,TEXT("TSAV_PRIVATE_PROMPT_PASS independent=1 hiddenCapture=1 extended=1 overrun=1"));
		const auto SavedSwitcher=Switcher->CaptureTSAVState();
		const auto SavedMonitor=Monitor->CaptureTSAVState();
		Monitor->SetVideoRoute(Switcher,TEXT("Preview"));
		return Switcher->RestoreTSAVState(SavedSwitcher) && Monitor->RestoreTSAVState(SavedMonitor) && Check();
	};
	const bool bPassed=Test();
	const bool bSwitcherRestored=Switcher->RestoreTSAVState(OriginalSwitcher);
	const bool bMonitorRestored=Monitor->RestoreTSAVState(OriginalMonitor);
	IFileManager::Get().Delete(*File);
	return bPassed && bSwitcherRestored && bMonitorRestored && Monitor->VideoBusName==OriginalBus;
}
#endif

ATSAVVideoSwitcher* UTSAVSwitcherWidget::FindRouter(UWorld* World,AActor* Selected)
{
	if (!World) return nullptr;
	if (auto* SelectedDevice = Cast<ATSAVVideoSwitcher>(Selected)) return SelectedDevice;
	if (auto* Surface = Cast<ATSAVMediaSurfaceActor>(Selected); Surface && IsValid(Surface->GetVideoSwitcher()))
		return Surface->GetVideoSwitcher();

	// Projects may already contain stray copies from the previous Quick Tools
	// action. Count independent screen routes too, including a single Aux backdrop.
	TMap<ATSAVVideoSwitcher*,int32> Routes;
	for (TActorIterator<ATSAVMediaSurfaceActor> It(World); It; ++It)
		if (IsValid(It->GetVideoSwitcher())) ++Routes.FindOrAdd(It->GetVideoSwitcher());
	ATSAVVideoSwitcher* Best = nullptr;
	int32 BestScore = -1;
	for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It)
	{
		int32 Score = Routes.FindRef(*It)*2;
		for (TActorIterator<ATSAVEventScenery> Desk(World); Desk; ++Desk)
		{
			if (Desk->GetSettings().Kind != ETSAVEventPiece::ControlDesk ||
				!TSAVSwitch::Socket(*Desk).GetLocation().Equals(It->GetActorLocation(),10.)) continue;
			if (*Desk == Selected) return *It;
			++Score;
			break;
		}
		if (Score>BestScore) { Best=*It; BestScore=Score; }
	}
	return Best;
}

FTransform UTSAVSwitcherWidget::DeskPlacement(UWorld* World,FTransform Fallback)
{
	if (World) for (TActorIterator<ATSAVEventScenery> Desk(World); Desk; ++Desk)
	{
		if (Desk->GetSettings().Kind != ETSAVEventPiece::ControlDesk) continue;
		const auto Pose = TSAVSwitch::Socket(*Desk);
		bool Occupied = false;
		for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It)
			if (Pose.GetLocation().Equals(It->GetActorLocation(),55.)) { Occupied=true; break; }
		if (!Occupied) return Pose;
	}
	// Standalone switcher without a free desk. Rest its bottom on the floor.
	FVector Point=Fallback.GetLocation();
	Point.Z=6.;
	Fallback.SetLocation(Point);
	return Fallback;
}
