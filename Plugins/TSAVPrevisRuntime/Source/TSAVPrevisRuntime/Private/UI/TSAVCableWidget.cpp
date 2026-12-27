// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVCableWidget.h"
#include "UI/TSAVCalculation.h"
#include "Core/TSAVUnits.h"
#include "UI/TSAVDialogStyle.h"
#include "Cable/TSAVCableSubsystem.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Engine/GameInstance.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> UTSAVCableWidget::RebuildWidget()
{
    auto* GI=GetGameInstance();
    if(!GI)return SNullWidget::NullWidget;
    auto* Sys=GI->GetSubsystem<UTSAVCableSubsystem>();System=Sys;
    const FLinearColor Aqua(.12f,.83f,.72f),Muted(.57f,.69f,.8f);
    auto Label=[](FString Str,int Size=11,FLinearColor C=FLinearColor::White)
    {
        return SNew(STextBlock).Text(FText::FromString(Str)).AutoWrapText(true).ColorAndOpacity(C)
            .Font(FCoreStyle::GetDefaultFontStyle(Size>11?"Bold":"Regular",Size));
    };
    auto Action=[](FString Name,TFunction<void()> Callback,bool Primary=false)
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Primary?FLinearColor(.025f,.47f,.44f):FLinearColor(.09f,.16f,.23f))
            .ContentPadding(FMargin(12,8)).HAlign(HAlign_Center)
            .OnClicked_Lambda([Callback=MoveTemp(Callback)](){Callback();return FReply::Handled();})
            [SNew(STextBlock).Text(FText::FromString(Name)).ColorAndOpacity(FLinearColor::White).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))];
    };
    auto Field=[&](FString Name,FString* Value,FString Placeholder=FString())
    {
        return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Label(Name,10,Muted)]
        +SVerticalBox::Slot().AutoHeight()[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(7,6)).HintText(FText::FromString(Placeholder))
            .Text_Lambda([Value](){return FText::FromString(*Value);})
            .OnTextChanged_Lambda([Value](const FText& V){*Value=V.ToString().Left(80);})];
    };
    auto Numeric=[&](FString Name,float* Value,float Max,int Kind=0)
    {
        auto Multiplier=[Kind]()->double{
            if(Kind==1)return TSAVUnits::ToDisplay(100.);
            if(Kind==2)return TSAVUnits::ToWeight(1.)/TSAVUnits::ToDisplay(100.);
            return 1.;
        };
        return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)
        [SNew(STextBlock).ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular",10)).Text_Lambda([Name,Kind](){
            if(Kind==1)return FText::FromString(FString::Printf(TEXT("%s (%s)"),*Name,TSAVUnits::DistanceUnit()));
            if(Kind==2)return FText::FromString(TSAVUnits::Feet()?TEXT("lb / ft"):TEXT("kg / m"));
            return FText::FromString(Name);
        })]
        +SVerticalBox::Slot().AutoHeight()[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(7,6))
            .ToolTipText(TSAVCalc::Hint()).Text_Lambda([Value,Multiplier](){return FText::FromString(TSAVUnits::Number(*Value*Multiplier()));})
            .OnTextCommitted_Lambda([Value,Max,Multiplier](const FText& V,ETextCommit::Type)
            {
                if(V.ToString()==TSAVUnits::Number(*Value*Multiplier()))return;
                double N;if(TSAVCalc::Evaluate(V.ToString(),*Value*Multiplier(),N))*Value=float(FMath::Clamp(N/Multiplier(),0.,double(Max)));
            })];
    };
    auto Toggle=[&](FString Name,bool* V)
    {
        return SNew(SCheckBox).IsChecked_Lambda([V](){return *V?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
            .OnCheckStateChanged_Lambda([V](ECheckBoxState S){*V=S==ECheckBoxState::Checked;})[Label(Name)];
    };
    auto Row=[](std::initializer_list<TSharedRef<SWidget>> Children)
    {
        auto Box=SNew(SHorizontalBox);
        for(const auto& Item:Children)Box->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,9,0)[Item];
        return Box;
    };
    Options.Reset();
    TSharedPtr<FString> Current;
    for(const auto& P:Sys->Presets())
    {
        const auto Item=MakeShared<FString>(P.Label);
        Options.Add(Item);if(&P==&Sys->Profile())Current=Item;
    }
    auto Preset=SNew(SComboBox<TSharedPtr<FString>>).ComboBoxStyle(TSAVDialog::ComboBoxStyle()).ItemStyle(TSAVDialog::ItemStyle()).ContentPadding(FMargin(8,6)).OptionsSource(&Options).InitiallySelectedItem(Current)
        .OnGenerateWidget_Lambda([Label](TSharedPtr<FString> V)->TSharedRef<SWidget>{return SNew(SBox).Padding(5)[Label(*V)];})
        .OnSelectionChanged_Lambda([this,Sys](TSharedPtr<FString> V,ESelectInfo::Type){Sys->Choose(Options.IndexOfByKey(V));})
        [SNew(STextBlock).Text_Lambda([Sys](){return FText::FromString(Sys->Profile().Label);})];
    auto Content=SNew(SVerticalBox);
    auto Add=[&](TSharedRef<SWidget> Child,float Gap=10){Content->AddSlot().AutoHeight().Padding(0,0,0,Gap)[Child];};
    Add(Label(TEXT("Cable routing"),20));
    Add(Label(TEXT("Leave this window open and click devices in the 3D room. Each click adds one link. Shift-click adds a bend. Backspace steps back. Enter finishes. Esc stops without removing placed links."),11,Muted),14);
    Add(Preset);
    Add(SNew(SBox).Visibility_Lambda([Sys](){return FString(Sys->Profile().Id)==TEXT("custom")?EVisibility::Visible:EVisibility::Collapsed;})
        [Row({Field(TEXT("Cable / connector type"),&Sys->WireName),Field(TEXT("Signal"),&Sys->Signal)})],3);
    Add(Row({Toggle(TEXT("Daisy chain"),&Sys->bDaisy),Toggle(TEXT("Drop to floor"),&Sys->bFloor)}));
    auto SendMenu=SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle())
        .ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(FLinearColor(.09f,.16f,.23f))
        .ContentPadding(FMargin(8,6))
        .OnGetMenuContent_Lambda([this,Sys,Action]()->TSharedRef<SWidget>{
            auto Choices=SNew(SScrollBox);
            auto AddChoice=[&](const FString& Name,const FString& Title){
                Choices->AddSlot().Padding(1)[Action(Title,[Sys,Name](){
                    Sys->FromPort=Name;
                    FSlateApplication::Get().DismissAllMenus();
                })];
            };
            AddChoice(TEXT(""),TEXT("Automatic output"));
            auto* Device=Sys->Head.IsValid()?Sys->Head.Get():Editing.Get();
            for(const auto& Port:Sys->Outputs(Device))AddChoice(Port.Key,Port.Key+TEXT("  /  ")+Port.Value);
            return SNew(SBox).MaxDesiredHeight(260)[Choices];
        })
        .ButtonContent()[Label(TEXT("Existing outputs"),10)];
    Add(Row({Field(TEXT("Send port"),&Sys->FromPort,TEXT("Auto / profile Out")),SendMenu,Field(TEXT("Receive port"),&Sys->ToPort,TEXT("Auto / profile In"))}));
    Add(Label(TEXT("Choose an output or enter port names for the next link. Blank fields use matching ports or add them. Assign breakers separately in Power."),10,Muted));
    Add(Row({Numeric(TEXT("Slack %"),&Sys->Slack,500),Numeric(TEXT("Loop / end"),&Sys->Loop,500,1),Numeric(TEXT("Limit"),&Sys->Limit,100000,1),Numeric(TEXT("Weight"),&Sys->Weight,100,2),Numeric(TEXT("Max amps"),&Sys->Amps,10000)}));
    Add(Label(TEXT("Zero uses the planner reference where available. Verify equipment and cable ratings in Show planner."),10,Muted));
    auto Start=SNew(SHorizontalBox);
    Start->AddSlot().FillWidth(1).Padding(0,0,8,0)[Action(TEXT("Start in 3D"),[Sys](){Sys->Start();},true)];
    if(Editing.IsValid())Start->AddSlot().FillWidth(1).Padding(0,0,8,0)[Action(TEXT("From selection"),[this,Sys](){Sys->Start(Editing.Get());},true)];
    Start->AddSlot().FillWidth(.8f).Padding(0,0,8,0)[Action(TEXT("Step back"),[Sys](){Sys->Back();})];
    Start->AddSlot().FillWidth(.7f)[Action(TEXT("Finish"),[Sys](){Sys->Finish();})];Add(Start);
    Add(SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.018f,.065f,.085f)).Padding(12)
        [SNew(STextBlock).ColorAndOpacity(Aqua).AutoWrapText(true).Text_Lambda([Sys](){return FText::FromString(Sys->Describe());})]);
    Add(SNew(STextBlock).ColorAndOpacity(Muted).Text_Lambda([Sys](){return FText::FromString(Sys->Stats());}));
    Add(Action(TEXT("Open top-down plan and cable schedule"),[GI](){GI->GetSubsystem<UTSAVPlanningSubsystem>()->OpenPlanner(true,TEXT("cable"));}),18);
    Add(Label(TEXT("Connectors   /   ")+UTSAVCableSubsystem::NameOf(Editing.Get()),14,Aqua));
    if(Editing.IsValid())
    {
        Add(Row({Field(TEXT("Port name"),&PortName,TEXT("Dante primary")),Field(TEXT("Physical connector"),&PortType,TEXT("etherCON, BNC, L21-30 ..."))}));
        auto Choice=[&](FString D,FString Name)
        {
            return SNew(SCheckBox).IsChecked_Lambda([this,D](){return Direction==D?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
                .OnCheckStateChanged_Lambda([this,D](ECheckBoxState){Direction=D;})[Label(Name)];
        };
        Add(Row({Choice(TEXT("in"),TEXT("Input")),Choice(TEXT("out"),TEXT("Output")),Choice(TEXT("both"),TEXT("Both")),
            Action(TEXT("Add port"),[this,Sys](){Sys->ConnectPort(Editing.Get(),PortName,PortType,Direction);},true)}));
    }
    Add(SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Muted).Text_Lambda([this,Sys](){return FText::FromString(Sys->Ports(Editing.Get()));}));
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.02f,.04f,.068f)).Padding(22)[SNew(SScrollBox)+SScrollBox::Slot()[Content]];
}
void UTSAVCableWidget::NativeDestruct()
{
    if(System.IsValid())System->Cancel();
    Super::NativeDestruct();
}
void UTSAVCableWidget::ReleaseSlateResources(bool Children)
{
    Super::ReleaseSlateResources(Children);
    Options.Reset();
}

