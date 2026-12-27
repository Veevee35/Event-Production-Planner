// Copyright TSAV. All Rights Reserved.
#include "Workbench/TSAVWorkbench.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "UI/TSAVCalculation.h"
#include "Core/TSAVUnits.h"

#include "Blueprint/UserWidget.h"
#include "Components/SizeBox.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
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
#include "UI/TSAVLightPatchWidget.h"
#include "UI/TSAVLightingShowWidget.h"
#include "UI/TSAVTimelineWidget.h"
#include "UI/TSAVSwitcherWidget.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVCableWidget.h"
#include "Cable/TSAVCableSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/SOverlay.h"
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
    enum class EKind { Object, Tool, Page };

    // Capture from mouse-down through release. SButton's pressed appearance can
    // change on mouse-leave, which must not cancel a drag to a different window.
    class STearTab final : public SButton
    {
        FVector2D Start=FVector2D::ZeroVector;
        bool Armed=false,Dragging=false;
        void Cancel()
        {
            const bool WasDragging=Dragging;
            Dragging=Armed=false;
            SetCursor(EMouseCursor::GrabHand);
            if(WasDragging && ClearPreview)ClearPreview();
        }
    public:
        TFunction<void(FVector2D,FVector2D,bool)> Drag;
        TFunction<void()> ClearPreview,Select;
        virtual FReply OnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& E) override
        {
            if(E.GetEffectingButton()!=EKeys::LeftMouseButton)return SButton::OnMouseButtonDown(Geometry,E);
            Start=E.GetScreenSpacePosition();
            Armed=true;
            return FReply::Handled().SetUserFocus(SharedThis(this),EFocusCause::Mouse).CaptureMouse(SharedThis(this));
        }
        virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
        {
            if(!Armed || !HasMouseCapture())return SButton::OnMouseMove(G,E);
            if(!E.IsMouseButtonDown(EKeys::LeftMouseButton))
            {
                Cancel();
                return FReply::Handled().ReleaseMouseCapture();
            }
            const FVector2D Point=E.GetScreenSpacePosition();
            if(!Dragging && (Point-Start).SizeSquared()>=FSlateApplication::Get().GetDragTriggerDistanceSquared())
            {
                Dragging=true;
                SetCursor(EMouseCursor::GrabHandClosed);
            }
            if(Dragging && Drag)Drag(Point,Start,false);
            return FReply::Handled();
        }
        virtual FReply OnKeyDown(const FGeometry& G,const FKeyEvent& Event) override
        {
            if(Armed && Event.GetKey()==EKeys::Escape)
            {
                Cancel();
                return FReply::Handled().ReleaseMouseCapture();
            }
            return SButton::OnKeyDown(G,Event);
        }
        virtual void OnMouseCaptureLost(const FCaptureLostEvent& E) override
        {
            Cancel();
            SButton::OnMouseCaptureLost(E);
        }
        virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
        {
            if(!Armed || E.GetEffectingButton()!=EKeys::LeftMouseButton)
                return SButton::OnMouseButtonUp(G,E);
            const FVector2D Point=E.GetScreenSpacePosition();
            const bool Moved=Dragging || (Point-Start).SizeSquared()>=FSlateApplication::Get().GetDragTriggerDistanceSquared();
            const bool Captured=HasMouseCapture();
            Cancel();
            if(Captured && Moved && Drag)Drag(Point,Start,true);
            else if(Captured && G.IsUnderLocation(Point) && Select)Select();
            return FReply::Handled().ReleaseMouseCapture();
        }
    };

    // Groups are owned by their tabs. The last member leaving deletes the
    // group, while rejoining a window retains the whole group and its state.
    struct FTabGroup
    {
        FString Name;
        FLinearColor Color;
        bool Collapsed=false;
    };
    using FGroup=TSharedPtr<FTabGroup>;
    struct FToolTab
    {
        EKind Kind=EKind::Tool;
        FTarget Target;
        FName Key;
        TFunction<void()> OnClose;
        FString Caption() const;
        TWeakObjectPtr<UWidget> Tool;
        TStrongObjectPtr<USizeBox> Host;
        TSharedPtr<SWidget> Content;
        FString Title;
        FGroup Group;
        bool Reuse(UWidget* Other) const
        {
            if(!Tool.IsValid() || !Other)return false;
            if(Tool.Get()==Other)return true;
            if(Other->GetClass()!=Tool->GetClass())return false;
            if(auto* Switch=Cast<UTSAVSwitcherWidget>(Other))
                return Switch->Router==CastChecked<UTSAVSwitcherWidget>(Tool.Get())->Router;
            if(auto* Multi=Cast<UTSAVMultiviewWidget>(Other))
                return Multi->Router==CastChecked<UTSAVMultiviewWidget>(Tool.Get())->Router;
            if(auto* Camera=Cast<UTSAVCameraControlWidget>(Other))
                return Camera->Router==CastChecked<UTSAVCameraControlWidget>(Tool.Get())->Router;
            return Other->IsA<UTSAVLightConsoleWidget>() || Other->IsA<UTSAVLightPatchWidget>() ||
                Other->IsA<UTSAVLightingShowWidget>() || Other->IsA<UTSAVTimelineWidget>() || Other->IsA<UTSAVCableWidget>();
        }
        bool Open() const
        {
            if(Kind==EKind::Object)return Target.IsValid() && !Target->IsActorBeingDestroyed();
            if(Kind==EKind::Page)return Content.IsValid();
            if(!Tool.IsValid() || (Host.IsValid() && Tool->GetParent()!=Host.Get()))return false;
            auto* Light=Cast<UTSAVLightPanel>(Tool.Get());
            return !Light || Light->IsOpen();
        }
        void Release()
        {
            if(auto* Multi=Cast<UTSAVMultiviewWidget>(Tool.Get()))Multi->ReleaseFeeds();
            if(auto* Light=Cast<UTSAVLightPanel>(Tool.Get()))Light->Dismiss();
            if(auto* Console=Cast<UTSAVLightConsoleWidget>(Tool.Get()))Console->CancelAim();
            if(Host.IsValid())Host->ClearChildren();
            Content.Reset();Host.Reset();Tool.Reset();
        }
        TSharedRef<SWidget> Frame() const
        {
            if(Kind==EKind::Page)return Content.ToSharedRef();
            if(Tool.IsValid() && Tool->IsA<UTSAVMultiviewWidget>())return Content.ToSharedRef();
            if(Tool.IsValid() && Tool->IsA<UTSAVCameraControlWidget>())
                return SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
                    [SNew(SBox).WidthOverride(1300).HeightOverride(690)[Content.ToSharedRef()]];
            const bool Large=Title.Contains(TEXT("LED")) || Title.Contains(TEXT("console")) || Title==TEXT("DMX patch");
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
    using FTab=TSharedPtr<FToolTab>;
    struct FStripItem
    {
        int32 Index; // Index in Tabs, including members of collapsed groups.
        FGroup Chip; // Only set for a group's collapse button.
        TWeakPtr<SWidget> Slot,Face;
    };
    struct FWorkspace
    {
        int32 Id=0;
        TWeakPtr<SWindow> Window;
        TSharedPtr<SBorder> Bar;
        TSharedPtr<SScrollBox> Strip;
        TSharedPtr<SBox> Body;
        TSharedPtr<STextBlock> Hint;
        TArray<FTab> Tabs;
        TArray<FStripItem> Slots;
        FTab Active;
        int32 GroupEnd(int32 First) const
        {
            int32 End=First+1;
            while(Tabs.IsValidIndex(End) && Tabs[End]->Group==Tabs[First]->Group)++End;
            return End;
        }
        bool Hidden=false;
#if !UE_BUILD_SHIPPING
        TWeakPtr<STearTab> SelectedHandle;
#endif
        void ClearBody()
        {
            if(Body)Body->SetContent(SNullWidget::NullWidget);
        }
        void Destroy()
        {
            ClearBody();
            if(auto W=Window.Pin(); W && FSlateApplication::IsInitialized())
            {
                W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
                W->SetContent(SNullWidget::NullWidget);
                W->RequestDestroyWindow();
            }
            Window.Reset();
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
    FString FToolTab::Caption() const {return Kind==EKind::Object?NameOf(Target.Get()):Title;}
    static double Coordinate(AActor* Actor,int32 Group,int32 Axis)
    {
        const FTransform T=Actor->GetActorTransform();
        FRotator R=T.Rotator();
        return Group==0?TSAVUnits::ToDisplay(T.GetLocation()[Axis]):Group==2?T.GetScale3D()[Axis]:Axis==0?R.Pitch:Axis==1?R.Yaw:R.Roll;
    }
    static FString Number(AActor* Actor,int32 Group,int32 Axis)
    {
        if(!IsValid(Actor))return {};
        const double N=Coordinate(Actor,Group,Axis);
        return FString::SanitizeFloat(FMath::RoundToDouble(N*1000.)/1000.,0);
    }
    static bool Allowed()
    {
        return FSlateApplication::IsInitialized() && FApp::CanEverRender() &&
            (!FApp::IsUnattended() || FParse::Param(FCommandLine::Get(),TEXT("TSAVWorkbenchQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVPatchQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerWindowQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVBoxQA")));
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
        if(Class.Contains(TEXT("Multiview")))return TEXT("Multiview");
        if(Class.Contains(TEXT("CameraControl")))return TEXT("Camera control");
        if(Class.Contains(TEXT("Equipment")))return TEXT("Equipment setup");
        if(Class.Contains(TEXT("LightPanel")))return TEXT("Light options");
        if(Class.Contains(TEXT("LightConsole")))return TEXT("Light console");
        if(Class.Contains(TEXT("LightPatch")))return TEXT("DMX patch");
        if(Class.Contains(TEXT("LightingShow")))return TEXT("Show console");
        if(Class.Contains(TEXT("Timeline")))return TEXT("Timeline");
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
    using FTab=TSAVDesk::FTab;
    using FGroup=TSAVDesk::FGroup;
    using FDesk=TSharedPtr<TSAVDesk::FWorkspace>;
    using FWeakDesk=TWeakPtr<TSAVDesk::FWorkspace>;
    using EKind=TSAVDesk::EKind;
    using Action=TSAVDesk::Action;
    TWeakObjectPtr<APlayerController> Player;
    TFunction<void(Action)> Execute;
    TWeakObjectPtr<UWidget> Details;
    TArray<FDesk> Desks;
    FWeakDesk Routing,LastDesk;
    FTarget Current;
    int32 NextId=1;
    int32 NextGroup=0;
    TSharedPtr<SWindow> DragWindow;
    FVector2D GrabOffset=FVector2D::ZeroVector;
    FString Feedback;
    FGuid Session;
    FTSTicker::FDelegateHandle Ticker;
    bool bActivating=false;

    ~FTSAVWorkbenchImpl()
    {
        ClearPreview();
        if(Ticker.IsValid())FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
        for(auto& Desk:Desks)
        {
            Desk->Destroy();
            for(auto& Tab:Desk->Tabs)Tab->Release();
        }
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
    template<class Predicate> FTab Find(Predicate Test) const
    {
        for(const auto& D:Desks)for(const auto& T:D->Tabs)if(Test(T))return T;
        return {};
    }
    FTab Page(FName Key) const
    {
        return Find([Key](const FTab& T){return T->Kind==EKind::Page && T->Key==Key;});
    }
    FTab Object(AActor* Actor) const
    {
        return Find([Actor](const FTab& T){return T->Kind==EKind::Object && T->Target.Get()==Actor;});
    }
    FDesk Owner(const FTab& Tab) const
    {
        for(const auto& D:Desks)if(D->Tabs.Contains(Tab))return D;
        return {};
    }
    bool HasTool(const UWidget* Widget) const
    {
        return Find([Widget](const FTab& T){
            return T->Kind==EKind::Tool && T->Open() && (!Widget || Widget==T->Tool.Get());
        }).IsValid();
    }
    FDesk Destination() const
    {
        if(auto Forced=Routing.Pin(); Forced && Desks.Contains(Forced))return Forced;
        const auto Foreground=FSlateApplication::Get().GetActiveTopLevelRegularWindow();
        for(const auto& D:Desks)if(Foreground && D->Window.Pin()==Foreground)return D;
        if(auto Last=LastDesk.Pin(); Last && Desks.Contains(Last))return Last;
        return Desks.IsEmpty()?FDesk{}:Desks[0];
    }
    FDesk Create(TOptional<FVector2D> Point={});
    FDesk Ensure()
    {
        if(!TSAVDesk::Allowed() || !Player.IsValid())return {};
        if(auto D=Destination())return D;
        return Create();
    }
    void Raise(const FDesk& D,bool Focus=true)
    {
        if(auto W=D->Window.Pin())
        {
            if(D->Hidden)W->ShowWindow();
            if(W->IsWindowMinimized())W->Restore();
            if(Focus || D->Hidden)W->BringToFront(true);
            D->Hidden=false;
            LastDesk=D;
        }
    }
    void Run(Action A,FDesk Source={})
    {
        TGuardValue<FWeakDesk> Origin(Routing,Source ? FWeakDesk(Source) : Routing);
        if(Source)LastDesk=Source;
        if(Player.IsValid() && Execute)Execute(A);
        // Surface picking lives in the room even when invoked from a detached desk.
        if(Source && A==Action::CustomSeating && Player.IsValid())
        {
            if(auto* Viewport=Player->GetWorld()->GetGameViewport())
                if(auto Window=Viewport->GetWindow())Window->BringToFront(true);
        }
    }
    void StopPicking(const FTab& T)
    {
        if(!T)return;
        if(T->Kind==EKind::Object && T->Target==Current)
            if(auto* Light=Cast<UTSAVLightPanel>(Details.Get()); Light && Light->IsTargeting())Light->CancelAim();
        if(auto* Console=Cast<UTSAVLightConsoleWidget>(T->Tool.Get()))Console->CancelAim();
        if(Cast<UTSAVCableWidget>(T->Tool.Get()))
            if(auto* Cables=Service<UTSAVCableSubsystem>(); Cables && Cables->IsRouting())Cables->Cancel();
    }
    void SetActive(const FDesk& D,FTab Tab)
    {
        if(D->Active!=Tab)StopPicking(D->Active);
        if(Tab && Tab->Group)Tab->Group->Collapsed=false;
        D->Active=Tab;
        Rebuild(D);
    }
    void Select(FTab Tab)
    {
        auto D=Owner(Tab);
        if(!D || !Tab->Open())return;
        Raise(D);
        if(Tab->Kind==EKind::Object)Activate(Tab->Target.Get());
        else SetActive(D,Tab);
    }
    void Quick(FDesk D={})
    {
        if(!D)D=Ensure();
        if(!D)return;
        Raise(D);
        SetActive(D,nullptr);
    }
    void CloseWindow(FDesk D);
    void Remove(FTab Tab,bool Notify=false);
    bool Tick(float);
    void Reset();
    void Inspect(AActor* Actor);
    bool Activate(AActor* Actor);
    bool Show(UWidget* Widget,const FString& Caption,bool Wrap);
    bool OpenPage(FName Key,const FString& Title,TSharedRef<SWidget> Content,TFunction<void()> OnClose,
        bool NewWindow,TOptional<FVector2D> DropPoint);
    FDesk DropTarget(FVector2D Point,int32& Slot,const FDesk& From,FGroup& Join) const;
    void Preview(const FTab& Tab,FVector2D Position,FVector2D Start,bool CommitDrop);
    void ClearPreview();
    void Transfer(FTab Tab,FDesk Destination,int32 Slot,FGroup Join={});
    void AssignGroup(FTab Tab,FGroup Group);
    void NewGroup(FTab Tab,FString Name);
    void Ungroup(FDesk D,FGroup Group);
    void ToggleGroup(FDesk D,FGroup Group);
    TSharedRef<SWidget> TabFace(FTab T,bool Highlight,TSharedPtr<TSAVDesk::STearTab>& Handle);
    void RebuildStrip(const FDesk& D);
    TSharedRef<SWidget> TabMenu(FDesk D,FTab Context={});
    void Rebuild(const FDesk& D);
    TSharedRef<SWidget> ObjectFrame(FTarget Target,FDesk D);
    TSharedRef<SWidget> Home(FDesk D);
    TSharedRef<SWidget> Inspector(AActor* Actor);
    TSharedRef<SWidget> Entry(FTarget Target,int32 Group,int32 Axis,const FString& Label);
    void Commit(FTarget Target,int32 Group,int32 Axis,const FText& Input);
};

FTSAVWorkbenchImpl::FDesk FTSAVWorkbenchImpl::Create(TOptional<FVector2D> Point)
{
    using namespace TSAVDesk;
    if(!Allowed() || !Player.IsValid())return {};
    auto D=MakeShared<FWorkspace>();
    D->Id=NextId++;
    if(!Point.IsSet() && !Desks.IsEmpty())
    {
        if(auto Source=Destination())if(auto W=Source->Window.Pin())
            Point=W->GetPositionInScreen()+FVector2D(205,110);
    }
    const auto Cursor=Point.Get(FSlateApplication::Get().GetCursorPos());
    const auto Area=FSlateApplication::Get().GetWorkArea(FSlateRect(Cursor.X,Cursor.Y,Cursor.X+1,Cursor.Y+1));
    const double Width=FMath::Clamp<double>(Area.Right-Area.Left-36,600,1120);
    const double Height=FMath::Clamp<double>(Area.Bottom-Area.Top-76,440,825);
    const FVector2D Origin(FMath::Max<double>(Area.Left+6,FMath::Min<double>(Cursor.X-145,Area.Right-Width-20)),
        FMath::Max<double>(Area.Top+6,FMath::Min<double>(Cursor.Y-38,Area.Bottom-Height-50)));
    const auto Weak=AsWeak();
    const FWeakDesk Desk=D;
    auto W=SNew(SWindow).Title_Lambda([Desk]{
            auto Owner=Desk.Pin();
            return FText::FromString(Owner ? FString::Printf(TEXT("Event Production Planner    |    Window %d    /    %s"),
                Owner->Id,Owner->Active?*Owner->Active->Caption():TEXT("Quick tools")):FString());
        }).SizingRule(ESizingRule::UserSized).MinWidth(580).MinHeight(410)
        .SupportsMaximize(true).SupportsMinimize(true).UseOSWindowBorder(true)
        .AutoCenter(Point.IsSet()?EAutoCenter::None:EAutoCenter::PreferredWorkArea)
        .ScreenPosition(Origin).ClientSize(FVector2D(Width,Height)).AdjustInitialSizeAndPositionForDPIScale(false)
        .FocusWhenFirstShown(false);
    D->Window=W;
    W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([Weak,Desk](const TSharedRef<SWindow>&){
        if(auto Self=Weak.Pin())if(auto Item=Desk.Pin())Self->CloseWindow(Item);
    }));
    W->SetContent(SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(0)
        [SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()
        [SAssignNew(D->Bar,SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(FMargin(9,7))
            [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,6,0)
            [Button(TEXT("+ Quick tools"),[Weak,Desk]{if(auto Self=Weak.Pin())Self->Quick(Desk.Pin());},true)]
            +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
            [SAssignNew(D->Strip,SScrollBox).Orientation(Orient_Horizontal).ScrollBarThickness(FVector2f(6,6))]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
            [SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Edge)
                .ContentPadding(FMargin(10,7)).Method(EPopupMethod::UseCurrentWindow)
                .OnGetMenuContent_Lambda([Weak,Desk]()->TSharedRef<SWidget>{
                    if(auto Self=Weak.Pin())if(auto Owner=Desk.Pin())return Self->TabMenu(Owner);
                    return SNullWidget::NullWidget;
                }).ButtonContent()[Label(TEXT("Tabs"),10,Text,true)]]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
            [Button(TEXT("New window"),[Weak]{if(auto Self=Weak.Pin())Self->Create();})]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
            [Button(TEXT("Planner"),[Weak,Desk]{if(auto Self=Weak.Pin())Self->Run(Action::ShowPlanner,Desk.Pin());})]
            ]]
        +SVerticalBox::Slot().FillHeight(1)
        [SNew(SOverlay)
            +SOverlay::Slot()[SAssignNew(D->Body,SBox)]
            +SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(8)
            [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Mint).Padding(FMargin(14,7))
                .Visibility_Lambda([Desk]{
                    auto Panel=Desk.Pin();
                    return Panel && Panel->Hint && !Panel->Hint->GetText().IsEmpty()?EVisibility::HitTestInvisible:EVisibility::Collapsed;
                })[SAssignNew(D->Hint,STextBlock).Font(Font(10,true)).ColorAndOpacity(Ink)]]
        ]]);
    Desks.Add(D);
    LastDesk=D;
    if(!Ticker.IsValid())
    {
        if(auto* Doc=Service<UTSAVProjectSubsystem>())Session=Doc->PlanSession;
        Ticker=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(AsShared(),&FTSAVWorkbenchImpl::Tick),.10f);
    }
    Rebuild(D);
    FSlateApplication::Get().AddWindow(W,true);
    return D;
}

void FTSAVWorkbenchImpl::CloseWindow(FDesk D)
{
    if(!Desks.Contains(D))return;
    ClearPreview();
    StopPicking(D->Active);
    if(Desks.Num()==1)
    {
        if(auto W=D->Window.Pin())W->HideWindow();
        D->Hidden=true;
        return;
    }
    Desks.RemoveSingle(D);
    auto Other=Desks[0];
    const auto Active=D->Active;
    D->Destroy();
    Other->Tabs.Append(D->Tabs);
    D->Tabs.Reset();
    if(Active)SetActive(Other,Active);
    else RebuildStrip(Other);
    Raise(Other);
}

void FTSAVWorkbenchImpl::Remove(FTab Tab,bool Notify)
{
    auto D=Owner(Tab);
    if(!D)return;
    if(Notify && Tab->OnClose)
    {
        auto Close=Tab->OnClose;
        Close();
        return;
    }
    const int32 Index=D->Tabs.IndexOfByKey(Tab);
    const bool Selected=D->Active==Tab;
    if(Selected)
    {
        StopPicking(Tab);
        D->ClearBody();
        D->Active.Reset();
    }
    D->Tabs.RemoveAt(Index);
    if(Selected && D->Tabs.Num())D->Active=D->Tabs[FMath::Min(Index,D->Tabs.Num()-1)];
    if(Tab->Kind==EKind::Object)
    {
        auto* Actor=Tab->Target.Get();
        if(Current==Tab->Target)Current.Reset();
        // A closed inspector should no longer receive hidden group edits.
        if(auto* Sel=Selection();Notify && Actor && Sel && Sel->NumSelected()>1 && Sel->IsSelected(Actor))
        {
            auto Actors=Sel->GetSelectedActors();
            Actors.Remove(Actor);
            Sel->ReplaceSelection(Actors);
        }
        else if(Notify && Selected && D->Active && D->Active->Kind==EKind::Object)
            Activate(D->Active->Target.Get());
    }
    Tab->Release();
    if(Selected)Rebuild(D);
    else RebuildStrip(D);
}

void FTSAVWorkbenchImpl::Reset()
{
    Current.Reset();
    ClearPreview();
    for(auto& D:Desks)
    {
        StopPicking(D->Active);
        if(D->Active && D->Active->Kind!=EKind::Page)
        {
            D->ClearBody();
            D->Active.Reset();
        }
        for(int32 I=D->Tabs.Num()-1;I>=0;--I)
        {
            if(D->Tabs[I]->Kind==EKind::Page)continue;
            D->Tabs[I]->Release();
            D->Tabs.RemoveAt(I);
        }
        Rebuild(D);
    }
}

bool FTSAVWorkbenchImpl::Tick(float)
{
    if(auto* Doc=Service<UTSAVProjectSubsystem>(); Doc && Session!=Doc->PlanSession)
    {
        Session=Doc->PlanSession;
        Reset();
        return true;
    }
    TArray<FTab> Expired;
    for(const auto& D:Desks)for(const auto& Tab:D->Tabs)if(!Tab->Open())Expired.Add(Tab);
    for(auto& Tab:Expired)Remove(Tab);
    return true;
}

void FTSAVWorkbenchImpl::Inspect(AActor* Actor)
{
    if(!IsValid(Actor))
    {
        Current.Reset();
        for(auto& D:Desks)if(D->Active && D->Active->Kind==EKind::Object)Rebuild(D);
        else RebuildStrip(D);
        return;
    }
    auto D=Owner(Object(Actor));
    if(!D)D=Ensure();
    if(!D)return;
    auto AddObject=[&](AActor* A)
    {
        if(!IsValid(A) || Object(A))return;
        auto T=MakeShared<TSAVDesk::FToolTab>();
        T->Kind=EKind::Object;
        T->Target=A;
        D->Tabs.Add(T);
    };
    if(auto* Sel=Selection())for(AActor* A:Sel->GetSelectedActors())AddObject(A);
    AddObject(Actor);
    // The equipment controls belong to the primary object alone. Release the
    // previous Slate parent before displaying them in another workspace.
    for(const auto& Item:Desks)if(Item->Active && Item->Active->Kind==EKind::Object)Item->ClearBody();
    Current=Actor;
    if(bActivating || !D->Active || !Cast<UTSAVLightConsoleWidget>(D->Active->Tool.Get()))
    {
        if(D->Active && D->Active->Kind!=EKind::Object)StopPicking(D->Active);
        D->Active=Object(Actor);
        if(D->Active && D->Active->Group)D->Active->Group->Collapsed=false;
    }
    Raise(D,false);
    for(const auto& Item:Desks)
    {
        if(Item->Active && Item->Active->Kind==EKind::Object)Rebuild(Item);
        else RebuildStrip(Item);
    }
}

bool FTSAVWorkbenchImpl::Activate(AActor* Actor)
{
    auto* Sel=Selection();
    if(!IsValid(Actor) || !Sel || !Object(Actor))return false;
    TGuardValue<bool> Activating(bActivating,true);
    return Sel->ActivateTab(Actor);
}

bool FTSAVWorkbenchImpl::Show(UWidget* Widget,const FString& Caption,bool Wrap)
{
    if(!IsValid(Widget))return false;
    if(auto Existing=Find([Widget](const FTab& T){return T->Kind==EKind::Tool && T->Open() && T->Reuse(Widget);}))
    {
        Select(Existing);
        return true;
    }
    auto D=Ensure();
    if(!D)return false;
    auto T=MakeShared<TSAVDesk::FToolTab>();
    T->Tool=Widget;
    T->Title=Caption;
    if(Wrap)
    {
        // UMG retains the same parent and draft through every transfer.
        T->Host.Reset(NewObject<USizeBox>());
        T->Host->SetContent(Widget);
        T->Content=T->Host->TakeWidget();
    }
    else T->Content=Widget->TakeWidget();
    D->Tabs.Add(T);
    Raise(D,!Widget->IsA<UTSAVLightPanel>());
    SetActive(D,T);
    return true;
}

bool FTSAVWorkbenchImpl::OpenPage(FName Key,const FString& Title,TSharedRef<SWidget> Content,
    TFunction<void()> OnClose,bool NewWindow,TOptional<FVector2D> DropPoint)
{
    if(Key.IsNone() || !TSAVDesk::Allowed())return false;
    if(auto Existing=Page(Key)){Select(Existing);return true;}
    int32 Slot=INDEX_NONE;
    FDesk D;
    FGroup Join;
    if(DropPoint.IsSet())D=DropTarget(DropPoint.GetValue(),Slot,Owner(Page(TEXT("ShowPlanner."))),Join);
    if(!D)D=NewWindow?Create(DropPoint):Ensure();
    if(!D)return false;
    auto T=MakeShared<TSAVDesk::FToolTab>();
    T->Kind=EKind::Page;
    T->Key=Key;
    T->Title=Title;
    T->Content=Content;
    T->OnClose=MoveTemp(OnClose);
    T->Group=Join;
    D->Tabs.Insert(T,Slot==INDEX_NONE?D->Tabs.Num():Slot);
    Select(T);
    return true;
}

void FTSAVWorkbenchImpl::AssignGroup(FTab Tab,FGroup Group)
{
    auto D=Owner(Tab);
    if(!D || Tab->Group==Group)return;
    const int32 Index=D->Tabs.IndexOfByKey(Tab);
    const int32 First=Group ? D->Tabs.IndexOfByPredicate([&](const FTab& T){return T->Group==Group;}) : INDEX_NONE;
    // Keep each group contiguous, including when extracting a middle tab.
    int32 Slot=Index;
    if(First!=INDEX_NONE)Slot=D->GroupEnd(First);
    else if(Tab->Group && Index>0 && D->Tabs[Index-1]->Group==Tab->Group)Slot=D->GroupEnd(Index);
    D->Tabs.RemoveAt(Index);
    D->Tabs.Insert(Tab,Slot>Index?Slot-1:Slot);
    Tab->Group=Group;
    if(Group)Group->Collapsed=false;
    RebuildStrip(D);
}

void FTSAVWorkbenchImpl::NewGroup(FTab Tab,FString Name)
{
    static const FLinearColor Colors[]={
        {.30f,.66f,1.f},{1.f,.64f,.23f},{.74f,.49f,1.f},{.31f,.85f,.50f},{1.f,.46f,.63f}};
    auto Group=MakeShared<TSAVDesk::FTabGroup>();
    Group->Color=Colors[NextGroup%UE_ARRAY_COUNT(Colors)];
    ++NextGroup;
    Name.TrimStartAndEndInline();
    Group->Name=Name.IsEmpty()?FString::Printf(TEXT("Group %d"),NextGroup):Name.Left(32);
    AssignGroup(Tab,Group);
}

void FTSAVWorkbenchImpl::Ungroup(FDesk D,FGroup Group)
{
    if(!D || !Group)return;
    for(const auto& T:D->Tabs)if(T->Group==Group)T->Group.Reset();
    RebuildStrip(D);
}

void FTSAVWorkbenchImpl::ToggleGroup(FDesk D,FGroup Group)
{
    if(!D || !Group)return;
    // Only change the tab strip. The selected editor and its live body stay
    // intact even if every tab in the window is in the collapsed group.
    Group->Collapsed=!Group->Collapsed;
    RebuildStrip(D);
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::TabMenu(FDesk D,FTab Context)
{
    using namespace TSAVDesk;
    auto List=SNew(SVerticalBox);
    const auto Weak=AsWeak();
    const FWeakDesk Desk=D;
    auto Option=[List](const FString& Caption,TFunction<void()> Click,bool Selected=false){
        List->AddSlot().AutoHeight().Padding(0,2)[Button(Caption,[Click]{
            FSlateApplication::Get().DismissAllMenus();
            Click();
        },Selected)];
    };
    auto NameEntry=[List](const FString& CurrentName,const FString& Command,TFunction<void(FString)> Apply){
        auto Submit=[Apply](const FText& Value){
            const FString Name=Value.ToString();
            FSlateApplication::Get().DismissAllMenus();
            Apply(Name);
        };
        auto Field=SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Font(Font(10)).HintText(FText::FromString(TEXT("New group name")))
            .Text(FText::FromString(CurrentName)).SelectAllTextWhenFocused(true)
            .OnTextCommitted_Lambda([Submit](const FText& Name,ETextCommit::Type How){
                if(How==ETextCommit::OnEnter)Submit(Name);
            });
        List->AddSlot().AutoHeight().Padding(0,3)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Field]
            +SHorizontalBox::Slot().AutoWidth()[Button(Command,[Submit,Field]{Submit(Field->GetText());},true)]];
    };
    if(auto Active=Context?Context:D->Active)
    {
        List->AddSlot().AutoHeight().Padding(4,5)[Label(Active->Caption().Left(30),11,Text,true)];
        List->AddSlot().AutoHeight().Padding(4,5)[Label(TEXT("TAB GROUPS"),10,Muted,true)];
        if(auto Group=Active->Group)
        {
            NameEntry(Group->Name,TEXT("Rename"),[Weak,Desk,Group](FString Name){
                Name.TrimStartAndEndInline();
                if(!Name.IsEmpty())if(auto Self=Weak.Pin())if(auto Panel=Desk.Pin())
                {
                    Group->Name=Name.Left(32);
                    Self->RebuildStrip(Panel);
                }
            });
            Option(TEXT("Remove tab from group"),[Weak,Active]{if(auto Self=Weak.Pin())Self->AssignGroup(Active,nullptr);});
            Option(TEXT("Ungroup all members"),[Weak,Desk,Group]{if(auto Self=Weak.Pin())Self->Ungroup(Desk.Pin(),Group);});
        }
        NameEntry(FString(),TEXT("Create"),[Weak,Active](FString Name){if(auto Self=Weak.Pin())Self->NewGroup(Active,Name);});
        for(const auto& Item:D->Slots)if(auto Group=Item.Chip;Group && Group!=Active->Group)
            Option(TEXT("Add to  /  ")+Group->Name.Left(22),[Weak,Active,Group]{if(auto Self=Weak.Pin())Self->AssignGroup(Active,Group);});
        List->AddSlot().AutoHeight().Padding(4,9,4,5)[Label(TEXT("MOVE TAB"),10,Muted,true)];
        Option(TEXT("Move to new window"),[Weak,Active]{if(auto Self=Weak.Pin())Self->Transfer(Active,Self->Create(),INDEX_NONE);});
        for(auto Other:Desks)if(Other!=D)
        {
            const FString Caption=FString::Printf(TEXT("Window %d  /  %s"),Other->Id,
                Other->Active?*Other->Active->Caption().Left(26):TEXT("Quick tools"));
            Option(Caption,[Weak,Active,Target=FWeakDesk(Other)]{if(auto Self=Weak.Pin())Self->Transfer(Active,Target.Pin(),INDEX_NONE);});
        }
    }
    if(!Context && !D->Tabs.IsEmpty())
    {
        List->AddSlot().AutoHeight().Padding(4,10,4,5)[Label(TEXT("THIS WINDOW"),10,Muted,true)];
        for(const auto& T:D->Tabs)
            Option(((T->Group?T->Group->Name+TEXT("  /  "):FString())+T->Caption()).Left(40),
                [Weak,T]{if(auto Self=Weak.Pin())Self->Select(T);},T==D->Active);
    }
    else if(D->Tabs.IsEmpty())List->AddSlot().AutoHeight()[Label(TEXT("Drag tabs here or open Quick tools."),10,Muted)];
    return SNew(SBox).WidthOverride(306).MaxDesiredHeight(390)
        [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Card).Padding(8)
            [SNew(SScrollBox)+SScrollBox::Slot()[List]]];
}

