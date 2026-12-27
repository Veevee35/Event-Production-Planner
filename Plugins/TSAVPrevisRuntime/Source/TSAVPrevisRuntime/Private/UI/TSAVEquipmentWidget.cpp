// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVEquipmentWidget.h"
#include "UI/TSAVMathField.h"
#include "Core/TSAVUnits.h"
#include "Audio/TSAVAudio.h"
#include "Video/TSAVProjection.h"
#include "TSAVVideoSwitcher.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "TSAVDialogStyle.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SSpacer.h"
#include "Styling/CoreStyle.h"

namespace TSAVEquipment
{
    static const FLinearColor Mint(.13f,.84f,.72f), Dim(.62f,.74f,.84f), Ink(.014f,.026f,.047f), Card(.029f,.05f,.084f);
    static TSharedRef<STextBlock> Label(FString S,int32 Size=11,FLinearColor Color=Dim)
    {
        return SNew(STextBlock).Text(FText::FromString(S)).ColorAndOpacity(Color).AutoWrapText(true)
            .Font(FCoreStyle::GetDefaultFontStyle(Size>=13?"Bold":"Regular",Size));
    }
    static TSharedRef<SButton> Button(const FString& S,TFunction<void()> F,bool bPrimary=false)
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(bPrimary?Mint:FLinearColor(.066f,.113f,.172f))
        .ContentPadding(FMargin(13,8)).HAlign(HAlign_Center)
        .OnClicked_Lambda([F](){ F(); return FReply::Handled(); })[Label(S,11,bPrimary?Ink:FLinearColor::White)];
    }
}

FString UTSAVEquipmentWidget::Read(const FString& Key) const
{
    const auto* Box=Inputs.Find(Key);
    return Box && Box->IsValid()? (*Box)->GetText().ToString().TrimStartAndEnd():FString();
}

void UTSAVEquipmentWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    TSAVUnits::OnChanged().Remove(UnitsHandle);
    UnitsHandle.Reset();
    Super::ReleaseSlateResources(bReleaseChildren);
    JointFields.Reset(); JointPitch.Reset(); JointOverrides.Reset(); LengthsCm.Reset();
    Inputs.Reset(); Library.Reset(); Result.Reset();
}
void UTSAVEquipmentWidget::Put(const FString& Key,double Value)
{
    if (auto Box=Inputs.FindRef(Key)) Box->SetText(FText::FromString(TSAVUnits::Number(Value)));
}

void UTSAVEquipmentWidget::SetLength(const FString& Key,double Cm)
{
    TGuardValue<bool> Guard(bUpdating,true);
    LengthsCm.Add(Key,Cm);
    Put(Key,TSAVUnits::ToDisplay(Cm));
}

void UTSAVEquipmentWidget::Units()
{
    {
        TGuardValue<bool> Guard(bUpdating,true);
        for(const auto& It:LengthsCm)
        {
            if(bRatio && It.Key==TEXT("throw")) continue;
            if(Read(It.Key).IsNumeric()) Put(It.Key,TSAVUnits::ToDisplay(It.Value));
        }
    }
    Update(false);
}

void UTSAVEquipmentWidget::SetUniform(bool bReplaceCustom)
{
    const FString Value=Read(TEXT("splay"));
    if(!Value.IsNumeric() || !(FCString::Atod(*Value)>=0 && FCString::Atod(*Value)<=15)) return;
    TGuardValue<bool> Guard(bUpdating,true);
    for(int32 I=0;I<JointFields.Num();++I)
    {
        if(bReplaceCustom) JointOverrides[I]=false;
        if(!JointOverrides[I]) JointFields[I]->SetText(FText::FromString(Value));
    }
}

