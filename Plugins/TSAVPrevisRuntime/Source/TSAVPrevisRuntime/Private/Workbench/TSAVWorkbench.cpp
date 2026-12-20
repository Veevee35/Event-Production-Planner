// Copyright TSAV. All Rights Reserved.
#include "Workbench/TSAVWorkbench.h"
#include "Core/TSAVUnits.h"

#include "Blueprint/UserWidget.h"
#include "Components/SizeBox.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVLightConsoleWidget.h"
#include "UI/TSAVLightingShowWidget.h"
#include "UI/TSAVSwitcherWidget.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVCableWidget.h"
#include "Cable/TSAVCableSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#if !UE_BUILD_SHIPPING
#include "ImageCore.h"
#include "ImageUtils.h"
#endif

namespace TSAVDesk
{
    using Action=ETSAVMenuAction;
    using FTarget=TWeakObjectPtr<AActor>;
    enum class EPage { Quick, Object, Tool };
    // A normal Slate button keeps keyboard activation, focus and mouse capture.
    // Only commit a tear-off after release beyond the strip, including off-window.
    class STearTab final : public SButton
    {
    public:
        TWeakPtr<SWidget> Strip;
        TFunction<void(FVector2D)> OnTear;
        bool Outside(FVector2D Point) const
        {
            auto Bar=Strip.Pin();
            if(!Bar)return false;
            const auto& G=Bar->GetCachedGeometry();
            const FVector2D P=G.AbsoluteToLocal(Point), Size=G.GetLocalSize();
            return P.Y < -10 || P.Y > Size.Y+10 || P.X < -10 || P.X > Size.X+10;
        }
        virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& Event) override
        {
            if(HasMouseCapture() && IsPressed())
            {
                SetCursor(Outside(Event.GetScreenSpacePosition())?EMouseCursor::GrabHandClosed:EMouseCursor::Default);
                return FReply::Handled();
            }
            return SButton::OnMouseMove(G,Event);
        }
        virtual FReply OnKeyDown(const FGeometry& G,const FKeyEvent& Event) override
        {
            if(HasMouseCapture() && Event.GetKey()==EKeys::Escape)
            {
                Release();
                return FReply::Handled().ReleaseMouseCapture();
            }
            return SButton::OnKeyDown(G,Event);
        }
        virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override
        {
            SetCursor(EMouseCursor::Default);
            SButton::OnMouseCaptureLost(Event);
        }
        virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& Event) override
        {
            if(HasMouseCapture() && IsPressed() && Event.GetEffectingButton()==EKeys::LeftMouseButton &&
                Outside(Event.GetScreenSpacePosition()) && OnTear)
            {
                Release();
                OnTear(Event.GetScreenSpacePosition());
                return FReply::Handled().ReleaseMouseCapture();
            }
            return SButton::OnMouseButtonUp(G,Event);
        }
    };

    struct FToolTab
    {
        TWeakObjectPtr<UWidget> Tool;
        TStrongObjectPtr<USizeBox> Host;
        TSharedPtr<SWidget> Content;
        FString Title;
        bool Reuse(UWidget* Other) const
        {
            if(!Tool.IsValid() || !Other)return false;
            if(Tool.Get()==Other)return true;
            if(Other->GetClass()!=Tool->GetClass())return false;
            if(auto* Switch=Cast<UTSAVSwitcherWidget>(Other))
                return Switch->Router==CastChecked<UTSAVSwitcherWidget>(Tool.Get())->Router;
            return Other->IsA<UTSAVLightConsoleWidget>() || Other->IsA<UTSAVLightingShowWidget>() || Other->IsA<UTSAVCableWidget>();
        }
        bool Open() const
        {
            if(!Tool.IsValid() || (Host.IsValid() && Tool->GetParent()!=Host.Get()))return false;
            auto* Light=Cast<UTSAVLightPanel>(Tool.Get());
            return !Light || Light->IsOpen();
        }
        void Release()
        {
            if(auto* Light=Cast<UTSAVLightPanel>(Tool.Get()))Light->Dismiss();
            if(auto* Console=Cast<UTSAVLightConsoleWidget>(Tool.Get()))Console->CancelAim();
            if(Host.IsValid())Host->ClearChildren();
            Content.Reset();Host.Reset();Tool.Reset();
        }
        TSharedRef<SWidget> Frame() const
        {
            const bool Large=Title.Contains(TEXT("LED")) || Title.Contains(TEXT("console"));
            const bool Projected=Tool.IsValid() && Tool->IsA<UTSAVCableWidget>();
            if(Projected||Large||!Host.IsValid())
            {
                const float Width=Large?1190.f:Projected?890.f:830.f;
                const float Height=Large?780.f:730.f;
                return SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
                    [SNew(SBox).WidthOverride(Width).HeightOverride(Height)[Content.ToSharedRef()]];
            }
            return SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                [SNew(SBox).MinDesiredWidth(545).MinDesiredHeight(570)[Content.ToSharedRef()]];
        }
    };
    struct FPopout
    {
        FTarget Target;
        TSharedPtr<FToolTab> Panel;
        TWeakPtr<SWindow> Window;
        TSharedPtr<SBox> Body;
        void Destroy()
        {
            if(auto W=Window.Pin(); W && FSlateApplication::IsInitialized())
            {
                W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
                W->SetContent(SNullWidget::NullWidget);
                W->RequestDestroyWindow();
            }
            Body.Reset();
        }
    };
    static const FLinearColor Ink(.013f,.024f,.041f), Card(.033f,.058f,.086f),
        Edge(.075f,.119f,.16f), Text(.91f,.95f,1.f), Muted(.57f,.70f,.8f),
        Mint(.13f,.84f,.68f), WarningColor(1.f,.57f,.35f);
    static const FSlateBrush* Solid(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
    static FSlateFontInfo Font(int32 Size=11,bool Bold=false){return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);}
    static TSharedRef<STextBlock> Label(const FString& Caption,int32 Size=11,FLinearColor Color=Text,bool Bold=false)
    {
        return SNew(STextBlock).Text(FText::FromString(Caption)).Font(Font(Size,Bold)).ColorAndOpacity(Color);
    }
    static TSharedRef<SButton> Button(const FString& Title,TFunction<void()> Callback,bool Active=false)
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Active?Mint:Edge)
            .HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(FMargin(11,7))
            .OnClicked_Lambda([Callback=MoveTemp(Callback)]{Callback();return FReply::Handled();})
            [Label(Title,10,Active?Ink:Text,true)];
    }
    static UTSAVSceneObjectComponent* Meta(AActor* Actor)
    {
        return IsValid(Actor)?Actor->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
    }
    static FString NameOf(AActor* Actor)
    {
        auto* M=Meta(Actor);
        return M&&!M->DisplayName.IsEmpty()?M->DisplayName.ToString():GetNameSafe(Actor);
    }
    static FString Number(AActor* Actor,int32 Group,int32 Axis)
    {
        if(!IsValid(Actor))return {};
        const FTransform T=Actor->GetActorTransform();
        FRotator R=T.Rotator();
        double N=Group==0?TSAVUnits::ToDisplay(T.GetLocation()[Axis]):Group==2?T.GetScale3D()[Axis]:Axis==0?R.Pitch:Axis==1?R.Yaw:R.Roll;
        return FString::SanitizeFloat(FMath::RoundToDouble(N*1000.)/1000.,0);
    }
    static bool Allowed()
    {
        return FSlateApplication::IsInitialized() && FApp::CanEverRender() &&
            (!FApp::IsUnattended() || FParse::Param(FCommandLine::Get(),TEXT("TSAVWorkbenchQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVBoxQA")));
    }
    static FString ToolName(UUserWidget* Widget)
    {
        const FString Class=GetNameSafe(Widget->GetClass());
        if(Class.Contains(TEXT("Stage")))return TEXT("Stage decks");
        if(Class.Contains(TEXT("LEDWall")))return TEXT("LED wall");
        if(Class.Contains(TEXT("F34")))return TEXT("Truss & motors");
        if(Class.Contains(TEXT("Drape")))return TEXT("Pipe & drape");
        if(Class.Contains(TEXT("FOH")))return TEXT("FOH platform");
        if(Class.Contains(TEXT("Switcher")))return TEXT("Video switcher");
        if(Class.Contains(TEXT("Equipment")))return TEXT("Equipment setup");
        if(Class.Contains(TEXT("LightPanel")))return TEXT("Light options");
        if(Class.Contains(TEXT("LightConsole")))return TEXT("Light console");
        if(Class.Contains(TEXT("LightingShow")))return TEXT("Show console");
        if(Class.Contains(TEXT("Cable")))return TEXT("Cable paths");
        if(Class.Contains(TEXT("Model")))return TEXT("Import model");
        FString Name=Class;
        Name.RemoveFromStart(TEXT("TSAV"));
        Name.RemoveFromEnd(TEXT("Widget"));
        return FName::NameToDisplayString(Name,false);
    }
}