FTSAVWorkbenchImpl::FDesk FTSAVWorkbenchImpl::DropTarget(FVector2D Point,int32& Slot,const FDesk& From,FGroup& Join) const
{
    auto& Slate=FSlateApplication::Get();
    auto Windows=Slate.GetInteractiveTopLevelWindows();
    if(DragWindow)Windows.RemoveSingle(DragWindow.ToSharedRef());
    const auto Path=Slate.LocateWindowUnderMouse(Point,Windows);
    if(!Path.IsValid())return {};
    for(const auto& D:Desks)
    {
        const auto Window=D->Window.Pin();
        if(!Window || D->Hidden || Window->IsWindowMinimized() || Window!=Path.GetWindow())continue;
        const auto& G=D->Bar->GetCachedGeometry();
        const auto Local=G.AbsoluteToLocal(Point);
        const auto Size=G.GetLocalSize();
        if(Local.X<0 || Local.X>Size.X || Local.Y<0 || Local.Y>Size.Y+10)
        {
            // The source can obscure the other window's entire tab bar.
            // Append over its exposed content. The source body still tears off.
            if(From && D!=From && D->Body->GetCachedGeometry().IsUnderLocation(Point))
            {
                Slot=D->Tabs.Num();
                return D;
            }
            return {};
        }
        Slot=D->Tabs.Num();
        for(const auto& Item:D->Slots)if(auto Frame=Item.Slot.Pin())
        {
            const auto& Bounds=Frame->GetCachedGeometry();
            const float X=Bounds.AbsoluteToLocal(Point).X;
            const float Width=Bounds.GetLocalSize().X;
            if(X>=Width)continue;
            if(Item.Chip)
            {
                // Drop on the group name to add a tab, even when collapsed.
                if(X>=0)
                {
                    Join=Item.Chip;
                    Slot=D->GroupEnd(Item.Index);
                }
                else Slot=Item.Index;
            }
            else
            {
                Slot=Item.Index+(X>=Width*.5f?1:0);
                Join=D->Tabs[Item.Index]->Group;
            }
            break;
        }
        return D;
    }
    return {};
}