TSharedRef<SWidget> UTSAVEquipmentWidget::BuildJoints(const ATSAVAudioActor* Audio)
{
    using namespace TSAVEquipment;
    JointFields.Reset(); JointPitch.Reset(); JointOverrides.Reset();
    auto Rows=SNew(SVerticalBox).Visibility_Lambda([this](){
        return VisibleJoints>0?EVisibility::Visible:EVisibility::Collapsed;
    });
    Rows->AddSlot().AutoHeight().Padding(0,0,0,6)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("CABINET ANGLES"),12,Mint)]
        +SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Set all to default"),[this](){SetUniform(true);Update(false);})]];
    Rows->AddSlot().AutoHeight().Padding(0,0,0,6)[Label(TEXT("Box 1 uses the top tilt. Each following angle adds to the box above it. Decimal degrees are allowed."),10)];
    Rows->AddSlot().AutoHeight().Padding(0,2)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(.3f)[Label(TEXT("Cabinet"),10)]
        +SHorizontalBox::Slot().FillWidth(.38f)[Label(TEXT("Splay (deg)"),10)]
        +SHorizontalBox::Slot().FillWidth(.32f).Padding(8,0)[Label(TEXT("Down (deg)"),10)]];
    for(int32 I=0;I<31;++I)
    {
        const bool Existing=Audio && Audio->GetJointAnglesDeg().IsValidIndex(I);
        const float Angle=Existing?Audio->GetJointAnglesDeg()[I]:Audio?Audio->GetSplayDeg():0.f;
        JointOverrides.Add(Existing && !FMath::IsNearlyEqual(Angle,Audio->GetSplayDeg()));
        auto Field=SNew(STSAVMathText).Padding(FMargin(7,5)).Text(FText::FromString(TSAVUnits::Number(Angle)))
            .OnTextChanged_Lambda([this,I](const FText&){
                if(!bUpdating){JointOverrides[I]=true;Update(false);}
            });
        auto Pitch=Label(TEXT(""),11,Mint);
        JointFields.Add(Field); JointPitch.Add(Pitch);
        Rows->AddSlot().AutoHeight().Padding(0,2)[SNew(SHorizontalBox)
            .Visibility_Lambda([this,I](){return I<VisibleJoints?EVisibility::Visible:EVisibility::Collapsed;})
            +SHorizontalBox::Slot().FillWidth(.3f).VAlign(VAlign_Center)
                [Label(FString::Printf(TEXT("Box %d"),I+2),11,FLinearColor::White)]
            +SHorizontalBox::Slot().FillWidth(.38f)[Field]
            +SHorizontalBox::Slot().FillWidth(.32f).Padding(8,0).VAlign(VAlign_Center)[Pitch]];
    }
    return Rows;
}

void UTSAVEquipmentWidget::RefreshList(const FString& Filter)
{
    if(!Library) return;
    using namespace TSAVEquipment;
    Library->ClearChildren();
    TArray<FString> Words; Filter.ParseIntoArrayWS(Words);
    for(const auto& Model: FTSAVAudioCatalog::All())
    {
        const TCHAR* Kind[]={TEXT("Line array"),TEXT("Subwoofer"),TEXT("Monitor"),TEXT("Fill"),TEXT("Amplifier"),TEXT("Processor")};
        const FString Name=Model.Label()+TEXT("  /  ")+Kind[static_cast<int32>(Model.Kind)];
        if (Words.ContainsByPredicate([&](const FString& Word){return !Name.Contains(Word);})) continue;
        Library->AddSlot().Padding(0,2)[Button(Name,[this,Id=Model.Id](){ModelId=Id;Update(false);})];
    }
    if(!Library->GetChildren()->Num()) Library->AddSlot()[Label(TEXT("No matches. Try a brand or model."))];
    Library->ScrollToStart();
}

