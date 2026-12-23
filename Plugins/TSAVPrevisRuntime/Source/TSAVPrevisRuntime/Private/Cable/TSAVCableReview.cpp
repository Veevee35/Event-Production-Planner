// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Cable/TSAVCableSubsystem.h"
#include "Components/LineBatchComponent.h"
#include "TSAVCableData.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "TSAVDMXFixture.h"
#include "TSAVPrevisRuntime.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

namespace TSAVCableReview
{
    static bool Verify(const FString& Body, const TArray<FString>& Keys, int32 Count, FVector Via)
    {
        TSharedPtr<FJsonObject> Plan;
        if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body),Plan)||!Plan)return false;
        const auto Cable=Plan->GetObjectField(TEXT("state"))->GetObjectField(TEXT("cable"));
        const auto& Ports=Cable->GetArrayField(TEXT("ports"));
        const auto& Runs=Cable->GetArrayField(TEXT("runs"));
        if(Ports.Num()!=4||Runs.Num()!=Count)return false;
        TMap<FString,FString> Devices;
        for(const auto& V:Ports)
        {
            auto P=V->AsObject();
            Devices.Add(P->GetStringField(TEXT("id")),P->GetStringField(TEXT("deviceId")));
        }
        FString Channel;
        for(int32 I=0;I<Count;++I)
        {
            auto Run=Runs[I]->AsObject();
            if(Run->GetObjectField(TEXT("from"))->GetStringField(TEXT("id"))!=Keys[I] ||
               Run->GetObjectField(TEXT("to"))->GetStringField(TEXT("id"))!=Keys[I+1])return false;
            const auto& Points=Run->GetArrayField(TEXT("via"));
            const auto& Lines=Run->GetArrayField(TEXT("cables"));
            if(Points.Num()!=(I==0?1:0)||Lines.Num()!=1)return false;
            auto Line=Lines[0]->AsObject();
            if(Line->GetStringField(TEXT("profile"))!=TEXT("dmx") ||
               Devices.FindRef(Line->GetStringField(TEXT("fromPortId")))!=Keys[I] ||
               Devices.FindRef(Line->GetStringField(TEXT("toPortId")))!=Keys[I+1])return false;
            if(I==0)
            {
                auto P=Points[0]->AsObject();
                if(!FVector(P->GetNumberField(TEXT("x")),P->GetNumberField(TEXT("y")),P->GetNumberField(TEXT("z"))).Equals(Via*.01,.001) ||
                   Line->GetStringField(TEXT("fromPort"))!=TEXT("Desk A"))return false;
                Channel=Line->GetStringField(TEXT("channel"));
            }
            if(Channel.IsEmpty()||Channel!=Line->GetStringField(TEXT("channel")))return false;
        }
        return true;
    }

    // Called with complete runs or immediately after a daisy-chain click, before a new bend.
    static bool CheckVisibility(UWorld* World,UTSAVProjectSubsystem* Doc)
    {
        auto* Planner=World->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>();
        auto* Cable=World->GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>();
        auto* Lines=FApp::CanEverRender()?World->GetLineBatcher(UWorld::ELineBatcherType::Foreground):nullptr;
        if(!Planner || !Cable || !Planner->IsCableOverlayVisible())return false;
        const auto Saved=Doc->PlanJson;
        const int32 Revision=Doc->PlanRevision;
        const auto Head=Cable->Head;
        const int32 StartLines=Lines?Lines->BatchedLines.Num():0;
        const int32 StartPoints=Lines?Lines->BatchedPoints.Num():0;
        Planner->ToggleOverlay();
        Cable->Render(Planner->IsCableOverlayVisible());
        if(Planner->IsCableOverlayVisible() || (Lines && (Lines->BatchedLines.Num()!=StartLines ||
            Lines->BatchedPoints.Num()!=StartPoints+(Head.IsValid()?1:0))))return false;
        Planner->ToggleOverlay();
        Cable->Render(Planner->IsCableOverlayVisible());
        return Planner->IsCableOverlayVisible() && Cable->Head==Head && Doc->PlanRevision==Revision &&
               Doc->PlanJson==Saved && (!Lines || Lines->BatchedLines.Num()>StartLines);
    }

    static bool CheckPreRuns(UWorld* World,UTSAVProjectSubsystem* Doc)
    {
        using namespace TSAVWire;
        auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
        auto* API=World->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>();
        for(bool Advanced:{false,true})
        {
            Doc->NewProject(TEXT("Stage-right cable practice"));
            FTSAVEventOptions Opt;
            Opt.Guests=96;
            Opt.bAdvanced=Advanced;
            if(Advanced)
            {
                Opt.Desk=ETSAVDeskPosition::HouseRight;
                Opt.FOH.bEnabled=true;
                Opt.Rig.bPerimeter=true;
                Opt.Truss.Motor=FTSAVF34Catalog::Motors()[1].Model;
                Opt.bDrape=Opt.Drape.bFlown=true;
                Opt.Video.bUseFantekTowers=false;
                Opt.Video.bFlown=true;
            }
            FTSAVEventLayout Layout;
            FString Message;
            if(!FTSAVEventBuilder::Build(World,Opt,Layout,Message) || !CheckVisibility(World,Doc))return false;
            auto Read=[&]()->Obj
            {
                Obj Plan;
                if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Doc->PlanJson),Plan))return nullptr;
                return Child(Child(Plan,TEXT("state")),TEXT("cable"));
            };
            const auto Data=Read();
            const auto& Runs=List(Data,TEXT("runs"));
            TMap<FString,FString> Ports;
            TSet<FString> Devices,Profiles;
            auto Scene=API->Snapshot();
            for(const auto& Device:List(Scene,TEXT("devices")))Devices.Add(Text(AsObj(Device),TEXT("id")));
            for(const auto& Port:List(Data,TEXT("ports")))
                if(!Yes(AsObj(Port),TEXT("spare")))Ports.Add(Text(AsObj(Port),TEXT("id")),Text(AsObj(Port),TEXT("deviceId")));
            const double Wall=Layout.StageDepthCm*.5+Layout.UpstageCm-8;
            const double Right=-Layout.RoomWidthCm*.5+8;
            int32 Motors=0,DMX=0,PAFeeds=0;
            TSet<FString> PAMotors;
            for(const auto& Device:List(Scene,TEXT("devices")))
                if(Text(AsObj(Device),TEXT("key"))==TEXT("pa:chain-hoist")) PAMotors.Add(Text(AsObj(Device),TEXT("id")));
            bool Trunk=false;
            for(const auto& Value:Runs)
            {
                auto Run=AsObj(Value);
                if(List(Run,TEXT("cables")).Num()!=1)return false;
                auto Lead=AsObj(List(Run,TEXT("cables"))[0]);
                const FString Profile=Text(Lead,TEXT("profile"));
                Profiles.Add(Profile);
                if(Profile==TEXT("dmx"))++DMX;
                for(const auto* End:{TEXT("from"),TEXT("to")})
                {
                    const auto Device=Text(Child(Run,End),TEXT("id"));
                    if(Device.IsEmpty())continue;
                    const FString Port=Text(Lead,*(FString(End)+TEXT("PortId")));
                    if(!Devices.Contains(Device)||Ports.FindRef(Port)!=Device)return false;
                    Ports.Remove(Port);
                }
                const auto From=Child(Run,TEXT("from")),To=Child(Run,TEXT("to"));
                TArray<FVector> Points{ReadPt(From)};
                bool PreviousTracked=false;
                for(const auto& Via:List(Run,TEXT("via")))
                {
                    const auto Bend=AsObj(Via);
                    const FVector Point=ReadBend(Bend,0.,From,To,Points[0],ReadPt(To));
                    if(!Point.Equals(ReadPt(Bend),.001))return false;
                    // A tracked camera turn may initially coincide with the
                    // next bend. The rendered line omits that zero-length leg.
                    const bool Tracked=!Text(Bend,TEXT("follow")).IsEmpty();
                    if(!(Tracked||PreviousTracked)||!Point.Equals(Points.Last(),.001))Points.Add(Point);
                    PreviousTracked=Tracked;
                }
                Points.Add(ReadPt(To));
                for(int32 I=1;I<Points.Num();++I)
                {
                    const auto Delta=(Points[I]-Points[I-1]).GetAbs();
                    if(!Yes(Run,TEXT("jumper")) && (Delta.X>.001)+(Delta.Y>.001)+(Delta.Z>.001)!=1)return false;
                    if(Profile==TEXT("cat6")&&FMath::Abs(Points[I].Y-Right)<.01&&Delta.X>Layout.RoomDepthCm-20)Trunk=true;
                }
                if(Profile==TEXT("custom"))
                {
                    ++Motors;
                    if(PAMotors.Remove(Text(Child(Run,TEXT("to")),TEXT("id")))) ++PAFeeds;
                    if(Points.Num()<4||FMath::Abs(Points[1].X-Wall)>.01||Points[1].Y>=0||
                        Points[1].Z>.01||Points[2].Z<100||Points[2].Y>Points.Last().Y+.01)return false;
                }
            }
            if(!Trunk||!Ports.IsEmpty()||DMX!=Layout.Lights||(Advanced&&Motors<6)||!PAMotors.IsEmpty()||
                PAFeeds!=(Advanced?2:0))return false;
            for(const auto* Profile:{TEXT("xlr"),TEXT("cat6"),TEXT("dmx"),TEXT("sdi3"),TEXT("ac")})
                if(!Profiles.Contains(Profile))return false;
            if(!History->Undo()||List(Read(),TEXT("runs")).Num()!=0||List(Read(),TEXT("ports")).Num()!=0||
               !History->Redo()||List(Read(),TEXT("runs")).Num()!=Runs.Num())return false;
            const auto File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/
                (Advanced?TEXT("FOH-Cable-Practice.tsav"):TEXT("Quick-Cable.tsav")));
            if(!Doc->SaveProject(File)||!Doc->LoadProject(File)||List(Read(),TEXT("runs")).Num()!=Runs.Num())return false;
            UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PRERUN_PASS advanced=%d runs=%d dmx=%d motors=%d"),
                int32(Advanced),Runs.Num(),DMX,Motors);
        }
        Doc->NewProject(TEXT("Manual routing"));
        return true;
    }

    static bool Check(UWorld* World, ATSAVPlayerController* Player, UTSAVCableSubsystem* Cable)
    {
        auto* Doc=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        auto* Selection=Player->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
        if(!CheckPreRuns(World,Doc))return false;
        FTSAVEventOptions Opt; Opt.Guests=96;Opt.bAdvanced=true;Opt.bPreRunCables=false;
        FTSAVEventLayout Layout;FString Message;
        if(!FTSAVEventBuilder::Build(World,Opt,Layout,Message))return false;
        AActor* Desk=nullptr;
        for(TActorIterator<ATSAVEventScenery> It(World);It;++It)
            if(It->GetSettings().Kind==ETSAVEventPiece::ControlDesk){Desk=*It;break;}
        if(!Desk||!Selection->SelectActorFromOutliner(Desk))return false;
        TArray<AActor*> Nodes{Desk};
        for(TActorIterator<ATSAVDMXFixture> It(World);It && Nodes.Num()<3;++It)Nodes.Add(*It);
        if(Nodes.Num()!=3)return false;
        TArray<FString> Keys;
        for(auto* Node:Nodes)
        {
            auto* Tag=Node->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(!Tag||!Tag->ObjectId.IsValid())return false;
            Keys.Add(Tag->ObjectId.ToString());
        }
        Cable->Choose(Cable->Presets().IndexOfByPredicate([](const FTSAVWirePreset& P){return FString(P.Id)==TEXT("dmx");}));
        Cable->ConnectPort(Desk,TEXT("Desk A"),TEXT("XLR 5"),TEXT("out"));
        Cable->Start(Selection->GetPrimarySelection());
        if(!Cable->IsRouting()||Cable->Head.Get()!=Desk||!Cable->Ports(Desk).Contains(TEXT("Desk A")))return false;
        const FVector Via=Desk->GetActorLocation()+FVector(-100,270,0);
        Cable->Click(nullptr,Via,true);
        Cable->Hover(Nodes[1],Nodes[1]->GetActorLocation());
        Cable->Render(true);
        Cable->Click(Nodes[1],Nodes[1]->GetActorLocation(),false);
        Cable->Click(Nodes[2],Nodes[2]->GetActorLocation(),false);
        if(Cable->Head.Get()!=Nodes[2]||!Verify(Doc->PlanJson,Keys,2,Via)||!CheckVisibility(World,Doc))return false;
        Cable->Back();
        if(Cable->Head.Get()!=Nodes[1]||!Verify(Doc->PlanJson,Keys,1,Via))return false;
        Cable->Click(Nodes[2],Nodes[2]->GetActorLocation(),false);
        Cable->Finish();
        if(Cable->IsRouting()||Cable->Head.IsValid()||!Verify(Doc->PlanJson,Keys,2,Via))return false;
        const auto Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("CableReview.tsav"));
        if(!Doc->SaveProject(Path)||!Doc->LoadProject(Path)||!Verify(Doc->PlanJson,Keys,2,Via))return false;
        TArray<FString> Missing=Keys;
        for(TActorIterator<AActor> It(World);It;++It)
            if(auto* Tag=It->FindComponentByClass<UTSAVSceneObjectComponent>())Missing.Remove(Tag->ObjectId.ToString());
        if(!Missing.IsEmpty())return false;
        if(!CheckVisibility(World,Doc))return false;
        UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CABLE_VISIBILITY_PASS preRuns=1 manual=1 routing=1 reload=1"));
        Player->ViewFrom(Layout.ViewLocation,Layout.ViewTarget);
        Cable->Render(true);
        return true;
    }

    static FDelayedAutoRegisterHelper Run(EDelayedRegisterRunPhase::EndOfEngineInit, []{
        if(GIsEditor||!FApp::IsUnattended()||!FParse::Param(FCommandLine::Get(),TEXT("TSAVCableQA")))return;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frames=0](float) mutable
        {
            for(auto& Context:GEngine->GetWorldContexts())
            {
                auto* World=Context.World();
                if(!World||!World->IsGameWorld()||!World->HasBegunPlay()||!World->GetGameInstance())continue;
                auto* Player=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
                if(!Player||!Player->GetLocalPlayer())continue;
                auto* Cable=World->GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>();
                if(!Frames && !Check(World,Player,Cable))
                {
                    UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_CABLE_FAIL %s %s"),*Cable->Describe(),*Cable->Stats());
                    FPlatformMisc::RequestExit(false);return false;
                }
                if(FParse::Param(FCommandLine::Get(),TEXT("TSAVCableScreens"))&&FApp::CanEverRender())
                {
                    Cable->Render(true);
                    if(++Frames==45)FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Cable.png")),true,false);
                    if(Frames<65)return true;
                }
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CABLE_PASS %s"),*Cable->Stats());
                FPlatformMisc::RequestExit(false);return false;
            }
            return true;
        }));
    });
}
#endif