struct FTSAVWorkbenchImpl final : TSharedFromThis<FTSAVWorkbenchImpl>
{
    using FTarget=TSAVDesk::FTarget;
    using EPage=TSAVDesk::EPage;
    using FPanel=TSharedPtr<TSAVDesk::FToolTab>;
    using FFloat=TSharedPtr<TSAVDesk::FPopout>;
    using Action=TSAVDesk::Action;
    TWeakObjectPtr<APlayerController> Player;
    TFunction<void(Action)> Execute;
    TWeakPtr<SWindow> Window;
    TSharedPtr<SScrollBox> Strip;
#if !UE_BUILD_SHIPPING
    TWeakPtr<TSAVDesk::STearTab> SelectedHandle;
#endif
    TSharedPtr<SBox> Body;
    TWeakObjectPtr<UWidget> Details;
    TArray<FTarget> Tabs;
    FTarget Current;
    FPanel ActiveTool;
    TArray<FPanel> Docked;
    TArray<FFloat> Detached;
    EPage Page=EPage::Quick;
    FString Feedback;
    FGuid Session;
    FTSTicker::FDelegateHandle Ticker;
    bool bHidden=false;

    ~FTSAVWorkbenchImpl()
    {
        if(Ticker.IsValid())FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
        if(auto W=Window.Pin(); W && FSlateApplication::IsInitialized())
        {
            W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
            W->SetContent(SNullWidget::NullWidget);
            W->RequestDestroyWindow();
        }
        ReleaseAll();
    }
    UTSAVSelectionSubsystem* Selection() const
    {
        ULocalPlayer* Local=Player.IsValid()?Player->GetLocalPlayer():nullptr;
        return Local ? Local->GetSubsystem<UTSAVSelectionSubsystem>() : nullptr;
    }
    template<class T> T* Service() const
    {
        auto* Game=Player.IsValid()?Player->GetGameInstance():nullptr;
        return Game ? Game->GetSubsystem<T>() : nullptr;
    }
    bool Ensure(bool Bring=true)
    {
        using namespace TSAVDesk;
        if(!Allowed() || !Player.IsValid())return false;
        if(auto Existing=Window.Pin())
        {
            if(bHidden)Existing->ShowWindow();
            if(Existing->IsWindowMinimized())Existing->Restore();
            if(Bring||bHidden)Existing->BringToFront(true);
            bHidden=false;
            return true;
        }
        auto W=SNew(SWindow).Title(FText::FromString(TEXT("Inspector & tools    |    Event Production Planner")))
            .SizingRule(ESizingRule::UserSized).MinWidth(610).MinHeight(445)
            .SupportsMaximize(true).SupportsMinimize(true).UseOSWindowBorder(true)
            .ClientSize(FVector2D(1080,825)).AutoCenter(EAutoCenter::PreferredWorkArea).FocusWhenFirstShown(false);
        Window=W;
        auto Weak=AsWeak();
        W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([Weak](const TSharedRef<SWindow>& Win){
            Win->HideWindow();
            if(auto Self=Weak.Pin())
            {
                Self->StopPicking();
                Self->bHidden=true;
                if(Self->ActiveTool)if(auto* Light=Cast<UTSAVLightPanel>(Self->ActiveTool->Tool.Get()))Light->Dismiss();
            }
        }));
        W->SetContent(
            SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(0)
            [SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight()
                [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(FMargin(12,8))
                    [SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)
                            [Button(TEXT("+ Quick tools"),[Weak]{if(auto Self=Weak.Pin())Self->Quick();},true)]
                        +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [SAssignNew(Strip,SScrollBox).Orientation(Orient_Horizontal).ScrollBarThickness(FVector2f(7,7))]
                        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8,0,0,0)
                            [Button(TEXT("Planner"),[Weak]{if(auto Self=Weak.Pin())Self->Run(Action::ShowPlanner);})]
                    ]
                ]
                +SVerticalBox::Slot().FillHeight(1)
                    [SAssignNew(Body,SBox)]
            ]);
        bHidden=false;
        if(auto* Doc=Service<UTSAVProjectSubsystem>())Session=Doc->PlanSession;
        Ticker=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(AsShared(),&FTSAVWorkbenchImpl::Tick),.10f);
        FSlateApplication::Get().AddWindow(W,true);
        return true;
    }

    void Run(Action A)
    {
        if(Player.IsValid() && Execute)Execute(A);
    }

    void StopPicking()
    {
        if(auto* Light=Cast<UTSAVLightPanel>(Details.Get()); Light && Light->IsTargeting())Light->CancelAim();
        if(ActiveTool)
            if(auto* Console=Cast<UTSAVLightConsoleWidget>(ActiveTool->Tool.Get()))Console->CancelAim();
        if(ActiveTool && Cast<UTSAVCableWidget>(ActiveTool->Tool.Get()))
            if(auto* Cables=Service<UTSAVCableSubsystem>(); Cables && Cables->IsRouting()) Cables->Cancel();
    }
    bool Floating(FTarget Target) const
    {
        return Target.IsValid() && Detached.ContainsByPredicate([Target](const FFloat& F){return F->Target==Target;});
    }
    EPage Fallback() const {return Current.IsValid() && !Floating(Current)?EPage::Object:EPage::Quick;}
    bool HasTool(const UWidget* Widget) const
    {
        auto Match=[Widget](const FPanel& P){return P && P->Open() && (!Widget || Widget==P->Tool.Get());};
        return Docked.ContainsByPredicate(Match) ||
            Detached.ContainsByPredicate([&](const FFloat& F){return Match(F->Panel);});
    }
    void ReleaseAll()
    {
        StopPicking();
        if(Body)Body->SetContent(SNullWidget::NullWidget);
        for(auto& F:Detached)
        {
            F->Destroy();
            if(F->Panel)F->Panel->Release();
        }
        Detached.Reset();
        for(auto& P:Docked)P->Release();
        Docked.Reset();ActiveTool.Reset();
    }
    void Reset()
    {
        ReleaseAll();
        Tabs.Reset();Current.Reset();Page=EPage::Quick;
        if(Body)Rebuild();
    }
    void Close(FPanel Panel)
    {
        if(!Panel || !Docked.RemoveSingle(Panel))return;
        if(ActiveTool==Panel)
        {
            StopPicking();
            if(Page==EPage::Tool)
            {
                Body->SetContent(SNullWidget::NullWidget);
                Page=Fallback();
            }
            ActiveTool.Reset();
        }
        Panel->Release();
        Rebuild();
    }
    void CloseWidget(const UWidget* Widget)
    {
        for(auto F:Detached)if(F->Panel && F->Panel->Tool.Get()==Widget)
        {
            Dismiss(F,false);return;
        }
        for(auto P:Docked)if(P->Tool.Get()==Widget){Close(P);return;}
    }
    bool Tick(float)
    {
        if(auto* Doc=Service<UTSAVProjectSubsystem>(); Doc && Session!=Doc->PlanSession)
        {
            Session=Doc->PlanSession;
            Reset();
            return true;
        }
        for(int32 I=Detached.Num()-1; I>=0; --I)
        {
            const auto F=Detached[I];
            if(!F->Window.IsValid() || (F->Panel ? !F->Panel->Open() :
                !F->Target.IsValid() || F->Target->IsActorBeingDestroyed()))Dismiss(F,false);
        }
        for(int32 I=Docked.Num()-1; I>=0; --I)if(!Docked[I]->Open())Close(Docked[I]);
        if(Tabs.RemoveAll([](const FTarget& Tab){return !Tab.IsValid() || Tab->IsActorBeingDestroyed();}))
        {
            if(Page==EPage::Object && !Current.IsValid())Page=EPage::Quick;
            Rebuild();
        }
        return true;
    }
    void Inspect(AActor* Actor)
    {
        if(!IsValid(Actor))
        {
            Current.Reset();
            if(Page==EPage::Object)Page=EPage::Quick;
            Rebuild();
            return;
        }
        // Once the inspector is open, keep mouse capture and keyboard shortcuts
        // with the room when the operator clicks through a series of items.
        if(!Ensure(false))return;
        StopPicking();
        if(auto* Sel=Selection())for(AActor* A:Sel->GetSelectedActors())if(IsValid(A))Tabs.AddUnique(FTarget(A));
        Tabs.AddUnique(FTarget(Actor));

        Current=Actor;
        if(ActiveTool && Cast<UTSAVLightPanel>(ActiveTool->Tool.Get()))Close(ActiveTool);
        // The live light console follows picks in the room without disappearing.
        if(Page!=EPage::Tool || !ActiveTool || !Cast<UTSAVLightConsoleWidget>(ActiveTool->Tool.Get()))Page=Fallback();
        Rebuild();
    }
    void Quick()
    {
        if(!Ensure())return;
        StopPicking();
        if(ActiveTool && Cast<UTSAVLightPanel>(ActiveTool->Tool.Get()))Close(ActiveTool);
        Page=EPage::Quick;Rebuild();
    }
    bool Activate(AActor* Actor)
    {
        auto* Sel=Selection();
        if(!IsValid(Actor) || !Sel || !Tabs.Contains(Actor))return false;
        if(Page==EPage::Tool)StopPicking();
        Page=EPage::Object;
        if(!Sel->ActivateTab(Actor))return false;
        if(Current.Get()!=Sel->GetPrimarySelection())Inspect(Sel->GetPrimarySelection());
        else Rebuild();
        return true;
    }
    void Drop(AActor* Actor)
    {
        const int32 Index=Tabs.IndexOfByKey(Actor);
        if(Index==INDEX_NONE)return;
        const bool Active=Current.Get()==Actor;
        Tabs.RemoveAt(Index);
        if(auto* Sel=Selection(); Sel && Sel->NumSelected()>1 && Sel->IsSelected(Actor))
        {
            // A closed tab should not continue receiving group edits invisibly.
            auto Remaining=Sel->GetSelectedActors();
            Remaining.Remove(Actor);
            Sel->ReplaceSelection(Remaining);
            return;
        }
        if(Active)
        {
            StopPicking();
            Current.Reset();
            if(Page==EPage::Object && !Tabs.IsEmpty() && Activate(Tabs[FMath::Min(Index,Tabs.Num()-1)].Get()))return;
            if(Page==EPage::Object)Page=EPage::Quick;
        }
        Rebuild();
    }
    bool Show(UWidget* Widget,const FString& Caption,bool Wrap)
    {
        if(!IsValid(Widget)||!Ensure(!Widget->IsA<UTSAVLightPanel>()))return false;
        for(auto F:Detached)
        {
            if(!F->Panel || !F->Panel->Open())continue;
            if(F->Panel->Reuse(Widget))
            {
                if(auto W=F->Window.Pin())
                {
                    if(W->IsWindowMinimized())W->Restore();
                    W->BringToFront(true);
                    return true;
                }
            }
        }
        StopPicking();
        for(auto P:Docked)
        {
            if(P->Tool.Get()!=Widget && P->Title!=Caption)continue;
            if(P->Open() && P->Reuse(Widget))
            {
                ActiveTool=P;Page=EPage::Tool;Rebuild();return true;
            }
            Close(P);break;
        }
        ActiveTool=MakeShared<TSAVDesk::FToolTab>();
        ActiveTool->Tool=Widget;ActiveTool->Title=Caption;
        if(Wrap)
        {
            // Keep the same UMG parent alive as its Slate frame changes windows.
            ActiveTool->Host.Reset(NewObject<USizeBox>());
            ActiveTool->Host->SetContent(Widget);
            ActiveTool->Content=ActiveTool->Host->TakeWidget();
        }
        else ActiveTool->Content=Widget->TakeWidget();
        Docked.Add(ActiveTool);
        Page=EPage::Tool;Rebuild();
        return true;
    }
    void RebuildStrip();
    void Detach(FTarget Target,FPanel Panel,FVector2D Position);
    void Dismiss(FFloat F,bool Dock);
    TSharedRef<SWidget> ObjectFrame(FTarget Target);
    void Rebuild();
    TSharedRef<SWidget> Home();
    TSharedRef<SWidget> Inspector(AActor* Actor);
    TSharedRef<SWidget> Entry(FTarget Target,int32 Group,int32 Axis,const FString& Label);
    void Commit(FTarget Target,int32 Group,int32 Axis,const FText& Input);
};

