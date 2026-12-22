// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Workbench/TSAVWorkbench.h"
#include "Core/TSAVUnits.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "Stage/TSAVStage.h"
#include "TSAVPrevisRuntime.h"
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVLightConsoleWidget.h"
#include "Lighting/TSAVHouseLights.h"
#include "Scene/TSAVEventBuilder.h"
#include "UI/TSAVStageWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVWorkbenchReview
{
    static bool PressButton(const TSharedRef<SWidget>& Node,const TCHAR* Prefix)
    {
        if(!Node->GetVisibility().IsVisible())return false;
        if(Node->GetType()==TEXT("SButton"))
        {
            auto Button=StaticCastSharedRef<SButton>(Node);
            const auto Content=Button->GetContent();
            if(Content->GetType()==TEXT("STextBlock") &&
                StaticCastSharedRef<STextBlock>(Content)->GetText().ToString().StartsWith(Prefix))
            {
                Button->SimulateClick();
                return true;
            }
        }
        if(auto* Children=Node->GetChildren())
            for(int32 I=0;I<Children->Num();++I)if(PressButton(Children->GetChildAt(I),Prefix))return true;
        return false;
    }
    static bool Fail(const TCHAR* Failure)
    {
        UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_WORKBENCH_FAIL %s"),Failure);
        FPlatformMisc::RequestExit(false);return false;
    }
    static FDelayedAutoRegisterHelper Run(EDelayedRegisterRunPhase::EndOfEngineInit, []{
        const bool bPatchOnly=FParse::Param(FCommandLine::Get(),TEXT("TSAVPatchQA"));
        if(GIsEditor || !FApp::IsUnattended() || (!bPatchOnly && !FParse::Param(FCommandLine::Get(),TEXT("TSAVWorkbenchQA"))))return;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
            [bPatchOnly,Step=0,Waiting=0,First=TWeakObjectPtr<ATSAVStage>(),Second=TWeakObjectPtr<ATSAVStage>(),Tool=TWeakObjectPtr<UTSAVStageWidget>()](float)mutable
        {
            auto* World=GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
            if(!World || !World->HasBegunPlay())return true;
            auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
            if(!PC || !PC->GetLocalPlayer())return true;
            TArray<UUserWidget*> Widgets;
            UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
            FTSAVWorkbench* Bench=Widgets.Num()?CastChecked<UTSAVMainWidget>(Widgets[0])->GetWorkbench():nullptr;
            if(!Bench)return ++Waiting<80 ? true : Fail(TEXT("No active workspace"));
            auto* Sel=PC->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
            auto* Cmds=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
            if(!Sel||!Cmds)return Fail(TEXT("No selection subsystem"));
            auto File=[](const TCHAR* Name){return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/Name);};
            if(bPatchOnly)
            {
                if(Step==0)Bench->TestAction(ETSAVMenuAction::OpenLightConsole);
                if(Step==8)
                {
                    TArray<UUserWidget*> Desks;
                    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Desks,UTSAVLightConsoleWidget::StaticClass(),false);
                    if(Desks.Num()!=1 || !PressButton(Desks[0]->TakeWidget(),TEXT("Patch")))return Fail(TEXT("Console Patch button"));
                }
                if(Step==12 && !CastChecked<UTSAVMainWidget>(Widgets[0])->ReviewLightPatch())return Fail(TEXT("Patch editor"));
                if(Step==20)
                {
                    if(!Bench->Capture(File(TEXT("LightPatch.png"))))return Fail(TEXT("Patch capture"));
                    Bench->TestAction(ETSAVMenuAction::OpenLightConsole);
                }
                if(Step==36)
                {
                    if(!Bench->Capture(File(TEXT("LightConsole.png"))))return Fail(TEXT("Console capture"));
                    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PATCH_WINDOW_PASS button=1 map=1 console=1"));
                    FPlatformMisc::RequestExit(false);
                    return false;
                }
                ++Step;
                return true;
            }
            if(Step==0)
            {
                First=World->SpawnActor<ATSAVStage>(FVector::ZeroVector,FRotator::ZeroRotator);
                Second=World->SpawnActor<ATSAVStage>(FVector(-1500,0,0),FRotator::ZeroRotator);
                if(!First.IsValid()||!Second.IsValid()||!First->Configure(FTSAVStageSpec{})||!Second->Configure(FTSAVStageSpec{}))return Fail(TEXT("Stage setup"));
                First->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName=FText::FromString(TEXT("Main stage"));
                Second->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName=FText::FromString(TEXT("FOH platform"));
                Sel->SelectActorFromOutliner(First.Get());
                Sel->SelectActorFromOutliner(Second.Get());
                if(Bench->TabCount()!=2||!Bench->SelectTab(First.Get())||Sel->GetPrimarySelection()!=First.Get())
                    return Fail(TEXT("Selecting and restoring a tab"));
                Sel->ReplaceSelection({First.Get(),Second.Get()});
                if(!Bench->SelectTab(First.Get())||Sel->NumSelected()!=2||Sel->GetPrimarySelection()!=First.Get())
                    return Fail(TEXT("Retain selection while changing tabs"));
                FTransform Next=First->GetActorTransform();
                Next.AddToTranslation(FVector(15,20,0));
                if(!Cmds->SetSelectionTransform(First.Get(),Next,FText::FromString(TEXT("Move group")))||
                    !Second->GetActorLocation().Equals(FVector(-1485,20,0),.01)||!Cmds->Undo()||
                    !Second->GetActorLocation().Equals(FVector(-1500,0,0),.01))return Fail(TEXT("Group placement and undo"));
            }
            if(Step==18)
            {
                if(!Bench->Capture(File(TEXT("Inspector.png"))))return Fail(TEXT("Inspector capture"));
                if(!Bench->TestTear() || Sel->NumSelected()!=2)return Fail(TEXT("Drag object tab beyond strip"));
            }
            if(Step==24)
            {
                if(!Bench->Capture(File(TEXT("FloatingInspector.png")),true) || !Bench->TestReturn() ||
                    Sel->GetPrimarySelection()!=First.Get() || Sel->NumSelected()!=2)return Fail(TEXT("Reattach group inspector"));
                Bench->Quick();
            }
            if(Step==34)
            {
                if(!Bench->Capture(File(TEXT("QuickTools.png"))))return Fail(TEXT("Quick tools capture"));
                Tool=CreateWidget<UTSAVStageWidget>(PC);
                if(!Tool.IsValid())return Fail(TEXT("Create editor"));
                Tool->Editing=First.Get();
                if(!Bench->OpenTool(Tool.Get())||!Tool->GetParent())return Fail(TEXT("Attach editor to separate window"));
            }
            if(Step==50)
            {
                if(!Bench->Capture(File(TEXT("WorkbenchTool.png")))||!Tool.IsValid()||!Bench->HasTool(Tool.Get()))return Fail(TEXT("Editor capture"));
                if(!Bench->TestTear())return Fail(TEXT("Drag tool tab beyond strip"));
            }
            if(Step==58)
            {
                if(!Bench->HasTool(Tool.Get()) || !Tool->GetParent() || !Bench->TestReturn() ||
                    !Tool->GetParent() || !Bench->HasTool(Tool.Get()))return Fail(TEXT("Retain live UMG across docking"));
                Tool->RemoveFromParent();
            }
            if(Step==70)
            {
                if(Bench->HasTool())return Fail(TEXT("Return to inspector when editor closes"));
                Sel->SelectActorFromOutliner(First.Get());
                Bench->RemoveTab(Second.Get());
                if(Bench->TabCount()!=1||!IsValid(Second.Get()))return Fail(TEXT("Tab close must retain the scene actor"));
                Bench->ResetTabs();
                if(Bench->TabCount()!=0)return Fail(TEXT("Reset tabs"));
                Sel->SelectActorFromOutliner(First.Get());
                Bench->TestAction(ETSAVMenuAction::CableTool);
            }
            if(Step==86)
            {
                if(!Bench->HasTool()||!Bench->Capture(File(TEXT("Cable.png"))))return Fail(TEXT("Cable tool"));
                Bench->TestAction(ETSAVMenuAction::AddLEDWall);
            }
            if(Step==91)
            {
                if(!Bench->HasTool())return Fail(TEXT("LED tool before switching units"));
                const bool Before=TSAVUnits::Feet();
                Bench->TestAction(ETSAVMenuAction::ToggleUnits);
                if(TSAVUnits::Feet()==Before||!Bench->HasTool())return Fail(TEXT("App units action with live LED editor"));
            }
            if(Step==97)
            {
                if(!Bench->Capture(File(TEXT("LEDAlternate.png"))))return Fail(TEXT("LED editor alternate units"));
                Bench->TestAction(ETSAVMenuAction::ToggleUnits);
            }
            if(Step==102)
            {
                if(!Bench->HasTool()||!Bench->Capture(File(TEXT("LED.png"))))return Fail(TEXT("LED tool"));
                Bench->TestAction(ETSAVMenuAction::AddDMXFixture);
            }
            if(Step==118)
            {
                if(!Bench->HasTool()||!Bench->Capture(File(TEXT("Picker.png"))))return Fail(TEXT("Light picker"));
                Bench->CloseTool();
                Bench->TestAction(ETSAVMenuAction::AddSpotLight);
            }
            if(Step==134)
            {
                if(!PC->GetLightPanel()||!PC->GetLightPanel()->IsOpen()||!Bench->Capture(File(TEXT("Light.png"))))return Fail(TEXT("Light inspector"));
                Bench->TestAction(ETSAVMenuAction::AudioTool);
            }
            if(Step==150)
            {
                if(!Bench->HasTool()||!Bench->Capture(File(TEXT("Audio.png"))))return Fail(TEXT("Audio tool"));
                Bench->TestAction(ETSAVMenuAction::AddDrape);
            }
            if(Step==166)
            {
                if(!Bench->HasTool()||!Bench->Capture(File(TEXT("Drape.png"))))return Fail(TEXT("Drape tool"));
                Bench->TestAction(ETSAVMenuAction::AddFOH);
            }
            if(Step==182)
            {
                if(!Bench->HasTool()||!Bench->Capture(File(TEXT("FOH.png"))))return Fail(TEXT("FOH tool"));
                if(FParse::Param(FCommandLine::Get(),TEXT("TSAVHousePanel")))
                {
                    auto* Hall=World->SpawnActor<ATSAVEventScenery>();
                    FTSAVEventPieceSettings Room;
                    Room.Depth=3657.6f;
                    Room.Width=2438.4f;
                    Room.Height=609.6f;
                    if(!Hall || !Hall->Configure(Room))return Fail(TEXT("House light room setup"));
                    World->GetSubsystem<UTSAVHouseLights>()->RefreshRoom();
                }
                Bench->TestAction(ETSAVMenuAction::AddSpotLight);
                Bench->TestAction(ETSAVMenuAction::OpenLightConsole);
            }
            // The house fader test needs a continuously painted console while it drags.
            const bool bCheckAim=!FParse::Param(FCommandLine::Get(),TEXT("TSAVHousePanel"));
            if(bCheckAim && Step==183)
            {
                Bench->TestAction(ETSAVMenuAction::OpenLightPatch);
                if(!CastChecked<UTSAVMainWidget>(Widgets[0])->ReviewLightPatch())return Fail(TEXT("Patch editor"));
            }
            if(bCheckAim && Step==188)
            {
                if(!Bench->Capture(File(TEXT("LightPatch.png"))))return Fail(TEXT("Patch capture"));
                Bench->CloseTool();
                Bench->TestAction(ETSAVMenuAction::OpenLightConsole);
            }
            if(Step==196)
            {
                if(!Bench->Capture(File(TEXT("LightConsole.png"))) || !Bench->TestTear())return Fail(TEXT("Float light console"));
            }
            if(!bCheckAim && Step==191)
            {
                auto* Grid=World->GetSubsystem<UTSAVHouseLights>();
                const auto Before=Grid->GetSettings();
                Bench->TestAction(ETSAVMenuAction::HouseDim);
                if(Grid->GetSettings().Master!=.08f || !Grid->IsActive())return Fail(TEXT("House dim"));
                Bench->TestAction(ETSAVMenuAction::HouseBright);
                if(Grid->GetSettings()!=Before)return Fail(TEXT("House up changed zones"));
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_SHORTCUTS_PASS dim=1 up=1"));
            }
            if(bCheckAim && (Step==192 || Step==202))
            {
                UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVLightConsoleWidget::StaticClass(),false);
                if(Widgets.Num()!=1 || !PressButton(Widgets[0]->TakeWidget(),TEXT("Aim ")))return Fail(TEXT("Console Aim in 3D button"));
                auto* Panel=PC->GetAimPanel();
                if(!Panel || Panel==PC->GetLightPanel() || Panel->AimTargets()!=Sel->GetSelectedActors())
                    return Fail(TEXT("Console viewport input handoff"));
            }
            if(bCheckAim && (Step==194 || Step==204))
            {
                if(!PC->GetAimPanel())return Fail(TEXT("Console aim lost while active"));
                PC->GetAimPanel()->CancelAim();
            }
            if(Step==204)
            {
                if(bCheckAim)UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONSOLE_AIM_WINDOW_PASS docked=1 detached=1"));
                Bench->TestAction(ETSAVMenuAction::AddCamera);
                Bench->TestAction(ETSAVMenuAction::AddCamera);
                Bench->TestAction(ETSAVMenuAction::SelectSwitcher);
            }
            if(Step==215)
            {
                if(!Bench->Capture(File(TEXT("VideoSwitcher.png"))) || !Bench->TestTear())return Fail(TEXT("Float video switcher"));
            }
            if(Step==230)
            {
                if(!Bench->Capture(File(TEXT("FloatingVideo.png")),true) || !Bench->TestWindows(0))return Fail(TEXT("Multiple tool windows"));
            }
            if(Step==239 && !Bench->TestWindows(1))return Fail(TEXT("Drag between tool windows"));
            if(Step==249 && !Bench->TestWindows(2))return Fail(TEXT("Reorder by dragging in a secondary window"));
            if(Step==250 && !Bench->TestGroups(0))return Fail(TEXT("Create and collapse a tab group"));
            if(Step==255)
            {
                if(!Bench->TestGroups(1))return Fail(TEXT("Drag onto a collapsed group, reopen and ungroup"));
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_TAB_GROUPS_PASS cursor=1 drag=1 collapse=1 reopen=1 ungroup=1"));
            }
            if(Step==260 && !Bench->TestWindows(3))return Fail(TEXT("Open another tool in the empty window"));
            if(Step==270)
            {
                if(!Bench->TestWindows(4))return Fail(TEXT("Append by dropping over exposed workspace content"));
                if(!Bench->TestReturn() || !Bench->TestReturn())return Fail(TEXT("Rejoin tool windows"));
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_MULTIWINDOW_PASS transfer=1 reorder=1 tools=1 rejoin=1 overlap=1"));
                Bench->ResetTabs();
                if(Bench->HasTool())return Fail(TEXT("Reset retained tools"));
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_TEAR_OFF_PASS gesture=1 group=1 reattach=1 multiple=1"));
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WORKBENCH_PASS tabs=2 multiselect=2 undo=1 quick=1 rehost=1 detach=1 cable=1 led=1 picker=1 light=1 audio=1 drape=1 foh=1"));
                FPlatformMisc::RequestExit(false);return false;
            }
            ++Step;return true;
        }),.025f);
    });
}
#endif