void FTSAVWorkbenchImpl::ClearPreview()
{
    if(!DragWindow)return;
    auto W=MoveTemp(DragWindow);
    if(FSlateApplication::IsInitialized())W->RequestDestroyWindow();
    for(const auto& D:Desks)
    {
        for(const auto& Item:D->Slots)if(auto Face=Item.Face.Pin())
        {
            Face->SetRenderOpacity(1.f);
            Face->SetRenderTransform(TOptional<FSlateRenderTransform>());
        }
        D->Hint->SetText(FText::GetEmpty());
        D->Bar->SetBorderBackgroundColor(TSAVDesk::Card);
    }
}

void FTSAVWorkbenchImpl::Preview(const FTab& Tab,FVector2D Position,FVector2D Start,bool CommitDrop)
{
    using namespace TSAVDesk;
    auto From=Owner(Tab);
    if(!From || !Tab->Open()){ClearPreview();return;}
    int32 Slot=INDEX_NONE;
    FGroup Join;
    auto To=DropTarget(Position,Slot,From,Join);
    if(CommitDrop)
    {
        ClearPreview();
        Transfer(Tab,To ? To : Create(Position),Slot,Join);
        return;
    }
    const int32 Index=From->Tabs.IndexOfByKey(Tab);
    const auto* Source=From->Slots.FindByPredicate([Index](const FStripItem& Item){return !Item.Chip && Item.Index==Index;});
    auto Frame=Source?Source->Slot.Pin():nullptr;
    auto Original=Source?Source->Face.Pin():nullptr;
    if(!Frame || !Original){ClearPreview();return;}
    if(!DragWindow)
    {
        // Leave the source widget in place to keep Slate's pointer capture.
        // Draw the same tab in a non-activating, click-through window so it can
        // travel beyond the scroll box, between workspaces and across monitors.
        GrabOffset=Start-Original->GetCachedGeometry().LocalToAbsolute(FVector2D::ZeroVector);
        TSharedPtr<STearTab> Handle;
        // UE's offscreen platform activates even a Never-activate cursor
        // decorator, which releases pointer capture during the first move.
        // Its tooltip window has the same popup behavior and skips activation.
        auto& Slate=FSlateApplication::Get();
        DragWindow=Slate.IsRenderingOffScreen()?SWindow::MakeToolTipWindow():SWindow::MakeCursorDecorator();
        DragWindow->SetAcceptsInput(false);
        DragWindow->SetContent(TabFace(Tab,From->Active==Tab,Handle));
        Slate.AddWindow(DragWindow.ToSharedRef(),true);
        if(!DragWindow)return;
        DragWindow->SetOpacity(1.f);
        Original->SetRenderOpacity(0.f);
    }
    DragWindow->MoveWindowTo(Position-GrabOffset);
    const float Width=Frame->GetCachedGeometry().GetLocalSize().X;
    for(const auto& D:Desks)
    {
        // Move the faces, not their layout slots. Testing the stable slots above
        // prevents a neighbor oscillating when the cursor crosses its midpoint.
        for(const auto& Item:D->Slots)if(auto Face=Item.Face.Pin())
        {
            float Shift=0;
            if(D==From && Item.Index>Index)Shift-=Width;
            if(D==To && (Item.Index>Slot || (Item.Index==Slot && (!Item.Chip || Item.Chip!=Join))))Shift+=Width;
            Face->SetRenderTransform(TOptional<FSlateRenderTransform>(FSlateRenderTransform(FVector2f(Shift,0))));
        }
        D->Bar->SetBorderBackgroundColor(D==To ? FLinearColor(.04f,.27f,.27f) : TSAVDesk::Card);
        FString Tip;
        if(D==To && Join)Tip=TEXT("Move to group   /   ")+Join->Name;
        else if(D==To)Tip=FString::Printf(TEXT("%s   /   %s"),*Tab->Caption().Left(40),
            To==From?TEXT("Reorder tab"):TEXT("Move to this window"));
        else if(D==From && To)Tip=FString::Printf(TEXT("Move to Window %d   /   Esc to cancel"),To->Id);
        else if(D==From && !To)Tip=TEXT("Release for a new window   /   Esc to cancel");
        D->Hint->SetText(FText::FromString(Tip));
    }
}