void FTSAVWorkbenchImpl::RebuildStrip()
{
    using namespace TSAVDesk;
    if(!Strip)return;
    Strip->ClearChildren();
#if !UE_BUILD_SHIPPING
    SelectedHandle.Reset();
#endif
    auto Weak=AsWeak();
    TSharedPtr<SWidget> Destination;
    auto Add=[&](TAttribute<FText> TextAttribute, bool Highlight,bool InGroup,TFunction<void()> Select,TFunction<void()> Remove,
        TFunction<void(FVector2D)> Tear)
    {
        TSharedPtr<STearTab> Handle;
        auto Tab=SNew(SBorder).Padding(1).BorderImage(Solid()).BorderBackgroundColor(Highlight?Mint:InGroup?FLinearColor(.10f,.44f,.42f):Ink)
        [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth()
            [SAssignNew(Handle,STearTab).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Highlight?Edge:Card)
                .ContentPadding(FMargin(11,7)).ToolTipText_Lambda([TextAttribute]{return FText::FromString(
                    TextAttribute.Get().ToString()+TEXT("\nDrag away from the tab bar to open in a new window."));})
                .OnClicked_Lambda([Select=MoveTemp(Select)]{Select();return FReply::Handled();})
                [SNew(SBox).MaxDesiredWidth(185)
                    [SNew(STextBlock).Text(TextAttribute).ColorAndOpacity(Highlight||InGroup?Mint:Text)
                        .OverflowPolicy(ETextOverflowPolicy::Ellipsis).Font(Font(10,true))]]]
            +SHorizontalBox::Slot().AutoWidth()
            [SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Highlight?Edge:Card)
                .ContentPadding(FMargin(7,5)).VAlign(VAlign_Center).ToolTipText(FText::FromString(TEXT("Close tab")))
                .OnClicked_Lambda([Remove=MoveTemp(Remove)]{Remove();return FReply::Handled();})
                [Label(TEXT("\u00d7"),11,Muted)]]
        ];
        Handle->Strip=Strip;
        Handle->OnTear=MoveTemp(Tear);
