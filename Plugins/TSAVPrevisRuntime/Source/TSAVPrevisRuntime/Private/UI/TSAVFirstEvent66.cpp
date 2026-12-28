// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVFirstEvent66.h"
#include "UI/TSAVEventWidget.h"
#include "UI/TSAVLightGuide67.h"
#include "UI/TSAVSwitcherWidget.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVMenuButton.h"
#include "UI/TSAVProjectBrowserWidget.h"
#include "Project/TSAVOpening66.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Video/TSAVScreens66.h"
#include "Timeline/TSAVTimeline.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "TSAVPrevisRuntime.h"
#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#endif

namespace TSAVFirstEvent66
{
    namespace D=TSAVDialog;
    namespace Show=TSAVOpening66;
    static TWeakPtr<class SCoach> Current;
    static constexpr int32 Last=7;

    class SCoach final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SCoach) {}
        SLATE_END_ARGS()
        TWeakObjectPtr<APlayerController> Player;
        TWeakObjectPtr<UGameViewportClient> Viewport;
        TSharedPtr<SVerticalBox> Body;
        TSharedPtr<SScrollBox> Scroller;
        FGuid Session;
        int32 Step=0;
        bool Running=false, Testing=false, Compact=false, Started=false;
        bool Problem=false, HidCables=false, Paused=false;
        FString Note;
        bool InDesk=false;

        UWorld* Room() const { return Player.IsValid() ? Player->GetWorld() : nullptr; }
        UTSAVProjectSubsystem* Project() const
        {
            auto* GI=Room() ? Room()->GetGameInstance() : nullptr;
            return GI ? GI->GetSubsystem<UTSAVProjectSubsystem>() : nullptr;
        }
        void Construct(const FArguments&,APlayerController* PC)
        {
            Player=PC;
            Viewport=Room()->GetGameViewport();
            if(auto* Doc=Project()) Session=Doc->PlanSession;
            SetVisibility(EVisibility::SelfHitTestInvisible);
            Render();
        }
        TSharedRef<SWidget> Copy(const FString& Value,int Size=11,FLinearColor Tint=D::Label,bool Bold=false)
        {
            return SNew(STextBlock).Text(FText::FromString(Value)).AutoWrapText(true).WrapTextAt(278.f)
                .ColorAndOpacity(Tint).Font(FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size));
        }
        TSharedRef<SWidget> Button(const FString& Name,TFunction<void()> Fn,bool Primary=false,bool Usable=true)
        {
            return SNew(SButton).ButtonStyle(D::ButtonStyle()).ContentPadding(FMargin(5,8)).HAlign(HAlign_Center)
                .ButtonColorAndOpacity(Primary?D::Action:D::Surface).IsEnabled(Usable)
                .OnClicked_Lambda([this,Fn]{
                    if (Current.Pin().Get()==this && Room() && Project() && Session==Project()->PlanSession) Fn();
                    return FReply::Handled();
                })[SNew(STextBlock).Text(FText::FromString(Name)).ColorAndOpacity(D::Label).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))];
        }
        void Add(TSharedRef<SWidget> Item,int Spacing=8)
        {
            Body->AddSlot().AutoHeight().Padding(0,0,0,Spacing)[Item];
        }
        void Pair(const FString& A,TFunction<void()> Left,const FString& B,TFunction<void()> Right)
        {
            Add(SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,3,0)[Button(A,Left)]
                +SHorizontalBox::Slot().FillWidth(1).Padding(3,0,0,0)[Button(B,Right)]);
        }
        void Stop()
        {
            if (Started && Room() && Project() && Project()->PlanSession==Session)
            {
                if (Running) if(auto* T=Room()->GetSubsystem<UTSAVTimeline>()) T->Pause();
                if (Testing) TSAVScreens66::Restore(Room());
            }
            Running=Testing=false;
        }
        void SetCables(bool Visible)
        {
            auto* Planner=Room() && Room()->GetGameInstance()?Room()->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>():nullptr;
            if (!Planner || Planner->IsCableOverlayVisible()==Visible) return;
            TArray<UUserWidget*> All;
            UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Room(),All,UTSAVMainWidget::StaticClass(),true);
            if (All.IsEmpty()) Planner->ToggleOverlay();
            else CastChecked<UTSAVMainWidget>(All[0])->LightingAction(ETSAVMenuAction::CableOverlay);
            HidCables=!Visible;
        }
        void Close()
        {
            Stop();
            if (HidCables) SetCables(true);
            auto Keep=SharedThis(this);
            if (Current.Pin().Get()==this) Current.Reset();
            if (Viewport.IsValid()) Viewport->RemoveViewportWidgetContent(Keep);
        }
        void File(ETSAVProjectAction Action)
        {
            auto PC=Player;
            Close();
            UTSAVProjectBrowserWidget::Open(PC.Get(),Action,FSimpleDelegate::CreateLambda([PC,Action]{
                if (Action==ETSAVProjectAction::New && PC.IsValid()) Open(PC.Get());
            }));
        }
        void Tool(ETSAVMenuAction Action)
        {
            TArray<UUserWidget*> All;
            UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Room(),All,UTSAVMainWidget::StaticClass(),true);
            if (All.IsEmpty()) return;
            Close();
            CastChecked<UTSAVMainWidget>(All[0])->LightingAction(Action);
        }
        bool SameSession() const
        {
            return Current.Pin().Get()==this && Room() && Project() && Project()->PlanSession==Session;
        }
        void Start()
        {
            if (!Show::IsOpening(Room()))
            {
                auto PC=Player;
                Close();
                Open(PC.Get());
                return;
            }
            if (!Show::Recall(Room(),0,false,Note))
            {
                Problem=true;
                Render();
                return;
            }
            Session=Project()->PlanSession;
            Started=true;
            SetCables(false);
            Jump(1);
        }
        void ReturnTo(int32 Index)
        {
            if (!SameSession() || !Show::IsOpening(Room())) return;
            InDesk=false;
            Jump(Index);
            if (Step==5 && !Problem) Show::View(Room(),1);
        }
        void Desk(bool Switch)
        {
            if (!SameSession() || !Started) return;
            Cue(0);
            if (Problem) return;
            Compact=false;
            Show::View(Room(),1);
            // Retain the project session and cable overlay preference, with
            // no coach hit targets while a native desk has control.
            InDesk=true;
            ChildSlot[SNullWidget::NullWidget];
            TWeakPtr<SCoach> Weak=SharedThis(this);
            const auto Back=FSimpleDelegate::CreateLambda([Weak,Switch]{
                if (auto C=Weak.Pin(); C && C->SameSession())
                {
                    if (Switch) C->Desk(false);
                    else C->ReturnTo(4);
                }
            });
            const auto Next=FSimpleDelegate::CreateLambda([Weak,Switch]{
                if (auto C=Weak.Pin(); C && C->SameSession())
                {
                    if (Switch) C->ReturnTo(5);
                    else C->Desk(true);
                }
            });
            const bool Opened=Switch ?
                UTSAVSwitcherWidget::StartOpeningGuide(Player.Get(),Next,Back):
                TSAVLightGuide67::Open(Player.Get(),Back,Next);
            if (!Opened)
            {
                ReturnTo(4);
                Problem=true;
                Note=TEXT("Close other panels and retry the guided desk. Check that this show still has its lighting and switcher.");
            }
        }
        void NextStep()
        {
            if (Step==Last) Close();
            else if (Step==4) Desk(false);
            else Jump(Step+1);
        }
        void Cue(double Seconds,bool Play=false)
        {
            Stop();
            Paused=false;
            Problem=!Show::Recall(Room(),Seconds,Play,Note);
            Running=!Problem && Play;
        }
        void Jump(int32 Index)
        {
            if (!Started) return;
            Stop();
            Step=FMath::Clamp(Index,0,Last);
            Note.Reset();
            Problem=false;
            if (Step>0)
            {
                Cue(Step==7?16.:Step==5?4.:0.);
                if (!Problem) Show::View(Room(),Step==1?3:Step==2?2:1);
            }
            Render();
        }
        void Test(bool Ports)
        {
            const int32 Count=TSAVScreens66::ShowAll(Room(),Ports);
            Testing=Count>0;
            Problem=!Testing;
            Note=FString::Printf(TEXT("%s  /  %d screens"),Ports?TEXT("LED port map"):TEXT("Screen ID"),Count);
        }
        void Palette(int32 Index)
        {
            Problem=!Show::SetPalette(Room(),Index,Note);
        }
        void Transport()
        {
            if (Running) { Cue(Show::Position(Room())); Paused=!Problem; }
            else if (Paused) Cue(Show::Position(Room()),true);
            else Cue(Step==5 ? 4. : 0.,true);
            Render();
        }
        virtual void Tick(const FGeometry& Geo,const double Time,const float Delta) override
        {
            SCompoundWidget::Tick(Geo,Time,Delta);
            if (!Room() || !Project() || Project()->PlanSession!=Session || (Started && !Show::IsOpening(Room())))
            { Close(); return; }
            if (InDesk) return;
            if (Running && (!Show::Playing(Room()) || Show::Position(Room())>=20.))
            {
                Cue(FMath::Min(20.,Show::Position(Room())));
                Render();
            }
        }
        FText Clock() const
        {
            const double T=Show::Position(Room());
            return FText::FromString(FString::Printf(TEXT("%04.1f s   /   %s"),T,
                T<4.?TEXT("Doors open"):T<16.?TEXT("Host walk-on"):TEXT("At the lectern")));
        }
        void Render()
        {
            static const TCHAR* Titles[]={
                TEXT("Your first corporate show"),TEXT("Check the 500 seats"),TEXT("Find the host's mark"),TEXT("Check the screens"),
                TEXT("Set up Light Show"),TEXT("Cue the entrance"),TEXT("Run the opening"),TEXT("Make this show yours")};
            auto Panel=SNew(SVerticalBox);
            auto Header=SNew(SHorizontalBox);
            Header->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Copy(FString::Printf(TEXT("SHOW   /   %d OF 8"),Step+1),10,D::Accent,true)];
            Header->AddSlot().AutoWidth().Padding(0,0,5,0)[Button(Compact?TEXT("Expand"):TEXT("Hide"),[this]{Compact=!Compact;Render();})];
            Header->AddSlot().AutoWidth()[Button(TEXT("Exit"),[this]{Close();})];
            Panel->AddSlot().AutoHeight()[Header];
            if (!Compact)
            {
                auto Steps=SNew(SHorizontalBox);
                for (int32 I=0;I<=Last;++I)
                    Steps->AddSlot().FillWidth(1).Padding(1,0)[Button(FString::FromInt(I+1),[this,I]{Jump(I);},Step==I,Started || I==0)];
                Panel->AddSlot().AutoHeight().Padding(0,10,0,11)[Steps];
                Panel->AddSlot().FillHeight(1)[SAssignNew(Scroller,SScrollBox)
                    +SScrollBox::Slot()[SAssignNew(Body,SVerticalBox)]];
                Add(Copy(Titles[Step],17,D::Label,true),10);
                switch (Step)
                {
                case 0:
                {
                    const bool Resume=Show::IsOpening(Room());
                    Add(Copy(TEXT("Follow the highlighted controls in Advanced Start, program the walk-on in Light Show, then cut the cameras in the switcher.")));
                    Add(Copy(TEXT("In a saved opening you can revisit the desks or go straight to rehearsal. Start a new project to repeat the room setup."),11,D::Muted));
                    Add(Copy(TEXT("Private rehearsal locks external outputs for this session. Review Outputs before going live."),10,D::WarmAccent,true));
                    FString Why;
                    if (Resume || Show::CanBuild(Room(),Why))
                        Add(Button(Resume?TEXT("Resume this room"):TEXT("Guide me through Advanced Start"),[this]{Start();},true));
                    else
                    {
                        Add(Copy(Why,11,D::WarmAccent));
                        Add(Button(TEXT("New project..."),[this]{File(ETSAVProjectAction::New);},true));
                    }
                    break;
                }
                case 1:
                    Add(Copy(TEXT("Theatre seating means rows of chairs facing the stage. Follow an aisle from the back of the room to the front. Notice where it crosses the other aisles.")));
                    Pair(TEXT("Overhead"),[this]{Show::View(Room(),3);},TEXT("Whole room"),[this]{Show::View(Room(),0);});
                    Add(Button(TEXT("Sit in the audience"),[this]{Show::View(Room(),1);},true));
                    Add(Copy(TEXT("Next, check the lectern and screens, then program the walk-on. To go straight to a desk, choose it below."),11,D::Muted));
                    Pair(TEXT("Light Show"),[this]{Desk(false);},TEXT("Switcher"),[this]{Desk(true);});
                    break;
                case 2:
                    Add(Copy(TEXT("The lectern and microphone mark the end of the walk. The stage is 40 ft wide and 20 ft deep. The host will enter from your left as you face it.")));
                    Pair(TEXT("See the lectern"),[this]{Show::View(Room(),2);},TEXT("Audience view"),[this]{Show::View(Room(),1);});
                    Add(Button(TEXT("Preview the host in place"),[this]{Cue(16);Show::View(Room(),2);},true));
                    Add(Copy(TEXT("Leave a clear path between the wing and the microphone."),11,D::Muted));
                    break;
                case 3:
                    Add(Copy(TEXT("Show the IDs. The two side screens share Program, the live picture. The backdrop has its own feed on Aux 1.")));
                    Pair(TEXT("Screen IDs"),[this]{Test(false);},TEXT("LED port maps"),[this]{Test(true);});
                    Add(Copy(TEXT("U identifies the processor, P the port and # the cabinet in the chain. Trace the arrows from gold. This is a preview of the wiring plan."),11,D::Muted));
                    Add(Button(TEXT("Restore show picture"),[this]{Cue(0);}));
                    Add(Copy(TEXT("For individual screens and more patterns, open the video switcher and choose Screens > Test patterns."),10,D::Accent));
                    break;
                case 4:
                    Add(Copy(TEXT("Before the opening, give guests a picture to look at while they find their seats. Choose a color to save it to the first lighting scene.")));
                    Add(Button(TEXT("Indigo   /   Cool welcome"),[this]{Palette(0);}));
                    Add(Button(TEXT("Amber   /   Warm welcome"),[this]{Palette(1);}));
                    Add(Button(TEXT("Teal   /   Fresh welcome"),[this]{Palette(2);}));
                    Add(Copy(TEXT("Open the lighting desk to edit the chase on cue 2 and check that it stops for cue 3. Then take the cameras in the switcher."),11,D::Muted));
                    Add(Button(TEXT("Guide me in Light Show"),[this]{Desk(false);},true));
                    Add(Button(TEXT("Go straight to the switcher"),[this]{Desk(true);}));
                    break;
                case 5:
                case 6:
                    Add(Copy(Step==5?TEXT("Play from the entrance. Watch the rear lights chase while the front lights hold the host. The effect clears at the lectern."):
                        TEXT("Play the whole 20-second sequence. All three departments follow the same clock. Hide the guide for a clearer view.")));
                    Add(Copy(TEXT("00 s   Holding graphic and preshow lights\n04 s   Wide camera, chase and walk-on music\n16 s   Close camera and speaker lighting"),10,D::Muted,true));
                    Add(Button(Running?TEXT("Pause"):Paused?TEXT("Resume"):Step==5?TEXT("Play entrance"):TEXT("Play opening"),[this]{Transport();},true));
                    Pair(TEXT("Host at 10 s"),[this]{Cue(10);Render();},TEXT("Podium at 16 s"),[this]{Cue(16);Render();});
                    Add(Button(TEXT("Reset to preshow"),[this]{Cue(0);Render();}));
                    Pair(TEXT("Light Show"),[this]{Desk(false);},TEXT("Switcher"),[this]{Desk(true);});
                    break;
                case 7:
                    Add(Copy(TEXT("You have a working event. Save it with a name you recognize. Reopen it and choose Build > First event to rehearse again.")));
                    Add(Button(TEXT("Save a copy"),[this]{File(ETSAVProjectAction::SaveAs);},true));
                    Add(Copy(TEXT("Ready to make changes? The timeline holds the host's path, lighting, music and camera cuts. These tools close the guide."),11,D::Muted));
                    Pair(TEXT("Timeline"),[this]{Tool(ETSAVMenuAction::OpenTimeline);},TEXT("Video switcher"),[this]{Tool(ETSAVMenuAction::SelectSwitcher);});
                    Add(Button(TEXT("More lessons in Show Planner"),[this]{Tool(ETSAVMenuAction::ShowPlanner);}));
                    break;
                }
                Panel->AddSlot().AutoHeight().Padding(0,4,0,8)[SNew(STextBlock).AutoWrapText(true)
                    .Text_Lambda([this]{return FText::FromString(Note);})
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
                    .ColorAndOpacity_Lambda([this]{return FSlateColor(Problem?D::WarmAccent:D::Muted);})];
            }
            if (Step==5 || Step==6)
                Panel->AddSlot().AutoHeight().Padding(0,6,0,6)[SNew(STextBlock).Text_Lambda([this]{return Clock();})
                    .ColorAndOpacity(D::Accent).Font(FCoreStyle::GetDefaultFontStyle("Bold",12))];
            if (!Compact && Step>0)
            {
                Panel->AddSlot().AutoHeight().Padding(0,6,0,0)[SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("Back"),[this]{if (Step==5) Desk(true); else Jump(Step-1);})]
                    +SHorizontalBox::Slot().FillWidth(1).Padding(5,0)[Button(TEXT("Skip"),[this]{Jump(Step+1);},false,Step<Last)]
                    +SHorizontalBox::Slot().FillWidth(1.4f)[Button(Step==Last?TEXT("Finish"):Step==4?TEXT("Light Show"):TEXT("Next"),[this]{NextStep();},true)]];
            }
            ChildSlot.HAlign(HAlign_Right).VAlign(Compact?VAlign_Top:VAlign_Fill).Padding(0,55,10,36)
            [SNew(SBox).WidthOverride(332).MaxDesiredHeight(624)
                [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(D::Panel).Padding(15)[Panel]]];
        }
    };

    void Open(APlayerController* PC)
    {
        if (!IsValid(PC) || !PC->GetWorld() || !PC->GetWorld()->GetGameViewport()) return;
        auto* World=PC->GetWorld();
        if (UTSAVSwitcherWidget::IsOpeningGuideOpen(World) || TSAVLightGuide67::IsOpen(World)) return;
        if (auto Existing=Current.Pin()) Existing->Close();
        FString Why;
        if (!Show::IsOpening(World) && Show::CanBuild(World,Why))
        {
            TWeakObjectPtr<APlayerController> Weak=PC;
            if (UTSAVEventWidget::Guide(PC,FSimpleDelegate::CreateLambda([Weak]{
                if (!Weak.IsValid() || !Show::IsOpening(Weak->GetWorld())) return;
                Open(Weak.Get());
                if (auto Coach=Current.Pin()) Coach->Start();
            }))) return;
        }
        auto Guide=SNew(SCoach,PC);
        Current=Guide;
        PC->GetWorld()->GetGameViewport()->AddViewportWidgetContent(Guide,165);
    }