void FTSAVWorkbenchImpl::Transfer(FTab Tab,FDesk To,int32 Slot,FGroup Join)
{
    const auto From=Owner(Tab);
    if(!From || !Tab->Open() || !To || !Desks.Contains(To))return;
    const int32 Index=From->Tabs.IndexOfByKey(Tab);
    if(Slot==INDEX_NONE)Slot=To->Tabs.Num();
    if(From==To && Slot>Index)--Slot;
    From->Tabs.RemoveAt(Index);
    if(From!=To && From->Active==Tab)
    {
        From->ClearBody();
        From->Active=From->Tabs.IsEmpty()?FTab{}:From->Tabs[FMath::Min(Index,From->Tabs.Num()-1)];
    }
    Tab->Group=Join;
    To->Tabs.Insert(Tab,FMath::Clamp(Slot,0,To->Tabs.Num()));
    if(From!=To)Rebuild(From);
    if(Tab->Kind==EKind::Object && Tab->Target!=Current && !FSlateApplication::Get().GetModifierKeys().IsShiftDown()
        && !FSlateApplication::Get().GetModifierKeys().IsControlDown())Select(Tab);
    else
    {
        SetActive(To,Tab);
        Raise(To);
    }
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::TabFace(FTab T,bool Highlight,TSharedPtr<TSAVDesk::STearTab>& Handle)
{
    using namespace TSAVDesk;
    const auto Weak=AsWeak();
    const auto* Sel=Selection();
    const bool Selected=Sel && T->Target.IsValid() && Sel->IsSelected(T->Target.Get());
    const FLinearColor Outline=Highlight?Mint:Selected?FLinearColor(.10f,.44f,.42f):Ink;
    auto SelectTab=[Weak,T]{if(auto Self=Weak.Pin())Self->Select(T);};
    auto Header=SNew(SBorder).Padding(1).BorderImage(Solid()).BorderBackgroundColor(Outline)
        [SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()
        [SAssignNew(Handle,STearTab).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Highlight?Edge:Card)
            .Cursor(EMouseCursor::GrabHand).ContentPadding(FMargin(10,7)).ToolTipText_Lambda([T]{return FText::FromString(
                T->Caption()+TEXT("\nDrag to reorder, switch windows or move onto a group.\nRight-click for tab groups and window options."));})
            .OnClicked_Lambda([SelectTab]{SelectTab();return FReply::Handled();})
            [SNew(SBox).MaxDesiredWidth(172)
                [SNew(STextBlock).Text_Lambda([T]{return FText::FromString(T->Caption());}).ColorAndOpacity(Highlight||Selected?Mint:Text)
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis).Font(Font(10,true))]]]
        +SHorizontalBox::Slot().AutoWidth()
        [SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Highlight?Edge:Card)
            .ContentPadding(FMargin(7,5)).VAlign(VAlign_Center).ToolTipText(FText::FromString(TEXT("Close tab")))
            .OnClicked_Lambda([Weak,T]{if(auto Self=Weak.Pin())Self->Remove(T,true);return FReply::Handled();})
            [Label(TEXT("\u00d7"),11,Muted)]]];
    Handle->Select=SelectTab;
    Handle->Drag=[Weak,T](FVector2D Point,FVector2D Start,bool Commit){if(auto Self=Weak.Pin())Self->Preview(T,Point,Start,Commit);};
    Handle->ClearPreview=[Weak]{if(auto Self=Weak.Pin())Self->ClearPreview();};
    if(!T->Group)return Header;
    return SNew(SBorder).Padding(0,0,0,3).BorderImage(Solid()).BorderBackgroundColor(T->Group->Color)[Header];
}