#if !UE_BUILD_SHIPPING
        if(Highlight)SelectedHandle=Handle;
#endif
        Strip->AddSlot().Padding(0,0,4,0)[Tab];
        if(Highlight)Destination=Tab;
    };
    const auto* Sel=Selection();
    for(auto Target:Tabs)
    {
        if(!Target.IsValid() || Floating(Target))continue;
        Add(TAttribute<FText>::CreateLambda([Target]{return FText::FromString(NameOf(Target.Get()));}),
            Page==EPage::Object && Target==Current,Sel && Sel->IsSelected(Target.Get()),
            [Weak,Target]{if(auto Self=Weak.Pin())Self->Activate(Target.Get());},
            [Weak,Target]{if(auto Self=Weak.Pin())Self->Drop(Target.Get());},
            [Weak,Target](FVector2D Point){if(auto Self=Weak.Pin())Self->Detach(Target,nullptr,Point);});
    }
    for(auto P:Docked)if(P->Open())
        Add(FText::FromString(P->Title),Page==EPage::Tool && P==ActiveTool,false,
            [Weak,P]{if(auto Self=Weak.Pin()){if(Self->Page!=EPage::Tool || Self->ActiveTool!=P)Self->StopPicking();
                Self->ActiveTool=P;Self->Page=EPage::Tool;Self->Rebuild();}},
            [Weak,P]{if(auto Self=Weak.Pin())Self->Close(P);},
            [Weak,P](FVector2D Point){if(auto Self=Weak.Pin())Self->Detach({},P,Point);});
    if(!Strip->GetChildren()->Num())
        Strip->AddSlot().VAlign(VAlign_Center).Padding(FMargin(12,0))[Label(TEXT("Pick an object in the room to open a tab."),10,Muted)];
    if(Destination)Strip->ScrollDescendantIntoView(Destination,false);
}