TSharedRef<SWidget> UTSAVCableLegend::RebuildWidget()
{
    auto* GI=GetGameInstance();
    if(!GI)return SNullWidget::NullWidget;
    auto* Wire=GI->GetSubsystem<UTSAVCableSubsystem>();
    auto* Planner=GI->GetSubsystem<UTSAVPlanningSubsystem>();
    auto Text=[](const FString& Label,FLinearColor Ink=FLinearColor::White)
    {
        return SNew(STextBlock).Text(FText::FromString(Label)).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold",9));
    };
    auto Picker=[Wire,Text](const FString& Key,const FString& Caption,const TCHAR* Hex)
    {
        return SNew(SCheckBox)
            .IsChecked_Lambda([Wire,Key](){return Wire->IsHidden(Key)?ECheckBoxState::Unchecked:ECheckBoxState::Checked;})
            .OnCheckStateChanged_Lambda([Wire,Key](ECheckBoxState State){Wire->Filter(Key,State!=ECheckBoxState::Checked);})
            [Text(Caption,FLinearColor::FromSRGBColor(FColor::FromHex(Hex)))];
    };
    auto Box=SNew(SVerticalBox);
    auto Key=SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(6,3))
        .ButtonColorAndOpacity(FLinearColor(.035f,.14f,.18f))
        .OnGetMenuContent_Lambda([Wire,Text,Picker]()->TSharedRef<SWidget>{
            auto Menu=SNew(SScrollBox);
            Menu->AddSlot().Padding(4)[SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
                .OnClicked_Lambda([Wire](){Wire->Filter(TEXT(""),false);return FReply::Handled();})[Text(TEXT("Show all cables"))]];
            Menu->AddSlot().Padding(4)[Text(TEXT("DEPARTMENTS"))];
            for(const auto* Area:{TEXT("Audio"),TEXT("Video"),TEXT("Lighting"),TEXT("Rigging"),TEXT("General")})
                Menu->AddSlot().Padding(4,3)[Picker(Area,Area,TEXT("#ddeafb"))];
            Menu->AddSlot().Padding(4)[Text(TEXT("CABLE TYPES"))];
            for(const auto* Type:{TEXT("Power"),TEXT("DMX"),TEXT("SDI"),TEXT("Display"),TEXT("Data"),TEXT("Fiber"),TEXT("Audio cable"),TEXT("Custom")})
                Menu->AddSlot().Padding(4,3)[Picker(Type,Type,TEXT("#ddeafb"))];
            Menu->AddSlot().Padding(4)[Text(TEXT("CONNECTORS AND SIGNALS"))];
            for(const auto& P:Wire->Presets())
                Menu->AddSlot().Padding(4,3)[Picker(FString(TEXT("profile:"))+P.Id,P.Label,P.Color)];
            return SNew(SBox).WidthOverride(256).MaxDesiredHeight(420)[Menu];
        }).ButtonContent()[Text(TEXT("Cable colors  /  filters"))];
    Box->AddSlot().AutoHeight()[Key];
    auto Row=SNew(SHorizontalBox);
    for(const auto* Id:{TEXT("ac"),TEXT("dmx"),TEXT("sdi3"),TEXT("xlr"),TEXT("cat6"),TEXT("sm"),TEXT("custom")})
    {
        const auto* P=Wire->Presets().FindByPredicate([Id](const auto& V){return FString(V.Id)==Id;});
        if(!P)continue;
        const FString Name=Wire->Category(Id);
        Row->AddSlot().AutoWidth().Padding(3,4)[Text(Name==TEXT("Audio cable")?TEXT("Audio"):Name,FLinearColor::FromSRGBColor(FColor::FromHex(P->Color)))];
    }
    Box->AddSlot().AutoHeight()[Row];
    Box->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredWidth(325)[SNew(STextBlock)
        .AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",9)).ColorAndOpacity(FLinearColor(.68f,.79f,.90f))
        .Text_Lambda([Wire](){
            if(!Wire->Focused.IsEmpty())return FText::FromString(Wire->FocusName);
            return FText::FromString(Wire->Hidden.IsEmpty()?TEXT("Ctrl + click a cable to cycle overlapping runs"):TEXT("Filters active   /   Ctrl + click to cycle runs"));
        })]];
    return SNew(SBorder).Padding(7).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(.008f,.02f,.038f,.91f))
        .Visibility_Lambda([Planner,Wire](){return Planner->IsCableOverlayVisible()&&Wire->HasRuns()?EVisibility::SelfHitTestInvisible:EVisibility::Collapsed;})[Box];
}