#if !UE_BUILD_SHIPPING
    static FDelayedAutoRegisterHelper CoachTest(EDelayedRegisterRunPhase::EndOfEngineInit, []{
        if (GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVFirst66QA"))) return;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step=0,Frames=0](float) mutable {
            auto* W=GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
            if (!W || !W->HasBegunPlay() || !W->GetFirstPlayerController() ||
                FScreenshotRequest::IsScreenshotRequested() || ++Frames<12) return true;
            Frames=0;
            FString Error;
            const FString Base=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
            auto Capture=[&](const FString& Image){FScreenshotRequest::RequestScreenshot(Base/Image,true,false);};
            auto Fail=[&](const FString& What){
                UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_FIRST66_FAIL %d %s"),Step,*What);
                FPlatformMisc::RequestExit(false);
                return false;
            };
            if (Step==0)
            {
                TArray<UUserWidget*> Main;
                UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Main,UTSAVMainWidget::StaticClass(),true);
                if (Main.IsEmpty()) return true;
                CastChecked<UTSAVMainWidget>(Main[0])->LightingAction(ETSAVMenuAction::FirstEvent66);
                ++Step;
                return true;
            }
            if (Step<=9)
            {
                if (Step%2)
                {
                    if (!UTSAVEventWidget::ReviewGuide(Step/2,Error)) return Fail(TEXT("Advanced Start / ")+Error);
                }
                else
                {
                    const TCHAR* Shots[]={TEXT("Advanced67.png"),TEXT("Guests67.png"),TEXT("Stage67.png"),TEXT("Review67.png")};
                    Capture(Shots[(Step-2)/2]);
                }
                ++Step;
                return true;
            }
            auto Coach=Current.Pin();
            if (!Coach) return Fail(TEXT("Coach closed"));
            auto* Doc=Coach->Project();
            const FString File=Base/TEXT("OpeningReview.tsav");
            switch (Step)
            {
            case 10:
                if (!Coach->Started || Show::CanBuild(W,Error)) return Fail(Coach->Note);
                Coach->Jump(3); Coach->Jump(2); Coach->Jump(3); Coach->Test(false);
                if (!Coach->Testing) return Fail(Coach->Note);
                break;
            case 11: Capture(TEXT("Ids66.png")); break;
            case 12: Coach->Test(true); if (!Coach->Testing) return Fail(Coach->Note); break;
            case 13: Capture(TEXT("Patterns66.png")); break;
            case 14:
                Coach->NextStep();
                for (int32 I:{1,2,0}) {Coach->Palette(I); if (Coach->Problem) return Fail(Coach->Note);}
                Coach->NextStep();
                if (!TSAVLightGuide67::IsOpen(W)) return Fail(TEXT("Light Show did not open"));
                break;
            case 15: case 16: case 17: case 18: case 19:
                if (!TSAVLightGuide67::Review(W,Step-15)) return Fail(TEXT("Light Show controls"));
                break;
            case 20: Capture(TEXT("Chase67.png")); break;
            case 21: if (!TSAVLightGuide67::Review(W,5)) return Fail(TEXT("Save lighting cue")); break;
            case 22: Capture(TEXT("LightShow67.png")); break;
            case 23: case 24:
                if (!TSAVLightGuide67::Review(W,Step-17)) return Fail(TEXT("End the chase and open switcher"));
                break;
            case 25: case 26:
                if (!UTSAVSwitcherWidget::GuideCheck(Step-25,Error)) return Fail(TEXT("Switcher / ")+Error);
                break;
            case 27: Capture(TEXT("Switcher67.png")); break;
            case 28:
                if (!UTSAVSwitcherWidget::GuideCheck(2,Error)) return Fail(TEXT("Store tight / ")+Error);
                break;
            case 29:
                if (Coach->Step!=5 || Coach->InDesk) return Fail(TEXT("Return from switcher"));
                Coach->NextStep(); Coach->Transport();
                if (!Coach->Running) return Fail(Coach->Note);
                break;
            case 30:
                if (Show::Position(W)<6.4) return true;
                Capture(TEXT("Entrance67.png")); break;
            case 31:
                if (Show::Position(W)<9.5) return true;
                Capture(TEXT("Opening66.png")); break;
            case 32:
                if (Show::Position(W)<12.5) return true;
                Capture(TEXT("Crossing67.png")); break;
            case 33:
                if (Coach->Running) return true;
                if (Show::Position(W)<19.9 || Show::Playing(W)) return Fail(TEXT("Rehearsal length"));
                Coach->Jump(7);
                break;
            case 34: Capture(TEXT("Podium66.png")); break;
            case 35:
                if (!Show::Check(W,Error)) return Fail(Error);
                Coach->Close();
                if (!Doc->SaveProject(File) || !Doc->LoadProject(File)) return Fail(TEXT("Round trip"));
                Open(W->GetFirstPlayerController());
                break;
            case 36:
                Coach->Start(); Coach->Jump(7);
                if (!Coach->Started || !Show::Check(W,Error)) return Fail(Error+Coach->Note);
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_FIRST66_PASS Advanced Start, Light Show, switcher / %s"),*Error);
                FPlatformMisc::RequestExit(false);
                return false;
            }
            if (Coach->Problem) return Fail(Coach->Note);
            ++Step;
            return true;
        }));
    });
#endif
}