void FTSAVWorkbenchImpl::Detach(FTarget Target,FPanel Panel,FVector2D Position)
{
    using namespace TSAVDesk;
    if(Panel ? !Panel->Open() || !Docked.RemoveSingle(Panel) : !Target.IsValid() || Floating(Target) || !Tabs.Contains(Target))return;
    if(Panel && Panel==ActiveTool)
    {
        ActiveTool.Reset();
        if(Page==EPage::Tool)Page=Fallback();
    }
    auto F=MakeShared<FPopout>();
    F->Panel=Panel;F->Target=Target;
    Detached.Add(F);
    auto Weak=AsWeak();
    TWeakPtr<FPopout> Item=F;
    auto Return=[Weak,Item]{
        if(auto Self=Weak.Pin())if(auto Tab=Item.Pin())Self->Dismiss(Tab,true);
    };
    const auto Area=FSlateApplication::Get().GetWorkArea(FSlateRect(Position.X,Position.Y,Position.X+1,Position.Y+1));
    const double Width=FMath::Clamp<double>(Area.Right-Area.Left-36,600,Panel?1210:1040);
    const double Height=FMath::Clamp<double>(Area.Bottom-Area.Top-76,440,Panel?840:760);
    // Absolute screen coordinates can be negative on a left-hand monitor.
    const FVector2D Origin(FMath::Max<double>(Area.Left+6,FMath::Min<double>(Position.X-125,Area.Right-Width-20)),
        FMath::Max<double>(Area.Top+6,FMath::Min<double>(Position.Y-24,Area.Bottom-Height-50)));
    auto Caption=[Target,Panel]{return FText::FromString(Panel?Panel->Title:NameOf(Target.Get()));};
    auto W=SNew(SWindow).Title_Lambda(Caption)
        .SizingRule(ESizingRule::UserSized).MinWidth(520).MinHeight(380)
        .SupportsMaximize(true).SupportsMinimize(true).UseOSWindowBorder(true)
        .AutoCenter(EAutoCenter::None).ScreenPosition(Origin).ClientSize(FVector2D(Width,Height))
        .AdjustInitialSizeAndPositionForDPIScale(false);
    F->Window=W;
    W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda(
        [Return](const TSharedRef<SWindow>&){Return();}));
    W->SetContent(SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(0)
        [SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()
            [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(FMargin(12,7))
                [SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [SNew(STextBlock).Text_Lambda(Caption).Font(Font(12,true)).ColorAndOpacity(Mint)
                        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
                    +SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Return to tabs"),Return)]
                ]]
            +SVerticalBox::Slot().FillHeight(1)[SAssignNew(F->Body,SBox)]
        ]);
    Rebuild();
    if(Panel)F->Body->SetContent(Panel->Frame());
    FSlateApplication::Get().AddWindow(W,true);
    if(Target.IsValid() && Target!=Current)Activate(Target.Get());
}

void FTSAVWorkbenchImpl::Dismiss(FFloat F,bool Dock)
{
    if(!F || !Detached.RemoveSingle(F))return;
    F->Destroy();
    if(Dock && Ensure())
    {
        if(F->Panel && F->Panel->Open())
        {
            StopPicking();
            ActiveTool=F->Panel;
            Docked.Add(ActiveTool);
            Page=EPage::Tool;
        }
        else if(F->Target.IsValid() && Activate(F->Target.Get()))return;
    }
    else if(F->Panel)F->Panel->Release();
    Rebuild();
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::ObjectFrame(FTarget Target)
{
    using namespace TSAVDesk;
    // Only the primary selection may own the shared equipment controls. Never
    // allow actions from a pinned inspector to mutate a different selection.
    if(Target.IsValid() && Target!=Current)
    {
        const auto Weak=AsWeak();
        return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
            [SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight().Padding(0,8)
                    [SNew(STextBlock).Text_Lambda([Target]{return FText::FromString(NameOf(Target.Get()));})
                        .Font(Font(18,true)).ColorAndOpacity(Text)]
                +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,20)
                    [SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Muted).Text_Lambda([Target]{
                        return FText::FromString(FString::Printf(TEXT("X   %s      Y   %s      Z   %s   %s"),
                            *Number(Target.Get(),0,0),*Number(Target.Get(),0,1),*Number(Target.Get(),0,2),TSAVUnits::DistanceUnit()));
                    })]
                +SVerticalBox::Slot().AutoHeight()
                    [Button(TEXT("Select in room to edit"),[Weak,Target]{if(auto Self=Weak.Pin())Self->Activate(Target.Get());},true)]
            ];
    }
    return SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
        [SNew(SBox).MinDesiredWidth(985).MaxDesiredWidth(1100).MinDesiredHeight(665).MaxDesiredHeight(720)
            [Target.IsValid()?Inspector(Target.Get()):Home()]];
}