void FTSAVWorkbenchImpl::RebuildStrip(const FDesk& D)
{
    using namespace TSAVDesk;
    const auto Weak=AsWeak();
    const FWeakDesk Desk=D;
    ClearPreview();
    D->Strip->ClearChildren();
    D->Slots.Reset();
#if !UE_BUILD_SHIPPING
    D->SelectedHandle.Reset();
#endif
    TSharedPtr<SWidget> Destination;
    auto Add=[&](int32 Index,FGroup Chip,TSharedRef<SWidget> Face){
        const auto Tab=D->Tabs[Index];
        auto Slot=SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(FLinearColor::Transparent).Padding(2,0)
            .OnMouseButtonDown_Lambda([Weak,Desk,Tab](const FGeometry&,const FPointerEvent& E){
                if(E.GetEffectingButton()!=EKeys::RightMouseButton)return FReply::Unhandled();
                if(auto Self=Weak.Pin())if(auto Panel=Desk.Pin())
                {
                    FSlateApplication::Get().PushMenu(Panel->Bar.ToSharedRef(),FWidgetPath(),Self->TabMenu(Panel,Tab),
                        E.GetScreenSpacePosition(),FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu),
                        true,FVector2f::ZeroVector,EPopupMethod::UseCurrentWindow);
                    return FReply::Handled();
                }
                return FReply::Unhandled();
            })[Face];
        D->Slots.Add(FStripItem{Index,Chip,Slot,Face});
        D->Strip->AddSlot().VAlign(VAlign_Center)[Slot];
    };
    for(int32 I=0;I<D->Tabs.Num();++I)
    {
        const auto T=D->Tabs[I];
        if(auto Group=T->Group)
        {
            if(I==0 || D->Tabs[I-1]->Group!=Group)
            {
                const int32 Count=D->GroupEnd(I)-I;
                const bool CurrentHidden=Group->Collapsed && D->Active && D->Active->Group==Group;
                const FString Caption=FString::Printf(TEXT("%s  %s  (%d)"),Group->Collapsed?TEXT("+"):TEXT("\u2212"),
                    *Group->Name.Left(20),Count);
                auto Chip=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Group->Color)
                    .ContentPadding(FMargin(9,6)).Cursor(EMouseCursor::Hand)
                    .ToolTipText(FText::FromString(Group->Name+TEXT("\nClick to expand or collapse. Drop a tab here to add it.\nRight-click for group options.")))
                    .OnClicked_Lambda([Weak,Desk,Group]{
                        if(auto Self=Weak.Pin())Self->ToggleGroup(Desk.Pin(),Group);
                        return FReply::Handled();
                    })[Label(Caption,10,Ink,true)];
                Add(I,Group,Chip);
                if(CurrentHidden)Destination=Chip;
            }
            if(Group->Collapsed)continue;
        }
        TSharedPtr<STearTab> Handle;
        auto Header=TabFace(T,D->Active==T,Handle);
        Add(I,nullptr,Header);
        if(D->Active==T)
        {
            Destination=Header;
#if !UE_BUILD_SHIPPING
            D->SelectedHandle=Handle;
#endif
        }
    }
    if(D->Tabs.IsEmpty())
        D->Strip->AddSlot().VAlign(VAlign_Center).Padding(FMargin(8,0))[Label(TEXT("Drop tabs here"),10,Muted)];
    if(Destination)D->Strip->ScrollDescendantIntoView(Destination,false);
}

