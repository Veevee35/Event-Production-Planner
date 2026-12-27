// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVArtNetPanel.h"
#include "UI/TSAVCalculation.h"
#include "UI/TSAVMainWidget.h"
#include "Workbench/TSAVWorkbench.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Lighting/TSAVLightingShow.h"
#include "UI/TSAVDialogStyle.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVArtNet
{
	static const FLinearColor Ink(.011f,.021f,.039f),Card(.025f,.045f,.073f),Edge(.062f,.105f,.158f),
		Bright(.92f,.96f,1.f),Muted(.57f,.72f,.83f),Mint(.15f,.84f,.69f),Amber(1.f,.64f,.29f),Red(.66f,.057f,.073f);
	static const FSlateBrush* Fill(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
	static FSlateFontInfo Font(int32 Size,bool Bold=false){return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);}
	static TSharedRef<STextBlock> Label(const FString& Text,int32 Size=11,FLinearColor Tint=Bright,bool Bold=false)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size,Bold)).ColorAndOpacity(Tint).AutoWrapText(true);
	}
	static TSharedRef<SButton> Btn(const FString& Text,TFunction<void()> Click,FLinearColor Color=Edge,FLinearColor TextColor=Bright)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Color)
			.ContentPadding(FMargin(11,8)).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.OnClicked_Lambda([Click=MoveTemp(Click)]{Click();return FReply::Handled();})
			[SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(11,true)).ColorAndOpacity(TextColor)];
	}
	class SOutput final:public SCompoundWidget
	{
		TWeakObjectPtr<UTSAVArtNetOutput> Service;
		FTSAVArtRoute Route;
		FTSAVArtReview Checked;
		bool bChecked=false,bConfirmed=false,bWasSending=false;
		FString Info;
		TSharedPtr<SVerticalBox> Patch;
		TSharedPtr<SComboButton> AdapterButton;
		bool Running() const{return Service.IsValid()&&Service->Sending();}
		bool Blind() const
		{
			const auto* Show=Service.IsValid()?ATSAVLightingShow::Find(Service->GetWorld()):nullptr;
			return Show&&Show->IsBlind();
		}
		void Change()
		{
			if(Running())return;
			bConfirmed=bChecked=false;
			if(Patch)Patch->ClearChildren();
			Info=TEXT("Check your patch before starting.");
		}
		TSharedRef<SWidget> Number(const TCHAR* Title,int32* Value,int32 Min,int32 Max)
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,5)[Label(Title,10,Muted,true)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(Min).MaxValue(Max).Font(Font(12))
					.Value_Lambda([Value]{return *Value;})
					.OnValueCommitted_Lambda([this,Value,Min,Max](int32 New, ETextCommit::Type){New=FMath::Clamp(New,Min,Max);if(*Value!=New){*Value=New;Change();}})];
		}
		static FString PC(const FString& IP)
		{
			return IP==TEXT("0.0.0.0")?TEXT("Automatic route"):IP==TEXT("127.0.0.1")?TEXT("127.0.0.1   /   This computer"):IP;
		}
		TSharedRef<SWidget> ShowAdapters()
		{
			auto Adapters=SNew(SVerticalBox);
			auto Choices=UTSAVArtNetOutput::Adapters();
			Choices.Insert(TEXT("0.0.0.0"),0);
			for(const auto& IP:Choices)
			{
				const FString Title=PC(IP);
				Adapters->AddSlot().AutoHeight().Padding(0,1)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(8,4))
					.ButtonColorAndOpacity_Lambda([this,IP]{return FSlateColor(Route.Adapter==IP?FLinearColor(.02f,.20f,.21f):Edge);})
					.OnClicked_Lambda([this,IP]{Route.Adapter=IP;Change();AdapterButton->SetIsOpen(false);return FReply::Handled();})
					[Label(Title,11,Bright,true)]];
			}
			return SNew(SBox).MaxDesiredHeight(225)[SNew(SScrollBox)+SScrollBox::Slot()[Adapters]];
		}
		void Review()
		{
			if(!Service.IsValid())return;
			if(!Running())Service->Stop();
			bConfirmed=false;Patch->ClearChildren();
			bChecked=Service->Review(Route,Checked);
			Info=bChecked?FString::Printf(TEXT("%d patched lights   /   %d active universes   /   %d outside this range or unpatched"),Checked.Lights.Num(),Checked.Frames.Num(),Checked.Outside):Checked.Error;
			if(!bChecked)return;
			for(const FString& Line:Checked.Summary)
				Patch->AddSlot().AutoHeight().Padding(0,2)[Label(Line,10)];
		}
		void Begin()
		{
			if(!bChecked||!bConfirmed||!Service.IsValid()||Running())return;
			bWasSending=Service->Start(Route,Checked);
			if(!bWasSending){Info=Service->Message();bChecked=false;}
			bConfirmed=false;
		}
	public:
		SLATE_BEGIN_ARGS(SOutput){} SLATE_ARGUMENT(UWorld*,World) SLATE_END_ARGS()
		virtual void Tick(const FGeometry& Geometry,const double Time,const float Delta) override
		{
			SCompoundWidget::Tick(Geometry,Time,Delta);
			if(bWasSending&&!Running())
			{
				bWasSending=false;Change();
				if(Service.IsValid()&&!Service->Message().IsEmpty())Info=Service->Message();
			}
		}
		void Construct(const FArguments& Args)
		{
			Service=Args._World->GetSubsystem<UTSAVArtNetOutput>();
			if(!Service.IsValid())return;
			Route=Service->Settings();bWasSending=Running();
			if(Route.Nodes.IsEmpty())Service->FitPatch(Route);
#if !UE_BUILD_SHIPPING
			if(FApp::IsUnattended()&&FParse::Param(FCommandLine::Get(),TEXT("TSAVArtPanelQA")))Route.Nodes=TEXT("10.0.0.20");
#endif
			Info=Service->Message();
			if(Info.IsEmpty())Info=TEXT("Review the patch. No data leaves this computer until you start output.");
			TSharedPtr<SVerticalBox> Left,Right;
			ChildSlot[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(18)[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Art-Net output"),21,Bright,true)]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(13,true))
						.ColorAndOpacity_Lambda([this]{return FSlateColor(Running()?Amber:Muted);})
						.ToolTipText(FText::FromString(TEXT("Blind holds the output look. Go live releases Art-Net blackout without leaving Blind.")))
						.Text_Lambda([this]{
							if(!Running())return FText::FromString(Blind()?TEXT("OFFLINE   /   Exit Blind to start"):TEXT("OFFLINE"));
							if(Service->IsDark())return FText::FromString(Blind()?TEXT("SENDING   /   BLACKOUT   /   BLIND"):TEXT("SENDING   /   BLACKOUT"));
							return FText::FromString(Blind()?TEXT("SENDING   /   BLIND"):TEXT("SENDING   /   LIVE"));
						})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,4,0,14)[Label(TEXT("Direct unicast    /    UDP 6454    /    Settings stay on this PC. Reconnect after opening a show."),10,Muted)]
				+SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(.92f).Padding(0,0,6,0)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(14)
						[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(Left,SVerticalBox).IsEnabled_Lambda([this]{return !Running();})]]]
					+SHorizontalBox::Slot().FillWidth(1.12f).Padding(6,0,0,0)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(14)
						[SAssignNew(Right,SVerticalBox)]]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,4)[Label(TEXT("Blackout still sends movement. Stopping packets can leave a node holding its last look. Closing this window keeps output running."),10,Amber)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,8,0)
						[SNew(SCheckBox).Visibility_Lambda([this]{return Running()?EVisibility::Collapsed:EVisibility::Visible;})
						.IsEnabled_Lambda([this]{return bChecked;})
						.IsChecked_Lambda([this]{return bConfirmed?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
						.OnCheckStateChanged_Lambda([this](ECheckBoxState Check){bConfirmed=Check==ECheckBoxState::Checked;})
						[Label(TEXT("I verified the rig, fixture modes and addresses. It is clear to move."),11,Bright,true)]]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).Visibility_Lambda([this]{return !Running()?EVisibility::Visible:EVisibility::Collapsed;})
						.IsEnabled_Lambda([this]{return bChecked&&bConfirmed&&!Blind();})[Btn(TEXT("Start in blackout"),[this]{Begin();},Mint,Ink)]]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SHorizontalBox).Visibility_Lambda([this]{return Running()?EVisibility::Visible:EVisibility::Collapsed;})
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted)
							.Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("%llu packets sent   /   No receipt confirmation"),Service.IsValid()?Service->Sent():0));})]
						+SHorizontalBox::Slot().AutoWidth()[Btn(TEXT("Go live"),[this]{if(!Running())return;
							if(auto* Show=ATSAVLightingShow::Find(Service->GetWorld());Show&&Show->IsBlackout())
							{Info=TEXT("Release Blackout in the lighting console, then choose Go live.");return;}
							Service->SetDark(false);Review();},Mint,Ink)]
						+SHorizontalBox::Slot().AutoWidth().Padding(8,0)[Btn(TEXT("Blackout"),[this]{if(Running())Service->SetDark(true);},Red)]
						+SHorizontalBox::Slot().AutoWidth()[Btn(TEXT("Stop sending"),[this]{if(Running())Service->Stop();Change();})]]
				]
			]];

			Left->AddSlot().AutoHeight()[Label(TEXT("1    Connect a lighting node"),14,Bright,true)];
			Left->AddSlot().AutoHeight().Padding(0,13,0,5)[Label(TEXT("Node IPv4 address"),10,Muted,true)];
			Left->AddSlot().AutoHeight()[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Font(Font(12)).Padding(FMargin(8,6))
				.HintText(FText::FromString(TEXT("e.g.  10.0.0.20"))).Text(FText::FromString(Route.Nodes))
				.OnTextChanged_Lambda([this](const FText& Text){Route.Nodes=Text.ToString();Change();})];
			Left->AddSlot().AutoHeight().Padding(0,5,0,10)[Label(TEXT("Use a comma between nodes. Each receives the same universes."),10,Muted)];
			Left->AddSlot().AutoHeight().Padding(0,0,0,4)[Label(TEXT("Computer network adapter"),10,Muted,true)];
			Left->AddSlot().AutoHeight()[SAssignNew(AdapterButton,SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ContentPadding(FMargin(8,6))
				.OnGetMenuContent(this,&SOutput::ShowAdapters).ButtonContent()
				[SNew(STextBlock).Font(Font(11,true)).Text_Lambda([this]{return FText::FromString(PC(Route.Adapter));})]];
			Left->AddSlot().AutoHeight().Padding(0,5,0,0)[Label(TEXT("On a PC with multiple adapters, select the address connected to the lighting network."),10,Muted)];
			Left->AddSlot().AutoHeight().Padding(0,16,0,10)[Label(TEXT("2    Map universes"),14,Bright,true)];
			Left->AddSlot().AutoHeight()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[Number(TEXT("First local"),&Route.First,1,63999)]
				+SHorizontalBox::Slot().FillWidth(1).Padding(8,0)[Number(TEXT("First Art-Net"),&Route.Port,0,32767)]
				+SHorizontalBox::Slot().FillWidth(.8f)[Number(TEXT("Count"),&Route.Count,1,32768)]];
			Left->AddSlot().AutoHeight().Padding(0,9,0,10)[SNew(STextBlock).AutoWrapText(true).Font(Font(11,true)).ColorAndOpacity(Mint)
				.Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("Local %d-%d    >    Art-Net %d-%d"),Route.First,Route.First+Route.Count-1,Route.Port,Route.Port+Route.Count-1));})];
			Left->AddSlot().AutoHeight()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[Btn(TEXT("Fit to patch"),[this]{if(Service.IsValid())Service->FitPatch(Route);Change();})]
				+SHorizontalBox::Slot().FillWidth(1).Padding(8,0,0,0)[Btn(TEXT("Check patch"),[this]{Review();},Mint,Ink)]];
			Right->AddSlot().AutoHeight()[Label(TEXT("3    Check the rig"),14,Bright,true)];
			Right->AddSlot().AutoHeight().Padding(0,9,0,8)[Label(TEXT("Use dedicated lighting universes. Each active universe sends 512 channels with unused slots at zero. Check shutter and intensity against the fixture chart."),10,Muted)];
			Right->AddSlot().AutoHeight().Padding(0,2,0,9)[SNew(STextBlock).Font(Font(11,true)).AutoWrapText(true)
				.ColorAndOpacity_Lambda([this]{return FSlateColor(bChecked?Mint:Amber);})
				.Text_Lambda([this]{return FText::FromString(Info);})];
			Right->AddSlot().FillHeight(1)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(10)
				[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(Patch,SVerticalBox)]]];
			if(Running())Review();