void FTSAVWorkbenchImpl::Rebuild()
{
    if(!Body)return;
    Feedback.Reset();
    if(Page==EPage::Tool && !ActiveTool)Page=Fallback();
    if(Page==EPage::Object)Page=Fallback();
    RebuildStrip();
    Body->SetContent(SNullWidget::NullWidget);
    for(auto& F:Detached)if(!F->Panel)F->Body->SetContent(SNullWidget::NullWidget);
    for(auto& F:Detached)if(F->Target.IsValid())F->Body->SetContent(ObjectFrame(F->Target));
    if(Page==EPage::Tool)Body->SetContent(ActiveTool->Frame());
    else Body->SetContent(ObjectFrame(Page==EPage::Object?Current:FTarget{}));
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::Home()
{
    using namespace TSAVDesk;
    const auto Weak=AsWeak();
    auto Root=SNew(SVerticalBox);
    Root->AddSlot().AutoHeight()[Label(TEXT("PRODUCTION   /   QUICK TOOLS"),10,Mint,true)];
    Root->AddSlot().AutoHeight().Padding(0,7,0,5)[Label(TEXT("Build and revise the show"),20,Text,true)];
    Root->AddSlot().AutoHeight().Padding(0,0,0,20)[Label(TEXT("Choose a tool here or select objects in the 3D room. Shift or Ctrl adds to the selection."),11,Muted)];
    struct FItem { const TCHAR* Title; Action Code; };
    auto Group=[Weak](const TCHAR* Header,std::initializer_list<FItem> Items)->TSharedRef<SWidget>
    {
        auto List=SNew(SVerticalBox);
        List->AddSlot().AutoHeight().Padding(2,0,0,9)[Label(Header,12,Text,true)];
        for(auto Item:Items)
            List->AddSlot().AutoHeight().Padding(0,2)[Button(Item.Title,[Weak,A=Item.Code]{if(auto Self=Weak.Pin())Self->Run(A);})];
        return SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(16)[List];
    };
    auto Row=[Root](TSharedRef<SWidget> A,TSharedRef<SWidget> B,TSharedRef<SWidget> C){
        Root->AddSlot().AutoHeight().Padding(0,0,0,12)
        [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[A]
            +SHorizontalBox::Slot().FillWidth(1).Padding(4,0,4,0)[B]
            +SHorizontalBox::Slot().FillWidth(1).Padding(8,0,0,0)[C]];
    };
    Row(Group(TEXT("Stage & venue"),{
            {TEXT("Stage decks and stairs"),Action::AddStageDeck},{TEXT("Pipe and drape"),Action::AddDrape},
            {TEXT("Import a room"),Action::ImportRoom},{TEXT("Import a stage asset"),Action::ImportStage}}),
        Group(TEXT("Truss & lighting"),{
            {TEXT("F34 truss and motors"),Action::AddTrussSegment},{TEXT("Choose a light"),Action::AddDMXFixture},
            {TEXT("Light console"),Action::OpenLightConsole},{TEXT("Light show and scenes"),Action::OpenLightingShow},
            {TEXT("Export patch CSV"),Action::ExportLightPatch}}),
        Group(TEXT("Video"),{
            {TEXT("Video switcher  /  Inputs"),Action::SelectSwitcher},{TEXT("Camera"),Action::AddCamera},
            {TEXT("LED wall"),Action::AddLEDWall},{TEXT("Screen and projector"),Action::ProjectionTool}}));
    Row(Group(TEXT("Audio & control"),{
            {TEXT("Speakers and amplifiers"),Action::AudioTool},{TEXT("PA coverage and splay"),Action::CoveragePlan},{TEXT("PA load estimates"),Action::LoadPlan},{TEXT("FOH stage"),Action::AddFOH},
            {TEXT("DMX connections"),Action::OpenDMXConnections}}),
        Group(TEXT("Connect equipment"),{
            {TEXT("Cable paths in 3D"),Action::CableTool},{TEXT("Power and circuits"),Action::PowerPlan},{TEXT("Top-down cable map"),Action::CableMap},
            {TEXT("Check truss loads"),Action::RigPlan}}),
        Group(TEXT("Production"),{
            {TEXT("Scenery and props"),Action::OpenSceneBuilder},{TEXT("Equipment inventory"),Action::StockPlan},{TEXT("Add video surface"),Action::AddVideoSurface},
            {TEXT("Open Show planner"),Action::ShowPlanner}}));
    return SNew(SScrollBox)+SScrollBox::Slot().Padding(24)[Root];
}

void FTSAVWorkbenchImpl::Commit(FTarget Target,int32 Group,int32 Axis,const FText& Input)
{
    using namespace TSAVDesk;
    auto* Actor=Target.Get();
    auto* M=Meta(Actor);
    auto* Commands=Service<UTSAVCommandSubsystem>();
    auto* Sel=Selection();
    if(!M||!Commands||!Sel||M->bLocked||Sel->GetPrimarySelection()!=Actor)return;
    FString String=Input.ToString().TrimStartAndEnd();
    Feedback.Reset();
    if(Group<0)
    {
        if(String.IsEmpty()){Feedback=TEXT("Enter a name to identify this object.");return;}
        if(String!=NameOf(Actor))Commands->SetDisplayName(Actor,FText::FromString(String.Left(150)));
        return;
    }
    if(String==Number(Actor,Group,Axis))return;
    double N=0;
    if(!String.IsNumeric() || !LexTryParseString(N,*String) || !FMath::IsFinite(N) ||
        FMath::Abs(N)>1.e7 || (Group==2 && (N<.01||N>10000)))
    {
        Feedback=TEXT("Enter a valid number. Scale ranges from 0.01 to 10,000.");
        return;
    }
    auto Transform=Actor->GetActorTransform();
    if(Group==0)
    {
        auto V=Transform.GetLocation();V[Axis]=TSAVUnits::ToCm(N);Transform.SetLocation(V);
    }
    else if(Group==1)
    {
        auto R=Transform.Rotator();
        if(Axis==0)R.Pitch=N;
        else if(Axis==1)R.Yaw=N;
        else R.Roll=N;
        Transform.SetRotation(R.Quaternion());
    }
    else
    {
        auto V=Transform.GetScale3D();V[Axis]=N;Transform.SetScale3D(V);
    }
    if(!Commands->SetSelectionTransform(Actor,Transform,FText::FromString(TEXT("Edit placement"))))
        Feedback=TEXT("Could not apply the change. Check object locks and the room bounds.");
    else if(!Actor->GetActorTransform().Equals(Transform))
        Feedback=TEXT("Placement adjusted to stay inside the selected room surfaces.");
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::Entry(FTarget Target,int32 Group,int32 Axis,const FString& TitleText)
{
    using namespace TSAVDesk;
    const auto Weak=AsWeak();
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Label(TitleText,10,Muted)]
        +SVerticalBox::Slot().AutoHeight()
        [SNew(SEditableTextBox).Font(Font(11)).Padding(FMargin(9,7))
            .IsEnabled_Lambda([Target]{auto* M=Meta(Target.Get());return M&&!M->bLocked;})
            .Text_Lambda([Target,Group,Axis]{return FText::FromString(Group<0?NameOf(Target.Get()):Number(Target.Get(),Group,Axis));})
            .SelectAllTextWhenFocused(true).SelectAllTextOnCommit(true)
            .OnTextCommitted_Lambda([Weak,Target,Group,Axis](const FText& Input,ETextCommit::Type Method){
                if(Method!=ETextCommit::OnCleared)if(auto Self=Weak.Pin())Self->Commit(Target,Group,Axis,Input);
            })];
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::Inspector(AActor* Actor)
{
    using namespace TSAVDesk;
    auto Weak=AsWeak();
    const FTarget Target=Actor;
    auto Left=SNew(SVerticalBox);
    const auto* Sel=Selection();
    const int32 Count=Sel?Sel->NumSelected():0;
    Left->AddSlot().AutoHeight()[Label(Count>1?FString::Printf(TEXT("EDIT GROUP    /    %d SELECTED"),Count):TEXT("OBJECT    /    PLACEMENT"),10,Mint,true)];
    Left->AddSlot().AutoHeight().Padding(0,12,0,9)[Entry(Target,-1,0,Count>1?TEXT("Primary object name"):TEXT("Object name"))];
    auto Line=[Left](TSharedRef<SWidget> A,TSharedRef<SWidget> B,TSharedRef<SWidget> C)
    {
        Left->AddSlot().AutoHeight().Padding(0,0,0,12)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[A]
            +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[B]
            +SHorizontalBox::Slot().FillWidth(1)[C]];
    };
    auto Cmd=[Weak](const TCHAR* Caption,Action A){return Button(Caption,[Weak,A]{if(auto Self=Weak.Pin())Self->Run(A);});};
    Line(Cmd(TEXT("Focus"),Action::FrameSelection),Cmd(TEXT("Duplicate"),Action::DuplicateSelection),Cmd(TEXT("Delete"),Action::DeleteSelection));
    auto Toggle=[Weak,Target](bool Lock)
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Edge).ContentPadding(FMargin(8,7)).HAlign(HAlign_Center)
            .OnClicked_Lambda([Weak,Target,Lock]{
                if(auto Self=Weak.Pin())if(auto* M=Meta(Target.Get()))if(auto* Cmds=Self->Service<UTSAVCommandSubsystem>())
                {
                    if(Lock)Cmds->SetLocked(Target.Get(),!M->bLocked);
                    else Cmds->SetVisible(Target.Get(),!M->bVisible);
                }
                return FReply::Handled();
            })
            [SNew(STextBlock).ColorAndOpacity(Text).Font(Font(10,true))
                .Text_Lambda([Target,Lock]{const auto* M=Meta(Target.Get());return FText::FromString(Lock?(M&&M->bLocked?TEXT("Unlock"):TEXT("Lock")):
                    (M&&M->bVisible?TEXT("Hide"):TEXT("Show")));})];
    };
    Line(Toggle(true),Toggle(false),Cmd(TEXT("Undo"),Action::Undo));
    Left->AddSlot().AutoHeight().Padding(0,4,0,8)[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(Text).Text_Lambda([]{return FText::FromString(FString::Printf(TEXT("Position   /   %s"),TSAVUnits::DistanceUnit()));})];
    Line(Entry(Target,0,0,TEXT("X")),Entry(Target,0,1,TEXT("Y")),Entry(Target,0,2,TEXT("Z")));
    Left->AddSlot().AutoHeight().Padding(0,2,0,8)[Label(TEXT("Rotation   /   degrees"),11,Text,true)];
    Line(Entry(Target,1,0,TEXT("Pitch")),Entry(Target,1,1,TEXT("Yaw")),Entry(Target,1,2,TEXT("Roll")));
    Left->AddSlot().AutoHeight().Padding(0,2,0,8)[Label(TEXT("Scale"),11,Text,true)];
    Line(Entry(Target,2,0,TEXT("X")),Entry(Target,2,1,TEXT("Y")),Entry(Target,2,2,TEXT("Z")));
    Left->AddSlot().AutoHeight().Padding(0,3)
        [SNew(STextBlock).AutoWrapText(true).Font(Font(10)).ColorAndOpacity(Muted).Text(FText::FromString(Count>1?TEXT("Changes to placement move the group around the primary object. Names, lock and visibility apply to this tab."):TEXT("Use the equipment controls to resize a physical assembly. Scale changes its appearance only.")))];
    Left->AddSlot().AutoHeight().Padding(0,6)
        [SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(TSAVDesk::WarningColor).Text_Lambda([Weak,Target]{
            if(auto* M=Meta(Target.Get()); M&&M->bLocked)return FText::FromString(TEXT("This object is locked. Unlock it to edit."));
            auto Self=Weak.Pin();return FText::FromString(Self?Self->Feedback:FString());
        })];

    auto Right=SNew(SVerticalBox);
    Right->AddSlot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("EQUIPMENT    /    CONNECTIONS"),10,Mint,true)];
    Right->AddSlot().AutoHeight().Padding(0,0,0,12)
        [Button(TEXT("Connect power, signal or data in 3D"),[Weak]{if(auto Self=Weak.Pin())Self->Run(Action::CableTool);},true)];
    if(Details.IsValid())Right->AddSlot().AutoHeight()[Details->TakeWidget()];
    Right->AddSlot().AutoHeight().Padding(0,18,0,8)[Label(TEXT("Show checks"),11,Text,true)];
    Right->AddSlot().AutoHeight()[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[Cmd(TEXT("Inventory"),Action::StockPlan)]
        +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[Cmd(TEXT("Power"),Action::PowerPlan)]
        +SHorizontalBox::Slot().FillWidth(1)[Cmd(TEXT("Rigging"),Action::RigPlan)]];
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(.47f).Padding(16,16,7,16)
        [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(4)
            [SNew(SScrollBox)+SScrollBox::Slot().Padding(16)[Left]]]
        +SHorizontalBox::Slot().FillWidth(.53f).Padding(7,16,16,16)
        [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(4)
            [SNew(SScrollBox)+SScrollBox::Slot().Padding(16)[Right]]];
}