void FTSAVWorkbenchImpl::Rebuild(const FDesk& D)
{
    Feedback.Reset();
    RebuildStrip(D);
    D->ClearBody();
    const auto T=D->Active;
    if(T && T->Kind!=EKind::Object && T->Open())D->Body->SetContent(T->Frame());
    else D->Body->SetContent(ObjectFrame(T?T->Target:FTarget{},D));
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::ObjectFrame(FTarget Target,FDesk D)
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
            [Target.IsValid()?Inspector(Target.Get()):Home(D)]];
}

TSharedRef<SWidget> FTSAVWorkbenchImpl::Home(FDesk D)
{
    using namespace TSAVDesk;
    const auto Weak=AsWeak();
    auto Root=SNew(SVerticalBox);
    Root->AddSlot().AutoHeight()[Label(TEXT("PRODUCTION   /   QUICK TOOLS"),10,Mint,true)];
    Root->AddSlot().AutoHeight().Padding(0,7,0,5)[Label(TEXT("Build and revise the show"),20,Text,true)];
    Root->AddSlot().AutoHeight().Padding(0,0,0,20)[Label(TEXT("Drag tabs along the bar to reorder, onto another window to move, or onto this area for a new window."),11,Muted)];
    struct FItem { const TCHAR* Title; Action Code; };
    auto Group=[Weak,Desk=FWeakDesk(D)](const TCHAR* Header,std::initializer_list<FItem> Items)->TSharedRef<SWidget>
    {
        auto List=SNew(SVerticalBox);
        List->AddSlot().AutoHeight().Padding(2,0,0,9)[Label(Header,12,Text,true)];
        for(auto Item:Items)
            List->AddSlot().AutoHeight().Padding(0,2)[Button(Item.Title,[Weak,Desk,A=Item.Code]{if(auto Self=Weak.Pin())Self->Run(A,Desk.Pin());})];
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
            {TEXT("Import a room"),Action::ImportRoom},{TEXT("Import a stage asset"),Action::ImportStage},
            {TEXT("Custom seating and furniture"),Action::CustomSeating}}),
        Group(TEXT("Truss & lighting"),{
            {TEXT("F34 truss and motors"),Action::AddTrussSegment},{TEXT("Choose a light"),Action::AddDMXFixture},
            {TEXT("Light console"),Action::OpenLightConsole},{TEXT("Light show and scenes"),Action::OpenLightingShow},
            {TEXT("Export patch CSV"),Action::ExportLightPatch}}),
        Group(TEXT("Video"),{
            {TEXT("Video switcher  /  Inputs"),Action::SelectSwitcher},{TEXT("Multiview"),Action::Multiview},
            {TEXT("Camera control"),Action::CameraControl},{TEXT("Camera"),Action::AddCamera},
            {TEXT("LED wall"),Action::AddLEDWall},{TEXT("Screen and projector"),Action::ProjectionTool}}));
    Row(Group(TEXT("Audio & control"),{
            {TEXT("Timeline  /  Blocking and MIDI"),Action::OpenTimeline},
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
    if(!TSAVCalc::Evaluate(String,Coordinate(Actor,Group,Axis),N) ||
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
        [SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Font(Font(11)).Padding(FMargin(9,7))
            .ToolTipText(Group>=0?TSAVCalc::Hint():FText::GetEmpty())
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
bool FTSAVWorkbench::OpenPage(FName Key,const FString& Title,TSharedRef<SWidget> Content,
    TFunction<void()> OnClose,bool NewWindow,TOptional<FVector2D> DropPoint)
{
    return Impl && Impl->OpenPage(Key,Title,Content,MoveTemp(OnClose),NewWindow,DropPoint);
}
bool FTSAVWorkbench::HasPage(FName Key) const{return Impl && Impl->Page(Key).IsValid();}
bool FTSAVWorkbench::FocusPage(FName Key)
{
    if(Impl)if(auto Tab=Impl->Page(Key)){Impl->Select(Tab);return true;}
    return false;
}
void FTSAVWorkbench::RemovePage(FName Key)
{
    if(Impl)Impl->Remove(Impl->Page(Key));
}
void FTSAVWorkbench::CloseTool(const UWidget* Widget)
{
    if(!Impl)return;
    if(Widget)Impl->Remove(Impl->Find([Widget](const TSAVDesk::FTab& Tab){return Tab->Tool.Get()==Widget;}));
    else if(auto D=Impl->Destination(); D && D->Active && D->Active->Kind==TSAVDesk::EKind::Tool)Impl->Remove(D->Active);
}
void FTSAVWorkbench::ResetTabs(){if(Impl)Impl->Reset();}
bool FTSAVWorkbench::HasTool(const UWidget* Widget) const{return Impl && Impl->HasTool(Widget);}

#if !UE_BUILD_SHIPPING
void FTSAVWorkbench::TestAction(ETSAVMenuAction Action)
{
    if(Impl)Impl->Run(Action,Impl->Desks.IsEmpty()?nullptr:Impl->Desks[0]);
}
int32 FTSAVWorkbench::TabCount() const
{
    int32 N=0;
    if(Impl)for(const auto& D:Impl->Desks)for(const auto& T:D->Tabs)if(T->Kind==TSAVDesk::EKind::Object)++N;
    return N;
}
bool FTSAVWorkbench::SelectTab(AActor* Actor){return Impl&&Impl->Activate(Actor);}
void FTSAVWorkbench::RemoveTab(AActor* Actor){if(Impl)Impl->Remove(Impl->Object(Actor),true);}

static bool DragWorkbenchTab(const FTSAVWorkbenchImpl& Bench,TSharedPtr<TSAVDesk::STearTab> Handle,FVector2D End)
{
    auto& Slate=FSlateApplication::Get();
    FWidgetPath LayoutPath;
    if(!Handle || !Slate.GeneratePathToWidgetUnchecked(Handle.ToSharedRef(),LayoutPath))return false;
    TArray<FWidgetAndPointer> Hits;
    for(int32 Index=0;Index<LayoutPath.Widgets.Num();++Index)Hits.Emplace(LayoutPath.Widgets[Index]);
    const FWidgetPath Path{MakeArrayView(Hits)};
    const auto& Geometry=Handle->GetCachedGeometry();
    const FVector2D Start=Geometry.LocalToAbsolute(Geometry.GetLocalSize()*.5f);
    TSet<FKey> Keys{EKeys::LeftMouseButton};
    const FModifierKeysState Mods;
    Slate.RoutePointerDownEvent(Path,FPointerEvent(0,Start,Start,Keys,EKeys::LeftMouseButton,0,Mods));
    if(!Handle->HasMouseCapture())return false;
    auto Follows=[&Bench](FVector2D Point){
        return Bench.DragWindow && !Bench.DragWindow->AcceptsInput() && Bench.DragWindow->GetOpacity()==1.f &&
            (FVector2D(Bench.DragWindow->GetPositionInScreen())+Bench.GrabOffset).Equals(Point,2.);
    };
    const FVector2D Mid=(Start+End)*.5;
    Slate.RoutePointerMoveEvent(FWidgetPath{},FPointerEvent(0,Mid,Start,Keys,EKeys::Invalid,0,Mods),false);
    const bool Lifted=Follows(Mid);
    Slate.RoutePointerMoveEvent(FWidgetPath{},FPointerEvent(0,End,Mid,Keys,EKeys::Invalid,0,Mods),false);
    const bool Moved=Follows(End);
    Keys.Reset();
    Slate.RoutePointerUpEvent(FWidgetPath{},FPointerEvent(0,End,End,Keys,EKeys::LeftMouseButton,0,Mods));
    const bool Released=!Bench.DragWindow && !Handle->HasMouseCapture();
    UE_LOG(LogTemp,Display,TEXT("TSAV_TAB_DRAG lift=%d moved=%d released=%d windows=%d"),
        Lifted,Moved,Released,Bench.Desks.Num());
    return Lifted && Moved && Released;
}
bool FTSAVWorkbench::TestTear()
{
    if(!Impl || Impl->Desks.IsEmpty())return false;
    const int32 Before=Impl->Desks.Num();
    const auto Tab=Impl->Desks[0]->Active;
    // Aim outside every workspace. A drop into another body's exposed
    // area is a transfer, which the overlap case exercises separately.
    FVector2D End=Impl->Desks[0]->Bar->GetCachedGeometry().LocalToAbsolute(FVector2D(-40,145));
    for(const auto& Desk:Impl->Desks)
        End.X=FMath::Min<double>(End.X,Desk->Bar->GetCachedGeometry().LocalToAbsolute(FVector2D(-40,0)).X);
    return DragWorkbenchTab(*Impl,Impl->Desks[0]->SelectedHandle.Pin(),End) && Impl->Desks.Num()==Before+1 &&
        Impl->Desks.Last()->Active==Tab && Impl->Desks.Last()->Window.IsValid();
}
bool FTSAVWorkbench::TestReturn()
{
    if(!Impl || Impl->Desks.Num()<2)return false;
    const int32 Before=Impl->Desks.Num();
    if(auto W=Impl->Desks.Last()->Window.Pin())W->RequestDestroyWindow();
    return Impl->Desks.Num()==Before-1;
}
bool FTSAVWorkbench::TestWindows(int32 Step)
{
    if(!Impl || Impl->Desks.Num()!=3)return false;
    auto A=Impl->Desks[1],B=Impl->Desks[2];
    if(!Step)
    {
        auto Left=A->Window.Pin(),Right=B->Window.Pin();
        if(!Left || !Right || !A->Active || !B->Active)return false;
        Left->MoveWindowTo(FVector2D(30,40));
        Right->MoveWindowTo(FVector2D(110,240));
        Right->BringToFront(true);
        return true;
    }
    if(Step==1)
    {
        if(!A->Active || !B->Active || !B->Active->Host.IsValid())return false;
        const auto Item=B->Active;
        const auto& G=A->Bar->GetCachedGeometry();
        const FVector2D End=G.LocalToAbsolute(FVector2D(G.GetLocalSize().X-22,20));
        return DragWorkbenchTab(*Impl,B->SelectedHandle.Pin(),End) && B->Tabs.IsEmpty() && A->Tabs.Num()==2 &&
            A->Tabs.Last()==Item && A->Active==Item && Item->Open();
    }
    if(Step==2)
    {
        if(A->Tabs.Num()!=2 || !A->Active)return false;
        const auto Item=A->Active;
        const FVector2D End=A->Bar->GetCachedGeometry().LocalToAbsolute(FVector2D(16,18));
        return DragWorkbenchTab(*Impl,A->SelectedHandle.Pin(),End) && A->Tabs[0]==Item && Item->Open();
    }
    if(Step==4)
    {
        if(A->Tabs.Num()!=2 || B->Tabs.Num()!=1 || !A->Active)return false;
        const auto Item=A->Active;
        const auto& G=B->Body->GetCachedGeometry();
        const FVector2D End=G.LocalToAbsolute(FVector2D(G.GetLocalSize())-FVector2D(20,30));
        return DragWorkbenchTab(*Impl,A->SelectedHandle.Pin(),End) && A->Tabs.Num()==1 &&
            B->Tabs.Num()==2 && B->Tabs.Last()==Item && B->Active==Item && Item->Open();
    }
    if(A->Tabs.Num()!=2 || !B->Tabs.IsEmpty())return false;
    Impl->Run(ETSAVMenuAction::AddFOH,B);
    return B->Tabs.Num()==1 && B->Active && B->Active->Open() && A->Tabs.Num()==2;
}
bool FTSAVWorkbench::TestGroups(int32 Step)
{
    if(!Impl || Impl->Desks.Num()!=3)return false;
    auto D=Impl->Desks[1];
    if(D->Tabs.Num()!=2 || D->Active!=D->Tabs[0])return false;
    const auto Active=D->Active,Other=D->Tabs[1];
    auto Toggle=[D](){
        for(const auto& Item:D->Slots)if(Item.Chip)
        {
            auto Chip=StaticCastSharedPtr<SButton>(Item.Face.Pin());
            if(Chip)Chip->SimulateClick();
            return;
        }
    };
    if(!Step)
    {
        Impl->NewGroup(Other,TEXT("Lighting and video"));
        if(!Other->Group || D->Slots.Num()!=3)return false;
        Toggle();
        return Other->Group->Collapsed && D->Slots.Num()==2 && Other->Open();
    }
    const auto Group=Other->Group;
    if(!Group || D->Slots.Num()!=2 || D->Slots.Last().Chip!=Group)return false;
    const auto Chip=D->Slots.Last().Face.Pin();
    if(!Chip)return false;
    const auto& G=Chip->GetCachedGeometry();
    if(!DragWorkbenchTab(*Impl,D->SelectedHandle.Pin(),G.LocalToAbsolute(G.GetLocalSize()*.5f)) ||
        Active->Group!=Group || Group->Collapsed || D->Slots.Num()!=3)return false;
    const auto Body=Active->Content;
    Toggle();
    if(!Group->Collapsed || D->Slots.Num()!=1 || D->Active!=Active || !Active->Open() ||
        !Other->Open() || Active->Content!=Body || D->SelectedHandle.IsValid())return false;
    Impl->Select(Active);
    if(Group->Collapsed || !D->SelectedHandle.IsValid())return false;
    Impl->AssignGroup(Active,nullptr);
    if(Active->Group || Other->Group!=Group)return false;
    Impl->AssignGroup(Active,Group);
    if(Active->Group!=Group)return false;
    Impl->Ungroup(D,Group);
    return !Active->Group && !Other->Group && D->Slots.Num()==2 && Active->Open() && Other->Open();
}
bool FTSAVWorkbench::Capture(const FString& File,bool Floating) const
{
    if(!Impl || Impl->Desks.IsEmpty())return false;
    TArray<FColor> Pixels;FIntVector Size=FIntVector::ZeroValue;
    const auto D=Floating?Impl->Desks.Last():Impl->Desks[0];
    const auto W=D->Window.Pin();
    if(D->Hidden || !W || !FSlateApplication::Get().TakeScreenshot(W.ToSharedRef(),Pixels,Size)||Pixels.Num()==0)return false;
    for(auto& Pixel:Pixels)Pixel.A=255;
    return FImageUtils::SaveImageByExtension(*File,FImageView(Pixels.GetData(),Size.X,Size.Y));
}
#endif

// Explicit per-user layout snapshots never replace active drafts or arm devices.
int32 FTSAVWorkbench::Layout65(bool Save,TFunction<void(FString)> Reopen)
{
    if(!Impl || !Impl->Player.IsValid())return -1;
    using namespace TSAVDesk;
    using FJson=TSharedPtr<FJsonObject>;
    using FValues=TArray<TSharedPtr<FJsonValue>>;
    auto* PC=Impl->Player.Get();
    const FString Path=FPaths::GeneratedConfigDir()/TEXT("Workbench65.json");
    const TMap<FString,ETSAVMenuAction> Tools={
      {TEXT("TSAVLightConsoleWidget"),ETSAVMenuAction::OpenLightConsole},
      {TEXT("TSAVLightingShowWidget"),ETSAVMenuAction::OpenLightingShow},
      {TEXT("TSAVLightPatchWidget"),ETSAVMenuAction::OpenLightPatch},
      {TEXT("TSAVTimelineWidget"),ETSAVMenuAction::OpenTimeline},
      {TEXT("TSAVCableWidget"),ETSAVMenuAction::CableTool},
      {TEXT("TSAVCameraControlWidget"),ETSAVMenuAction::CameraControl},
      {TEXT("TSAVMultiviewWidget"),ETSAVMenuAction::Multiview},
      {TEXT("TSAVSwitcherWidget"),ETSAVMenuAction::SelectSwitcher},
      {TEXT("TSAVSceneBuilderWidget"),ETSAVMenuAction::OpenSceneBuilder},
      {TEXT("TSAVLaserWidget"),ETSAVMenuAction::OpenLaserPreview},
      {TEXT("TSAVDMXNetworkWidget"),ETSAVMenuAction::OpenDMXConnections},
      {TEXT("TSAVRigWidget"),ETSAVMenuAction::OpenRigTools}};
    auto Id=[](FTab T)->FString{
        if(T->Kind==EKind::Page)return T->Key.ToString();
        if(T->Kind==EKind::Object && T->Target.IsValid())
            if(auto* I=T->Target->FindComponentByClass<UTSAVSceneObjectComponent>())return I->ObjectId.ToString();
        return T->Tool.IsValid()?T->Tool->GetClass()->GetName():FString();
    };
    auto Root=MakeShared<FJsonObject>();
    FString Json;
    int32 Count=0;
    if(Save)
    {
        if(APawn* Pawn=PC->GetPawn())Root->SetStringField(TEXT("eye"),Pawn->GetActorLocation().ToString());
        Root->SetStringField(TEXT("angle"),PC->GetControlRotation().ToString());
        if(PC->PlayerCameraManager)Root->SetNumberField(TEXT("lens"),PC->PlayerCameraManager->GetFOVAngle());
        FValues Windows;
        for(auto& D:Impl->Desks)if(auto W=D->Window.Pin())
        {
            auto Record=MakeShared<FJsonObject>(); FValues Tabs;
            Record->SetStringField(TEXT("origin"),W->GetPositionInScreen().ToString());
            Record->SetStringField(TEXT("size"),W->GetSizeInScreen().ToString());
            for(auto& T:D->Tabs)
            {
                if(Id(T).IsEmpty())continue;
                auto Tab=MakeShared<FJsonObject>();
                Tab->SetStringField(TEXT("key"),Id(T));
                Tab->SetBoolField(TEXT("focus"),D->Active==T);
                if(T->Group)
                {
                    Tab->SetStringField(TEXT("group"),T->Group->Name);
                    Tab->SetBoolField(TEXT("closed"),T->Group->Collapsed);
                }
                Tabs.Add(MakeShared<FJsonValueObject>(Tab)); ++Count;
            }
            Record->SetArrayField(TEXT("tabs"),Tabs);
            Windows.Add(MakeShared<FJsonValueObject>(Record));
        }
        Root->SetArrayField(TEXT("windows"),Windows);
        FJsonSerializer::Serialize(Root,TJsonWriterFactory<>::Create(&Json));
        return FFileHelper::SaveStringToFile(Json,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)?Count:-1;
    }
    FJson Data;
    const FValues* Desks=nullptr;
    if(!FFileHelper::LoadFileToString(Json,*Path)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Data)
        || !Data || !Data->TryGetArrayField(TEXT("windows"),Desks)||Desks->Num()>48)return -1;
    FString S; FVector Eye; FRotator Rotation;
    if(APawn* Pawn=PC->GetPawn();Pawn && Data->TryGetStringField(TEXT("eye"),S)&&Eye.InitFromString(S)&&!Eye.ContainsNaN())
        Pawn->SetActorLocation(Eye);
    if(Data->TryGetStringField(TEXT("angle"),S)&&Rotation.InitFromString(S)&&!Rotation.ContainsNaN())PC->SetControlRotation(Rotation);
    double Fov;
    if(PC->PlayerCameraManager && Data->TryGetNumberField(TEXT("lens"),Fov))PC->PlayerCameraManager->SetFOV(FMath::Clamp(Fov,10.,160.));
    TSet<int32> Used;
    for(auto& Value:*Desks)
    {
        if(Value->Type!=EJson::Object)continue;
        auto Record=Value->AsObject();
        const FValues* Tabs=nullptr;
        FVector2D Pos,Size;
        if(!Record->TryGetArrayField(TEXT("tabs"),Tabs)||Tabs->Num()>180||
          !Record->TryGetStringField(TEXT("origin"),S)||!Pos.InitFromString(S)||Pos.ContainsNaN()||
          !Record->TryGetStringField(TEXT("size"),S)||!Size.InitFromString(S)||Size.ContainsNaN())continue;
        FTSAVWorkbenchImpl::FDesk Dest;FTab Focus;
        TMap<FString,FGroup> Groups;
        for(auto& Obj:*Tabs)
        {
            if(Obj->Type!=EJson::Object)continue;
            auto Row=Obj->AsObject();FString Key,Name;
            if(!Row->TryGetStringField(TEXT("key"),Key))continue;
            auto Find=[&](){return Impl->Find([&](FTab T){return Id(T)==Key;});};
            auto T=Find();
            if(!T)
            {
                if(Key.StartsWith(TEXT("ShowPlanner.")))Reopen(Key.Mid(12));
                else if(auto* A=Tools.Find(Key)){if(Impl->Execute)Impl->Execute(*A);}
                else if(FGuid Guid;FGuid::Parse(Key,Guid))
                    for(TActorIterator<AActor> It(PC->GetWorld());It;++It)
                        if(auto* I=It->FindComponentByClass<UTSAVSceneObjectComponent>();I&&I->ObjectId==Guid){Impl->Inspect(*It);break;}
                T=Find();
            }
            if(!T)continue;
            if(!Dest)
            {
                Dest=Impl->Owner(T);
                if(!Dest||Used.Contains(Dest->Id))Dest=Impl->Create(Pos);
                if(!Dest)break;
                Used.Add(Dest->Id);
            }
            FGroup G;
            if(Row->TryGetStringField(TEXT("group"),Name))
            {
                auto& Slot=Groups.FindOrAdd(Name);
                if(!Slot){Slot=MakeShared<FTabGroup>();Slot->Name=Name;Slot->Color=FLinearColor(.11,.33,.58);Row->TryGetBoolField(TEXT("closed"),Slot->Collapsed);}
                G=Slot;
            }
            Impl->Transfer(T,Dest,INDEX_NONE,G);++Count;
            bool Active=false;
            if(Row->TryGetBoolField(TEXT("focus"),Active)&&Active)Focus=T;
        }
        if(!Dest)continue;
        if(Focus)Impl->SetActive(Dest,Focus);
        if(auto W=Dest->Window.Pin())
        {
            FSlateRect R=FSlateApplication::Get().GetWorkArea(FSlateRect(Pos.X,Pos.Y,Pos.X+140,Pos.Y+80));
            Size.X=FMath::Clamp(Size.X,420.,FMath::Max(420.,double(R.Right-R.Left)));
            Size.Y=FMath::Clamp(Size.Y,280.,FMath::Max(280.,double(R.Bottom-R.Top)));
            Pos.X=FMath::Clamp(Pos.X,double(R.Left),FMath::Max(double(R.Left),R.Right-Size.X));
            Pos.Y=FMath::Clamp(Pos.Y,double(R.Top),FMath::Max(double(R.Top),R.Bottom-Size.Y));
            W->ReshapeWindow(Pos,Size);
        }
    }
    return Count;
}