#if !UE_BUILD_SHIPPING
			if(FApp::IsUnattended()&&FParse::Param(FCommandLine::Get(),TEXT("TSAVArtPanelQA"))) Review();
#endif
		}
	};
	TSharedRef<SWidget> PanelContent(UWorld* World){return SNew(SOutput).World(World);}
	void OpenPanel(UWorld* World)
	{
		if(!World||!FSlateApplication::IsInitialized())return;
		TArray<UUserWidget*> Screens;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Screens,UTSAVMainWidget::StaticClass(),true);
		for(auto* Screen:Screens)
		{
			auto* Desk=CastChecked<UTSAVMainWidget>(Screen)->GetWorkbench();
			if(!Desk)continue;
			const FName Key=TEXT("ArtNetOutput");
			if(Desk->FocusPage(Key) || Desk->OpenPage(Key,TEXT("Art-Net output"),PanelContent(World),{}))return;
		}
		static TWeakPtr<SWindow> Panel;
		if(auto Existing=Panel.Pin())
		{
			if(Existing->IsWindowMinimized())Existing->Restore();
			Existing->BringToFront(true);return;
		}
		auto Window=SNew(SWindow).Title(FText::FromString(TEXT("Art-Net output    |    Event Production Planner")))
			.SizingRule(ESizingRule::UserSized).SupportsMaximize(true).SupportsMinimize(true).UseOSWindowBorder(true)
			.MinWidth(800).MinHeight(540).ClientSize(FVector2D(965,695)).AutoCenter(EAutoCenter::PreferredWorkArea)
			[PanelContent(World)];
		Panel=Window;
		FSlateApplication::Get().AddWindow(Window,true);
	}
}