void FTSAVWorkbench::Init(APlayerController* Player,TFunction<void(ETSAVMenuAction)> Action)
{
    Impl=MakeShared<FTSAVWorkbenchImpl>();Impl->Player=Player;Impl->Execute=MoveTemp(Action);
}
void FTSAVWorkbench::SetDetails(UWidget* Content)
{
    if(!Impl || Impl->Details.Get()==Content)return;
    if(auto* Light=Cast<UTSAVLightPanel>(Impl->Details.Get()))Light->Dismiss();
    Impl->Details=Content;
}
void FTSAVWorkbench::Inspect(AActor* Actor){if(Impl)Impl->Inspect(Actor);}
void FTSAVWorkbench::Quick(){if(Impl)Impl->Quick();}
bool FTSAVWorkbench::OpenTool(UUserWidget* Widget)
{
    return Impl && IsValid(Widget) && Impl->Show(Widget,TSAVDesk::ToolName(Widget),true);
}
bool FTSAVWorkbench::Panel(UWidget* Content,const FString& Title){return Impl && Impl->Show(Content,Title,false);}
void FTSAVWorkbench::CloseTool(const UWidget* Widget)
{
    if(!Impl)return;
    if(Widget)Impl->CloseWidget(Widget);
    else Impl->Close(Impl->ActiveTool);
}
void FTSAVWorkbench::ResetTabs(){if(Impl)Impl->Reset();}
bool FTSAVWorkbench::HasTool(const UWidget* Widget) const
{
    return Impl && Impl->HasTool(Widget);
}
#if !UE_BUILD_SHIPPING
void FTSAVWorkbench::TestAction(ETSAVMenuAction Action){if(Impl)Impl->Run(Action);}
int32 FTSAVWorkbench::TabCount() const{return Impl?Impl->Tabs.Num():0;}
bool FTSAVWorkbench::SelectTab(AActor* Actor){return Impl&&Impl->Activate(Actor);}
void FTSAVWorkbench::RemoveTab(AActor* Actor){if(Impl)Impl->Drop(Actor);}
bool FTSAVWorkbench::TestTear()
{
    if(!Impl)return false;
    const int32 Before=Impl->Detached.Num();
    auto Handle=Impl->SelectedHandle.Pin();
    auto& Slate=FSlateApplication::Get();
    FWidgetPath LayoutPath;
    if(!Handle || !Slate.GeneratePathToWidgetUnchecked(Handle.ToSharedRef(),LayoutPath))return false;
    // Slate routing requires a pointer-position slot at every level of the hit path.
    TArray<FWidgetAndPointer> Hits;
    for(int32 Index=0;Index<LayoutPath.Widgets.Num();++Index)Hits.Emplace(LayoutPath.Widgets[Index]);
    const FWidgetPath Path{MakeArrayView(Hits)};
    const auto& Geometry=Handle->GetCachedGeometry();
    const FVector2D Start=Geometry.LocalToAbsolute(Geometry.GetLocalSize()*.5f);
    const FVector2D End=Start+FVector2D(35,145);
    TSet<FKey> Keys{EKeys::LeftMouseButton};
    const FModifierKeysState Mods;
    Slate.RoutePointerDownEvent(Path,FPointerEvent(0,Start,Start,Keys,EKeys::LeftMouseButton,0,Mods));
    Slate.RoutePointerMoveEvent(Path,FPointerEvent(0,End,Start,Keys,EKeys::Invalid,0,Mods),false);
    Keys.Reset();
    Slate.RoutePointerUpEvent(Path,FPointerEvent(0,End,End,Keys,EKeys::LeftMouseButton,0,Mods));
    return Impl->Detached.Num()==Before+1 && Impl->Detached.Last()->Window.IsValid();
}
bool FTSAVWorkbench::TestReturn()
{
    if(!Impl || Impl->Detached.IsEmpty())return false;
    const int32 Before=Impl->Detached.Num();
    if(auto W=Impl->Detached.Last()->Window.Pin())W->RequestDestroyWindow();
    return Impl->Detached.Num()==Before-1;
}
bool FTSAVWorkbench::Capture(const FString& File,bool Floating) const
{
    if(!Impl || !Impl->Window.IsValid() || Impl->bHidden)return false;
    TArray<FColor> Pixels;FIntVector Size=FIntVector::ZeroValue;
    const auto W=Floating && !Impl->Detached.IsEmpty()?Impl->Detached.Last()->Window.Pin():Impl->Window.Pin();
    if(!W || !FSlateApplication::Get().TakeScreenshot(W.ToSharedRef(),Pixels,Size)||Pixels.Num()==0)return false;
    for(auto& Pixel:Pixels)Pixel.A=255;
    return FImageUtils::SaveImageByExtension(*File,FImageView(Pixels.GetData(),Size.X,Size.Y));
}
#endif
