// Copyright TSAV. All Rights Reserved.
#include "Drape/TSAVDrapeWidget.h"
#include "UI/TSAVCalculation.h"
#include "Core/TSAVUnits.h"

#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "Stage/TSAVStage.h"
#include "Styling/CoreStyle.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVF34Widget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVDrapeControls
{
    const FLinearColor Ink(.011f,.021f,.038f), Card(.025f,.047f,.077f), Accent(.12f,.86f,.74f);
    const FLinearColor Muted(.57f,.70f,.83f), Selected(.008f,.245f,.22f), Control(.055f,.09f,.135f), Warning(1.f,.63f,.28f);
    constexpr float Foot=30.48f;
    static const FSlateBrush* Fill() {return FCoreStyle::Get().GetBrush("WhiteBrush");}
    static FSlateFontInfo Font(int Size,bool bBold=false)
    {
        return FCoreStyle::GetDefaultFontStyle(bBold?"Bold":"Regular",Size);
    }
    static TSharedRef<STextBlock> Text(const FString& Content,int Size=10,FLinearColor Color=Muted,bool bBold=false)
    {
        return SNew(STextBlock).Text(FText::FromString(Content)).Font(Font(Size,bBold)).ColorAndOpacity(Color).AutoWrapText(true);
    }
    static TSharedRef<SWidget> Button(const FString& Caption,TFunction<void()> Action,TFunction<bool()> Active={})
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(7,7)).HAlign(HAlign_Center)
            .ButtonColorAndOpacity_Lambda([Active]{return Active && Active()?Selected:Control;})
            .OnClicked_Lambda([Action]{Action();return FReply::Handled();})
            [Text(Caption,10,FLinearColor::White,true)];
    }

    class SDrapeSketch final : public SLeafWidget
    {
    public:
        SLATE_BEGIN_ARGS(SDrapeSketch) {}
            SLATE_ARGUMENT(FTSAVDrapeSpec*, Model)
            SLATE_ARGUMENT(TFunction<float()>, Automatic)
        SLATE_END_ARGS()
        void Construct(const FArguments& Args){Data=Args._Model;AutoWidth=Args._Automatic;}
        virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(180,83);}
        virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& List,
            int32 Layer,const FWidgetStyle&,bool) const override
        {
            auto D=*Data;
            if(D.Width==0 && AutoWidth)D.Width=AutoWidth();
            FString Why;
            if(!D.Validate(Why))return Layer;
            const FVector2f Size(G.GetLocalSize());
            if(Size.X<20 || Size.Y<20)return Layer;
            auto Rect=[&](int32 Index,float X,float Y,float W,float H,FLinearColor Color)
            {
                FSlateDrawElement::MakeBox(List,Layer+Index,G.ToPaintGeometry(FVector2f(W,H),
                    FSlateLayoutTransform(FVector2f(X,Y))),Fill(),ESlateDrawEffect::None,Color);
            };
            Rect(0,0,0,Size.X,Size.Y,Card);
            TArray<FVector2f> Run, Motors;
            if(D.bFlown)FTSAVF34Catalog::Diagram(D.HeaderRig,D.HeaderWidthCm(),Run,Motors);
            const float Span=Run.Num()>1 ? Run.Last().X-Run[0].X : D.Width;
            const float Scale=FMath::Min((Size.X-18)/Span,(Size.Y-18)/D.OverallTop());
            const float Floor=Size.Y-5,Top=Floor-D.Top()*Scale;
            const float W=D.Width*Scale,L=(Size.X-W)*.5f;
            const FLinearColor Color=FLinearColor::FromSRGBColor(D.Color);
            const int32 Steps=FMath::Clamp(FMath::RoundToInt(W),10,380);
            const float Cell=W/Steps;
            const int32 Waves=FMath::Clamp(FMath::RoundToInt(D.Width/18),1,Steps/6);
            Rect(1,L-6,Floor,12+W,1,Control);
            Rect(1,L-1,Top-1,2+W,2,Muted);
            if(D.bFlown)
            {
                const float HeaderH=FMath::Max(3.f,29*Scale);
                const auto Finish=FLinearColor::FromSRGBColor(D.HeaderRig.bBlack ? FColor(40,44,49) : FColor(189,198,207));
                Rect(3,(Size.X-Span*Scale)*.5f,Top-HeaderH,Span*Scale,HeaderH,Finish);
                for(const auto& Motor:Motors)
                    Rect(3,Size.X*.5f+Motor.X*Scale-2,Top-HeaderH-5,4,5,Warning);
            }
            for(int32 I=0;I<Steps;++I)
            {
                const float Shade=.66f+.37f*FMath::Sin(UE_TWO_PI*Waves*I/Steps);
                FLinearColor Surface=Color*Shade;
                Surface.A=1;
                Rect(2,L+Cell*I,Top+1,Cell+.2f,FMath::Max(1.f,D.Height*Scale-1),Surface);
            }
            const int32 Marks=FMath::Min(D.Bays(),FMath::Max(1,FMath::FloorToInt(W/5)));
            for(int32 J=0;J<=Marks;++J)
            {
                const float X=L+W*J/Marks;
                if(D.bFlown)
                {
                    Rect(3,X-1,Top-2,2,3,Accent);
                }
                else
                {
                    Rect(3,X-.55f,Top,1.1,Floor-Top,Muted*.55f);
                    Rect(3,X-3,Floor-1,6,2,Muted);
                }
            }
            return Layer+3;
        }
    private:
        FTSAVDrapeSpec* Data=nullptr;
        TFunction<float()> AutoWidth;
    };

    class SDrapeControls final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SDrapeControls) {}
            SLATE_ARGUMENT(FTSAVDrapeSpec*, Model)
            SLATE_ARGUMENT(TFunction<void()>, Notify)
            SLATE_ARGUMENT(TFunction<float()>, Automatic)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            Value=Args._Model;
            Changed=Args._Notify;
            AutoWidth=Args._Automatic;
            Value->FitHeaderMotors(AutoWidth ? AutoWidth() : 0.f);
            auto Content=SNew(SVerticalBox);
            auto Add=[Content](TSharedRef<SWidget> Widget,float Space=8)
            {
                Content->AddSlot().AutoHeight().Padding(0,Space,0,0)[Widget];
            };
            Add(Text(TEXT("Support"),13,FLinearColor::White,true),0);
            Add(SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)
                    [Button(TEXT("Ground supported"),[this]{Value->bFlown=false;Refresh();},[this]{return !Value->bFlown;})]
                +SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("Flown"),[this]{Value->bFlown=true;Refresh();},[this]{return Value->bFlown;})]);
            Add(SNew(SBox).Visibility_Lambda([this]{return Value->bFlown?EVisibility::Visible:EVisibility::Collapsed;})
                [FTSAVF34Panel::TrussColor(Value->HeaderRig.bBlack,[this]{Refresh();})]);
            Add(SAssignNew(Fields,SHorizontalBox));
            BuildMeasures();
            TSAVUnits::OnChanged().AddSP(this,&SDrapeControls::BuildMeasures);
            if(AutoWidth)
                Add(SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Fit to stage"),[this]{Value->Width=0;Refresh();},[this]{return Value->Width==0;})]
                    +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(10,0,0,0)
                        [Text(TEXT("A width of 0 follows the stage size."))]);
            auto Presets=SNew(SHorizontalBox);
            Presets->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Text(TEXT("Height"))];
            for(const int Size:{8,10,12,16,20})
                Presets->AddSlot().FillWidth(1).Padding(0,0,4,0)[SNew(SButton)
                    .ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(4,7)).HAlign(HAlign_Center)
                    .ButtonColorAndOpacity_Lambda([this,Size]{return FMath::IsNearlyEqual(Value->Height,Foot*Size,.01f)?Selected:Control;})
                    .OnClicked_Lambda([this,Size]{Value->Height=Foot*Size;Refresh();return FReply::Handled();})
                    [SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(FLinearColor::White)
                        .Text_Lambda([Size]{return FText::FromString(TSAVUnits::Length(Foot*Size,TSAVUnits::Feet()?0:2));})]];
            Add(Presets);
            Add(SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(TEXT("Fabric color"),13,FLinearColor::White,true)]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)[SNew(STextBlock)
                    .Font(Font(11,true)).ColorAndOpacity(Muted).Text_Lambda([this]{return FText::FromString(Value->ColorName());})]
                +SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(58).HeightOverride(23)[SNew(SBorder)
                    .BorderImage(Fill()).BorderBackgroundColor_Lambda([this]{return FLinearColor::FromSRGBColor(Value->Color);})]],14);
            auto Palette=SNew(SHorizontalBox);
            const FColor Swatches[]={FColor(22,23,29),FColor(108,111,118),FColor(245,243,239),FColor(222,181,118),FColor(129,22,39),
                FColor(90,35,125),FColor(17,43,103),FColor(16,94,104),FColor(23,79,50)};
            const TCHAR* Names[]={TEXT("Black"),TEXT("Gray"),TEXT("White"),TEXT("Gold"),TEXT("Wine"),TEXT("Purple"),TEXT("Navy"),TEXT("Teal"),TEXT("Green")};
            for(int32 I=0;I<UE_ARRAY_COUNT(Swatches);++I)
            {
                const auto Color=Swatches[I];
                Palette->AddSlot().FillWidth(1).Padding(0,0,4,0)
                    [SNew(SBox).HeightOverride(33)[SNew(SButton).ToolTipText(FText::FromString(Names[I]))
                        .ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(2))
                        .ButtonColorAndOpacity_Lambda([this,Color]{return Value->Color==Color?Accent:Control;})
                        .OnClicked_Lambda([this,Color]{Value->Color=Color;Refresh();return FReply::Handled();})
                        [SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(FLinearColor::FromSRGBColor(Color))]]];
            }
            Add(Palette);
            Add(SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Channel(TEXT("Red"),&Value->Color.R)]
                +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Channel(TEXT("Green"),&Value->Color.G)]
                +SHorizontalBox::Slot().FillWidth(1)[Channel(TEXT("Blue"),&Value->Color.B)]);
            Add(SAssignNew(Preview,SDrapeSketch).Model(Value).Automatic(AutoWidth));
            Add(SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(12)
                [SNew(SVerticalBox)
                 +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11,true)).AutoWrapText(true).ColorAndOpacity(Accent)
                    .Text_Lambda([this]{return Summary();})]
                 +SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)[SNew(STextBlock).Font(Font(10)).AutoWrapText(true).ColorAndOpacity(Muted)
                    .Text_Lambda([this]{return FText::FromString(Value->bFlown?
                        TEXT("The bars hang from a dedicated F34 header. Adjust its motors below."):
                        TEXT("Floor plates and upright pipes appear at both ends and between bays. Allow space around the bases."));})]]);
            Add(SNew(SBox).Visibility_Lambda([this]{return Value->bFlown?EVisibility::Visible:EVisibility::Collapsed;})
                [FTSAVF34Panel::Build(Value->HeaderRig,[this]{Refresh();},[this]
                {
                    auto D=*Value;
                    if(D.Width==0 && AutoWidth)D.Width=AutoWidth();
                    return D.HeaderWidthCm();
                },&Value->bAutoMotorSpacing)]);
            ChildSlot[Content];
        }
    private:
        void Refresh()
        {
            Value->FitHeaderMotors(AutoWidth ? AutoWidth() : 0.f);
            if(Preview)Preview->Invalidate(EInvalidateWidgetReason::Paint);
            if(Changed)Changed();
        }
        FText Summary() const
        {
            FTSAVDrapeSpec D=*Value;
            if(AutoWidth && D.Width==0)D.Width=AutoWidth();
            FString Reason;
            if(!D.Validate(Reason))return FText::FromString(Reason);
            const TCHAR* Units=TSAVUnits::DistanceUnit();
            const float Scale=TSAVUnits::ToCm(1.);
            const int32 N=D.Bays();
            FString Label=FString::Printf(TEXT("%.2f %s wide   /   Top %.2f %s\n%d panel(s) and bars   /   %d %s"),
                D.Width/Scale,Units,D.Top()/Scale,Units,N,N+1,D.bFlown?TEXT("bar ties"):TEXT("uprights with bases"));
            if(D.bFlown)
            {
                Label+=FString::Printf(TEXT("\n%s F34 center trim %.2f %s   /   %d motor%s"),
                    D.HeaderRig.bBlack?TEXT("Black"):TEXT("Silver"),D.HeaderCenter().Z/Scale,Units,D.HeaderRig.Picks,
                    D.HeaderRig.Picks==1?TEXT(""):TEXT("s"));
                if(D.HeaderRig.Picks>1)
                {
                    const double Span=ATSAVF34Rig::SizeCm(D.HeaderRig,D.HeaderWidthCm()).Y;
                    const double Inset=Span*D.HeaderRig.EndInsetPercent*.01;
                    Label+=FString::Printf(TEXT("\n%s from each end   /   %s between motors"),
                        *TSAVUnits::Length(Inset),*TSAVUnits::Length((Span-2.*Inset)/(D.HeaderRig.Picks-1)));
                }
            }
            return FText::FromString(Label);
        }
        void BuildMeasures()
        {
            Fields->ClearChildren();
            Fields->AddSlot().FillWidth(1).Padding(0,0,7,0)[Measure(TEXT("Width"),&Value->Width,AutoWidth?0.f:30.f,100000.f)];
            Fields->AddSlot().FillWidth(1).Padding(0,0,7,0)[Measure(TEXT("Height"),&Value->Height,30,3000)];
            Fields->AddSlot().FillWidth(1).Padding(0,0,7,0)[Measure(TEXT("Max bay"),&Value->MaxSpan,60,1000)];
            Fields->AddSlot().FillWidth(1)[SNew(SBox).IsEnabled_Lambda([this]{return Value->bFlown;})
                [Measure(TEXT("Lower edge"),&Value->Clearance,0,3000,true)]];
        }
        TSharedRef<SWidget> Measure(FString Name,float* Data,float Min,float Max,bool bFlownOnly=false)
        {
            const float Scale=TSAVUnits::ToCm(1.);
            return SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Text(Name+TEXT(" (")+TSAVUnits::DistanceUnit()+TEXT(")"))]
                +SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).MinValue(Min/Scale).MaxValue(Max/Scale)
                    .MinFractionalDigits(0).MaxFractionalDigits(3).Value_Lambda([this,Data,Scale,bFlownOnly]{return bFlownOnly&&!Value->bFlown?0.f:*Data/Scale;})
                    .OnValueCommitted_Lambda([this,Data,Scale,Min,Max](float V,ETextCommit::Type)
                    {
                        *Data=FMath::Clamp(V*Scale,Min,Max);
                        Refresh();
                    })];
        }
        TSharedRef<SWidget> Channel(const FString& Name,uint8* Data)
        {
            return SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Text(Name)]
                +SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(0).MaxValue(255).AllowSpin(true)
                    .Value_Lambda([Data]{return int32(*Data);})
                    .OnValueChanged_Lambda([this,Data](int32 V){*Data=uint8(FMath::Clamp(V,0,255));Refresh();})
                    .OnValueCommitted_Lambda([this,Data](int32 V,ETextCommit::Type){*Data=uint8(FMath::Clamp(V,0,255));Refresh();})];
        }
        FTSAVDrapeSpec* Value=nullptr;
        TFunction<void()> Changed;
        TFunction<float()> AutoWidth;
        TSharedPtr<SHorizontalBox> Fields;
        TSharedPtr<SDrapeSketch> Preview;
    };

    class SDrapePanel final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SDrapePanel) {}
            SLATE_ARGUMENT(UTSAVDrapeWidget*, Owner)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            Owner=Args._Owner;
            bEdit=Owner->Editing.IsValid();
            if(bEdit)Data=Owner->Editing->GetSpec();
            if(auto* Old=Owner->Legacy.Get(); !bEdit && Old && Old->GetSettings().Kind==ETSAVEventPiece::Backdrop)
            {
                bReplace=true;
                const auto& S=Old->GetSettings();
                const FVector Scale=Old->GetActorScale3D().GetAbs();
                Data.Width=S.Width*Scale.Y;
                Data.Height=S.Height*Scale.Z;
                Data.Color=S.Accent;
            }
            Position=Owner->Placement;
            if(!bEdit && !bReplace)bByStage=MatchStage();
            if(!bEdit && bReplace)
            {
                Position=Owner->Legacy->GetActorLocation();
                Yaw=Owner->Legacy->GetActorRotation().Yaw;
            }
            auto Content=SNew(SVerticalBox);
            if(bReplace)
                Content->AddSlot().AutoHeight().Padding(0,0,0,10)[Text(TEXT("Replace the legacy backdrop in its current position. To revert, undo the addition and then the removal."),11,Warning)];
            else if(!bEdit && bByStage)
                Content->AddSlot().AutoHeight().Padding(0,0,0,12)
                    [SNew(SHorizontalBox)
                     +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Button(TEXT("Behind the stage"),[this]{bByStage=MatchStage();},[this]{return bByStage;})]
                     +SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("In front of camera"),[this]
                        {if(Owner.IsValid()){bByStage=false;Position=Owner->Placement;Yaw=0;}},[this]{return !bByStage;})]];
            Content->AddSlot().AutoHeight()[FTSAVDrapeUI::Editor(Data,[this]{Status.Reset();})];
            const FLinearColor Backdrop(.004f,.009f,.019f,.94f);
            const TCHAR* ButtonText=bEdit?TEXT("Apply changes"):bReplace?TEXT("Replace backdrop"):TEXT("Add drape");
            ChildSlot[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Backdrop).Padding(10).HAlign(HAlign_Center).VAlign(VAlign_Center)
                [SNew(SBox).WidthOverride(650).HeightOverride(660)
                    [SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(20)
                        [SNew(SVerticalBox)
                        +SVerticalBox::Slot().AutoHeight()[Text(TEXT("Event Production Planner    /    Scenery"),11,Accent,true)]
                        +SVerticalBox::Slot().AutoHeight().Padding(0,5,0,14)[Text(TEXT("Pipe and drape"),21,FLinearColor::White,true)]
                        +SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot().Padding(0,0,8,0)[Content]]
                        +SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)
                            [SNew(SHorizontalBox)
                              +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,14,0)[SNew(STextBlock)
                                .AutoWrapText(true).Font(Font(10)).ColorAndOpacity_Lambda([this]{return Status.IsEmpty()?Muted:Warning;})
                                .Text_Lambda([this]{return FText::FromString(Status.IsEmpty()?
                                    FString(TEXT("Check clearances, hardware, ballast and suspension with the supplier.")):Status);})]
                              +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Button(TEXT("Cancel"),[this]{Close();})]
                              +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(16,10))
                                .ButtonColorAndOpacity(Accent).OnClicked_Lambda([this]{Apply();return FReply::Handled();})
                                [Text(ButtonText,12,Ink,true)]]]
                    ]]]];
        }
    private:
        void Close(){if(Owner.IsValid())Owner->RemoveFromParent();}
        bool MatchStage()
        {
            UWorld* World=Owner.IsValid()?Owner->GetWorld():nullptr;
            FTransform Stage;
            FVector Size;
            if(!World||!FTSAVStagePlan::FindLargest(World,Stage,Size))return false;
            Size*=Stage.GetScale3D().GetAbs();
            Data.Width=FMath::Clamp(float(Size.X),30.f,100000.f);
            Data.FitHeaderMotors();
            double Extra=0;
            for(TActorIterator<ATSAVStage> It(World);It;++It)
                if(It->GetActorLocation().Equals(Stage.GetLocation(),.1))
                    Extra=FMath::Max(Extra,double(FTSAVStagePlan::RearReach(It->GetSpec())*FMath::Abs(It->GetActorScale3D().X)));
            Yaw=Stage.Rotator().Yaw+90;
            const FVector Back=FRotator(0,Yaw,0).Vector();
            Position=Stage.GetLocation()+Back*(Size.Y*.5+Extra+40.);
            for(TActorIterator<ATSAVDrape> It(World);It;++It)
                if(FVector::Dist2D(It->GetActorLocation(),Position)<60.)
                {
                    Position=Owner->Placement;
                    Yaw=0;
                    return false;
                }
            return true;
        }
        void Apply()
        {
            if(!Owner.IsValid() || !Data.Validate(Status))return;
            auto* GI=Owner->GetGameInstance();
            auto* Commands=GI?GI->GetSubsystem<UTSAVCommandSubsystem>():nullptr;
            if(!Commands || !Owner->GetWorld()){Status=TEXT("Reopen the active event.");return;}
            ATSAVDrape* Actor=Owner->Editing.Get();
            if(bEdit || bReplace)
            {
                AActor* Target=bEdit?static_cast<AActor*>(Actor):static_cast<AActor*>(Owner->Legacy.Get());
                if(!::IsValid(Target)){Status=TEXT("The original object has been removed.");return;}
                const auto* Meta=Target->FindComponentByClass<UTSAVSceneObjectComponent>();
                if(!Meta || Meta->bLocked){Status=TEXT("Unlock the selected item before applying changes.");return;}
            }
            if(bEdit)
            {
                const FString Before=Actor->CaptureTSAVState();
                if(!Actor->Configure(Data)){Status=TEXT("Unable to change this drape.");return;}
                Commands->CommitAppliedActorState(Actor,Before,FText::FromString(TEXT("Edit pipe and drape")),&Status);
                if(!Status.IsEmpty())return;
            }
            else
            {
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                Actor=Owner->GetWorld()->SpawnActor<ATSAVDrape>(Position,FRotator(0,Yaw,0),Params);
                if(!Actor || !Actor->Configure(Data))
                {
                    if(Actor)Actor->Destroy();
                    Status=TEXT("Unable to create this drape.");
                    return;
                }
                auto* Old=Owner->Legacy.Get();
                if(bReplace && !Commands->DeleteActor(Old))
                {
                    Actor->Destroy();
                    Status=TEXT("The original backdrop could not be removed.");
                    return;
                }
                if(!Commands->CommitSpawnedActor(Actor,FText::FromString(TEXT("Add pipe and drape"))))
                {
                    Actor->Destroy();
                    if(bReplace)Commands->Undo();
                    Status=TEXT("Unable to add this drape. Check the width and height against the room bounds.");
                    return;
                }
            }
            if(!Owner.IsValid())return;
            auto* Player=Owner->GetOwningLocalPlayer();
            Close();
            if(!bEdit && Player)
                if(auto* Selection=Player->GetSubsystem<UTSAVSelectionSubsystem>())Selection->SelectActor(Actor);
        }

        TWeakObjectPtr<UTSAVDrapeWidget> Owner;
        FTSAVDrapeSpec Data;
        FString Status;
        FVector Position=FVector::ZeroVector;
        double Yaw=0;
        bool bEdit=false,bReplace=false,bByStage=false;
    };
}

TSharedRef<SWidget> FTSAVDrapeUI::Editor(FTSAVDrapeSpec& Spec,TFunction<void()> OnChange,TFunction<float()> AutoWidth)
{
    return SNew(TSAVDrapeControls::SDrapeControls).Model(&Spec).Notify(MoveTemp(OnChange)).Automatic(MoveTemp(AutoWidth));
}

TSharedRef<SWidget> UTSAVDrapeWidget::RebuildWidget()
{
    return SNew(TSAVDrapeControls::SDrapePanel).Owner(this);
}