TSharedRef<SWidget> UTSAVEquipmentWidget::RebuildWidget()
{
    using namespace TSAVEquipment;
    bUpdating=true; Inputs.Reset(); LengthsCm.Reset();
    TSAVUnits::OnChanged().Remove(UnitsHandle);
    UnitsHandle=TSAVUnits::OnChanged().AddUObject(this,&UTSAVEquipmentWidget::Units);
    auto* Audio=Cast<ATSAVAudioActor>(Editing.Get());
    auto* Screen=Cast<ATSAVProjection>(Editing.Get());
    if(bProjection ? !Screen : !Audio) {Editing.Reset(); Audio=nullptr; Screen=nullptr;}
    const FTSAVProjectionSpec P=Screen?Screen->GetSpec():FTSAVProjectionSpec();
    bRear=P.bRear; bGuide=P.bGuide; bLegs=P.bLegs; bRatio=false;
    bFlown=Audio && Audio->IsFlown();
    bTwoMotors=Audio && Audio->GetMotorCount()==2;
    bSideways=Audio && Audio->IsSideways();
    ModelId=Audio && Audio->GetModel()?Audio->GetModel()->Id:TEXT("meyer-leopard");
    const FVector Pos=Editing.IsValid()?Editing->GetActorLocation():FVector(Placement.X,Placement.Y,bProjection?P.Height*.5+100:0);
    auto Left=SNew(SVerticalBox),Right=SNew(SVerticalBox);
    auto Entry=[this](FString Key,FString Name,FString Value)->TSharedRef<SWidget>
    {
        const auto Kind=Key==TEXT("name") ? ETSAVNumber::Text :
            Key==TEXT("count") || Key==TEXT("pick") ? ETSAVNumber::Whole : ETSAVNumber::Real;
        auto Input=SNew(STSAVMathText,Kind).Text(FText::FromString(Value)).Padding(FMargin(7,6))
            .OnTextChanged_Lambda([this,Key](const FText& V){
                if(bUpdating)return;
                const FString Text=V.ToString().TrimStartAndEnd();
                if(LengthsCm.Contains(Key) && !(bRatio && Key==TEXT("throw")) && Text.IsNumeric())
                {
                    const double Number=FCString::Atod(*Text);
                    if(FMath::IsFinite(Number))LengthsCm[Key]=TSAVUnits::ToCm(Number);
                }
                if(Key==TEXT("splay"))SetUniform(false);
                Update(false);
            });
        Inputs.Add(Key,Input);
        auto Caption=SNew(STextBlock).ColorAndOpacity(TSAVEquipment::Dim).AutoWrapText(true)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
            .Text_Lambda([this,Key,Name](){
                if(bRatio && Key==TEXT("throw"))return FText::FromString(TEXT("Throw ratio"));
                return FText::FromString(LengthsCm.Contains(Key)?Name+TEXT(" (")+TSAVUnits::DistanceUnit()+TEXT(")"):Name);
            });
        return SNew(SVerticalBox)+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Caption]
            +SVerticalBox::Slot().AutoHeight()[Input];
    };
    auto Number=[&](FString Key,FString Name,double Value)
    {
        auto Widget=Entry(Key,Name,TEXT(""));Put(Key,Value);return Widget;
    };
    auto Length=[&](FString Key,FString Name,double Cm)
    {
        auto Widget=Entry(Key,Name,TEXT(""));SetLength(Key,Cm);return Widget;
    };
    auto Pair=[&](TSharedRef<SWidget> L,TSharedRef<SWidget> R)
    {
        Right->AddSlot().AutoHeight().Padding(0,6)
            [SNew(SHorizontalBox)+SHorizontalBox::Slot().Padding(0,0,6,0)[L]+SHorizontalBox::Slot().Padding(6,0,0,0)[R]];
    };
    auto Choice=[this](FString A,FString B,bool* Flag,TFunction<void()> Change=nullptr)->TSharedRef<SWidget>
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,8))
            .ButtonColorAndOpacity(FLinearColor(.064,.136,.188))
            .OnClicked_Lambda([this,Flag,Change](){if(Change)Change();else *Flag=!*Flag; Update(false);return FReply::Handled();})
            [SNew(STextBlock).Text_Lambda([A,B,Flag](){return FText::FromString((*Flag?B:A)+TEXT("   / change"));})
             .ColorAndOpacity(TSAVEquipment::Mint).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))];
    };
    auto Summary=SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",12)).ColorAndOpacity(FLinearColor::White);
    Result=Summary;
    if(bProjection)
    {
        Left->AddSlot().AutoHeight()[Label(TEXT("SCREEN PRESETS"),12,Mint)];
        auto Preset=[&](FString Name,double W,double H)
        {
            auto Caption=SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor::White)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
                .Text_Lambda([Name,W,H](){
                    return FText::FromString(TSAVUnits::Number(TSAVUnits::ToDisplay(W),3)+TEXT(" x ")+
                        TSAVUnits::Number(TSAVUnits::ToDisplay(H),3)+TEXT(" ")+TSAVUnits::DistanceUnit()+TEXT("   /   ")+Name);
                });
            Left->AddSlot().AutoHeight().Padding(0,4)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
                .ButtonColorAndOpacity(FLinearColor(.066f,.113f,.172f)).ContentPadding(FMargin(13,8)).HAlign(HAlign_Center)
                .OnClicked_Lambda([this,W,H](){
                    SetLength(TEXT("w"),W);SetLength(TEXT("h"),H);Update(false);return FReply::Handled();
                })[Caption]];
        };
        Preset(TEXT("Fast-Fold"),365.76,213.36);
        Preset(TEXT("Widescreen"),487.68,274.32);
        Preset(TEXT("Standard"),243.84,182.88);
        Preset(TEXT("Widescreen"),609.6,342.9);
        Left->AddSlot().AutoHeight().Padding(0,14)[Label(TEXT("Distance is perpendicular from screen to lens. Rise and side shift are relative to image center. Check lens range, shift and clearances on site."))];
        Left->AddSlot().AutoHeight()[Label(TEXT("A new screen follows Program if a switcher exists. Select the screen to change its video route."))];
        Pair(Length(TEXT("w"),TEXT("Image width"),P.Width),Length(TEXT("h"),TEXT("Image height"),P.Height));
        Pair(Choice(TEXT("Front"),TEXT("Rear"),&bRear),Choice(TEXT("Distance"),TEXT("Throw ratio"),&bRatio,[this](){
            const double W=LengthsCm[TEXT("w")];
            if(W<=0 || !Read(TEXT("w")).IsNumeric() || !Read(TEXT("throw")).IsNumeric())return;
            TGuardValue<bool> Guard(bUpdating,true);
            if(bRatio) SetLength(TEXT("throw"),FCString::Atod(*Read(TEXT("throw")))*W);
            else Put(TEXT("throw"),LengthsCm[TEXT("throw")]/W);
            bRatio=!bRatio;
        }));
        Pair(Length(TEXT("throw"),TEXT("Throw distance"),P.Distance),Entry(TEXT("name"),TEXT("Projector model"),P.Projector));
        Pair(Length(TEXT("side"),TEXT("Lens shift right (+)"),P.Side),Length(TEXT("rise"),TEXT("Lens above center (+)"),P.Rise));
        Pair(Choice(TEXT("No guides"),TEXT("Throw guides"),&bGuide),Choice(TEXT("Hanging"),TEXT("Legs"),&bLegs));
    }
    else
    {
        Left->AddSlot().AutoHeight().Padding(0,0,0,10)[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).HintText(FText::FromString(TEXT("Search brand, model or type"))).Padding(7)
            .OnTextChanged_Lambda([this](const FText& S){RefreshList(S.ToString());})];
        Left->AddSlot().FillHeight(1)[SAssignNew(Library,SScrollBox)];
        RefreshList(TEXT(""));
        Pair(Number(TEXT("count"),TEXT("Units in stack / array"),Audio?Audio->GetCount():1),Choice(TEXT("Ground"),TEXT("Flown"),&bFlown,[this](){
            bFlown=!bFlown;SetLength(TEXT("z"),bFlown?487.68:0.);
        }));
        auto CanRoll=[this](){
            const auto* Model=FTSAVAudioCatalog::Find(ModelId);
            return !bFlown && Model && Model->Kind==ETSAVAudioKind::Fill;
        };
        Pair(Number(TEXT("yaw"),TEXT("Z rotation (deg)"),Audio?Audio->GetActorRotation().Yaw:0.),
            SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility_Lambda([this](){return bFlown?EVisibility::Visible:EVisibility::Collapsed;})
                [Choice(TEXT("1 motor"),TEXT("2 motors"),&bTwoMotors)]]
            +SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility_Lambda([CanRoll](){return CanRoll()?EVisibility::Visible:EVisibility::Collapsed;})
                [Choice(TEXT("Upright"),TEXT("Rotated 90 deg"),&bSideways)]]);
        Right->AddSlot().AutoHeight().Padding(0,5)[SNew(SVerticalBox)
            .Visibility_Lambda([this](){return bFlown && !bTwoMotors?EVisibility::Visible:EVisibility::Collapsed;})
            +SVerticalBox::Slot().AutoHeight()[Number(TEXT("pick"),TEXT("Bracket pick (1 front to 13 rear, 0 for direct tilt)"),Audio?Audio->GetPickPoint():0)]
            +SVerticalBox::Slot().AutoHeight().Padding(0,4)[Label(TEXT("Pick tilt is a preview based on equal cabinet masses. Confirm the pick with the manufacturer."),10)]];
        Pair(Number(TEXT("splay"),TEXT("Default splay (deg)"),Audio?Audio->GetSplayDeg():0),
            SNew(SBox).IsEnabled_Lambda([this,CanRoll](){
                return !(CanRoll() && bSideways) && !(bFlown && !bTwoMotors && FCString::Atoi(*Read(TEXT("pick")))!=0);
            })[Number(TEXT("tilt"),TEXT("Direct tilt down (deg)"),Audio?Audio->GetTiltDeg():0)]);
        Right->AddSlot().AutoHeight().Padding(0,6)[BuildJoints(Audio)];
        Right->AddSlot().AutoHeight().Padding(0,7)[Label(TEXT("Height is the top of a hang or base of a stack. Confirm hardware, angles and coverage with the equipment supplier."))];
    }
    Pair(Length(TEXT("x"),TEXT("Upstage  /  X"),Pos.X), Length(TEXT("y"),TEXT("House right  /  Y"),Pos.Y));
    Right->AddSlot().AutoHeight().Padding(0,6)
        [Length(TEXT("z"),bProjection?TEXT("Screen bottom"):TEXT("Reference height"),Pos.Z-(bProjection?P.Height*.5:0))];
    auto SummaryPanel=SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(bProjection?Ink:Card).Padding(10)[Summary];
    if(bProjection) Right->AddSlot().AutoHeight().Padding(0,12)[SummaryPanel];
    else Left->AddSlot().AutoHeight().Padding(0,12,0,0)[SummaryPanel];
    auto Controls=SNew(SHorizontalBox);
    Controls->AddSlot().AutoWidth()[Button(TEXT("Cancel"),[this](){RemoveFromParent();})];
    Controls->AddSlot().FillWidth(1)[SNew(SSpacer)];
    if(Editing.IsValid()) Controls->AddSlot().AutoWidth().Padding(0,0,10,0)[Button(TEXT("Place as new"),[this](){
        auto Prev=Editing;Editing.Reset();if(!Update(true)) Editing=Prev;
    })];
    Controls->AddSlot().AutoWidth()[Button(Editing.IsValid()?TEXT("Apply changes"):TEXT("Place in room"),[this](){Update(true);},true)];
    bUpdating=false;
    Update(false);
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.004,.009,.018,.86))
        .HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(14)
        [SNew(SBox).WidthOverride(870).HeightOverride(690)
        [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Card).Padding(22)
        [SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,15)[Label(bProjection?TEXT("Screen and projector"):TEXT("Audio equipment"),21,FLinearColor::White)]
        +SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
         +SHorizontalBox::Slot().FillWidth(.43).Padding(0,0,18,0)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Ink).Padding(14)[Left]]
         +SHorizontalBox::Slot().FillWidth(.57)[SNew(SScrollBox)+SScrollBox::Slot()[Right]]]
        +SVerticalBox::Slot().AutoHeight().Padding(0,14,0,0)[Controls]]]];
}

bool UTSAVEquipmentWidget::Update(bool bApply)
{
    if(!Result || bUpdating) return false;
    auto Fail=[&](FString S){Result->SetText(FText::FromString(S));Result->SetColorAndOpacity(FLinearColor(1,.53,.26));return false;};
    const auto* Model=FTSAVAudioCatalog::Find(ModelId);
    const bool bRoll=!bProjection && !bFlown && bSideways && Model && Model->Kind==ETSAVAudioKind::Fill;
    const bool bSingle=!bProjection && bFlown && !bTwoMotors;
    for(const auto& It:Inputs)
    {
        if(It.Key==TEXT("name")) continue;
        if(It.Key==TEXT("pick") && !bSingle) continue;
        if(It.Key==TEXT("tilt") && (bRoll || (bSingle && FCString::Atoi(*Read(TEXT("pick")))!=0))) continue;
        const FString S=Read(It.Key);
        if(!S.IsNumeric() || !FMath::IsFinite(FCString::Atod(*S)) || FMath::Abs(FCString::Atod(*S))>100000)
            return Fail(TEXT("Enter a number in each field. Use a minus sign for a negative offset."));
    }
    auto N=[&](const TCHAR* Key){return FCString::Atod(*Read(Key));};
    auto Cm=[this](const TCHAR* Key){return LengthsCm.FindRef(Key);};
    const double U=TSAVUnits::ToCm(1.);
    TArray<float> Angles;
    FVector Position=FVector(Cm(TEXT("x")),Cm(TEXT("y")),Cm(TEXT("z")));
    FTSAVProjectionSpec P;
    const int32 Pick=bSingle ? FMath::RoundToInt(N(TEXT("pick"))) : 0;
    int Count=FMath::RoundToInt(N(TEXT("count")));float Splay=N(TEXT("splay")),Tilt=N(TEXT("tilt"));
    FString Title,Info;
    if (bProjection)
    {
        P.Width=Cm(TEXT("w")); P.Height=Cm(TEXT("h"));
        P.Distance=bRatio?N(TEXT("throw"))*P.Width:Cm(TEXT("throw"));
        P.Side=Cm(TEXT("side"));P.Rise=Cm(TEXT("rise"));
        P.Projector=Read(TEXT("name")); if(P.Projector.IsEmpty()) P.Projector=TEXT("Projector");
        P.bRear=bRear; P.bGuide=bGuide; P.bLegs=bLegs;
        if(!P.Valid()) return Fail(FString::Printf(TEXT("Check the screen size and throw. Minimum size %.3f x %.3f %s. Minimum throw %s. Use up to 96 characters for the model."),
            30./U,20./U,TSAVUnits::DistanceUnit(),*TSAVUnits::Length(10,3)));
        if(Position.Z<0) return Fail(TEXT("Enter a screen bottom at or above floor level."));
        Position.Z+=P.Height*.5;
        FRotator Orientation=Editing.IsValid()?Editing->GetActorRotation():FRotator::ZeroRotator;
        const FVector Target=Position+Orientation.RotateVector(P.Lens());
        if(Target.Z<0)return Fail(TEXT("The lens would be below floor level. Increase the screen height or lens rise."));
        Info=FString::Printf(TEXT("%.2f : 1 throw   /   %.2f %s from screen\nLens at X %.2f   Y %.2f   Z %.2f %s\nImage diagonal %.1f %s"),
            P.Distance/P.Width,P.Distance/U,TSAVUnits::DistanceUnit(),Target.X/U,Target.Y/U,Target.Z/U,TSAVUnits::DistanceUnit(),
            TSAVUnits::Short(FMath::Sqrt(P.Width*P.Width+P.Height*P.Height)),TSAVUnits::DetailUnit());
        Title=TEXT("Projection / ")+P.Projector;
    }
    else
    {
        if(!Model || Count!=N(TEXT("count")) || Count<1 || Count>32)
            return Fail(TEXT("Choose a model and enter a whole number from 1 to 32 cabinets."));
        if(bSingle && (Pick!=N(TEXT("pick")) || Pick<0 || Pick>FTSAVAudioCatalog::PickHoles))
            return Fail(TEXT("Choose bracket hole 1 to 13 or enter 0 for direct tilt."));
        if(bRoll && Count!=1) return Fail(TEXT("Rotate one front fill at a time. Use separate cabinets for a row."));
        if(bRoll || Pick) Tilt=0;
        VisibleJoints=Count-1;
        for(int32 I=0;I<VisibleJoints;++I) JointPitch[I]->SetText(FText::FromString(TEXT("-")));
        if(Splay<0 || Splay>15 || Tilt < -45 || Tilt>75)
            return Fail(TEXT("Use 0 to 15 degrees of default splay and a top tilt from -45 to 75 degrees."));
        for(int32 I=0;I<VisibleJoints;++I)
        {
            const FString Entry=JointFields[I]->GetText().ToString().TrimStartAndEnd();
            const double Joint=FCString::Atod(*Entry);
            if(!Entry.IsNumeric() || !FMath::IsFinite(Joint) || Joint<0 || Joint>15)
                return Fail(FString::Printf(TEXT("Box %d needs a splay between 0 and 15 degrees."),I+2));
            Angles.Add(static_cast<float>(Joint));
        }
        if(Pick) Tilt=FTSAVAudioCatalog::PickTiltDeg(*Model,Count,Splay,Angles,Pick);
        double Down=Tilt;
        for(int32 I=0;I<VisibleJoints;++I)
        {
            Down+=Angles[I];
            JointPitch[I]->SetText(FText::FromString(TSAVUnits::Number(Down,3)));
            if(Down>85.0001)
                return Fail(FString::Printf(TEXT("Box %d exceeds 85 degrees down. Reduce the tilt or splay."),I+2));
        }
        if(!FTSAVAudioCatalog::Valid(Count,Splay,Tilt,Angles)) return Fail(TEXT("Check the angles and top tilt."));
        FVector Size=FTSAVAudioCatalog::SizeCm(*Model,Count,Splay,bFlown,Tilt,Angles,bRoll);
        if(Position.Z<0 || (bFlown && Position.Z<Size.Z))return Fail(TEXT("Stack would extend below the floor. Raise its reference height or use fewer cabinets."));
        Title=FString::Printf(TEXT("%d x %s"),Count,*Model->Label());
        FString Weight=Model->MassKg>0?TSAVUnits::Weight(Count*Model->MassKg):TEXT("Weight unknown");
        Info=FString::Printf(TEXT("%s\n%.2f W x %.2f D x %.2f H %s  %s\nUnits only  /  %s\nSee PA loads for rigging and cable mass."),*Title,
            Size.Y/U,Size.X/U,Size.Z/U,TSAVUnits::DistanceUnit(),Model->bEstimated?TEXT("(approx.)"):TEXT(""),*Weight);
        if(bFlown) Info+=FString::Printf(TEXT("\nTop tilt %.2f deg   /   Motor top %s"),Tilt,*TSAVUnits::Length(Position.Z+FTSAVAudioCatalog::HoistRiseCm));
    }
    Result->SetText(FText::FromString(Info));
    Result->SetColorAndOpacity(TSAVEquipment::Mint);
    if(!bApply) return true;
    if(!GetGameInstance() || !GetWorld()) return false;
    auto* Commands=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
    AActor* Actor=Editing.Get();
    const bool bNew=!Actor;
    if(Actor)
    {
        auto* Obj=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
        if(!Obj || Obj->bLocked)return Fail(TEXT("Unlock this object to edit it."));
        if(!Actor->GetActorScale3D().Equals(FVector::OneVector,.001))return Fail(TEXT("Return the object's scale to 1 or place a new unit to keep true dimensions."));
    }
    else Actor=GetWorld()->SpawnActor<AActor>(bProjection?ATSAVProjection::StaticClass():ATSAVAudioActor::StaticClass(),Position,FRotator::ZeroRotator);
    if(!Actor)return Fail(TEXT("Could not add this object."));
    FString Before=Cast<ITSAVStateSerializable>(Actor)->CaptureTSAVState();
    const FTransform BeforePose=Actor->GetActorTransform();
    if(bProjection && !bNew && !Actor->GetActorLocation().Equals(Position,.02))
    {
        FTransform Tr=Actor->GetActorTransform();Tr.SetLocation(Position);
        Commands->SetActorTransform(Actor,Tr,FText::FromString(TEXT("Position equipment")));
    }
    bool OK=false;
    if(auto* Screen=Cast<ATSAVProjection>(Actor))
    {
        OK=Screen->Configure(P);
        if(bNew) for(TActorIterator<ATSAVVideoSwitcher> It(GetWorld());It;++It){Screen->SetVideoRoute(*It,TEXT("Program"));break;}
    }
    else if(auto* Audio=Cast<ATSAVAudioActor>(Actor))
    {
        OK=Audio->Configure(ModelId,Count,Splay,bFlown,Tilt,Angles,bTwoMotors?2:1,Pick,bRoll);
        if(OK)
        {
            FRotator Orientation=bRoll?FRotator::ZeroRotator:Audio->GetActorRotation();
            Orientation.Yaw=N(TEXT("yaw"));
            Actor->SetActorLocationAndRotation(Position,Orientation);
        }
    }
    if(!OK){if(bNew)Actor->Destroy();return Fail(TEXT("Could not apply those settings."));}
    auto* Scene=UTSAVSceneObjectComponent::EnsureForActor(Actor);
    if(bNew)
    {
        Scene->DisplayName=FText::FromString(Title);
        Scene->ObjectType=bProjection?ETSAVObjectType::Video:ETSAVObjectType::Scenic;
        if(!Commands->CommitSpawnedActor(Actor,FText::FromString(TEXT("Place equipment"))))
        {
            Actor->Destroy();
            return Fail(TEXT("This equipment exceeds the selected room bounds."));
        }
    }
    else if(!bProjection && !BeforePose.Equals(Actor->GetActorTransform(),1.e-7))
    {
        if(!Commands->CommitAppliedActorStates({Actor},{Before},FText::FromString(TEXT("Edit audio equipment")),{BeforePose}))
            return Fail(TEXT("This equipment exceeds the selected room bounds."));
        const FString Old=Scene->DisplayName.ToString();
        if(Old.Contains(TEXT(" x ")) && FChar::IsDigit(Old[0])) Commands->SetDisplayName(Actor,FText::FromString(Title));
    }
    else
    {
        FString PlacementError;
        Commands->CommitAppliedActorState(Actor,Before,FText::FromString(TEXT("Edit equipment")),&PlacementError);
        if(!PlacementError.IsEmpty())return Fail(PlacementError);
        const FString Old=Scene->DisplayName.ToString();
        if(Old.StartsWith(TEXT("Projection / ")) || (Old.Contains(TEXT(" x ")) && FChar::IsDigit(Old[0])))
            Commands->SetDisplayName(Actor,FText::FromString(Title));
    }
    if(auto* Local=GetOwningLocalPlayer()) Local->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Actor);
    RemoveFromParent();
    return true;
}

