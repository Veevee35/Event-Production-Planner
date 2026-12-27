// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Project/TSAVPlanningSubsystem.h"
#include "TSAVVariants.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Serialization/JsonSerializer.h"
#include "Core/TSAVUnits.h"
#include "Project/TSAVProjectSubsystem.h"
#include "TSAVPrevisRuntime.h"
#include "Cable/TSAVCableSubsystem.h"
#include "TSAVDMXFixture.h"
#include "Video/TSAVProjection.h"
#include "Audio/TSAVAudio.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVPlayerController.h"
#include "Scene/TSAVEventBuilder.h"
#include "UI/TSAVEquipmentWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/CommandLine.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"

namespace TSAVPlanReview
{
    static bool Setup(UWorld* W)
    {
        auto* Doc=W->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        auto* API=W->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>();
        FTSAVEventOptions Options; Options.bAdvanced=true;Options.Guests=96;
        Options.Video.PixelsX=192;Options.Video.PixelsY=96;Options.Video.WidthMm=609.6f;Options.Video.HeightMm=304.8f;
        FTSAVEventLayout Layout;FString Message;
        if(!FTSAVEventBuilder::Build(W,Options,Layout,Message))return false;
        Doc->SetProjectName(TEXT("Production check"));
        auto* Screen=W->SpawnActor<ATSAVProjection>(FVector(-180,0,290),FRotator(0,15,0));
        if(!Screen)return false;
        auto* Tag=UTSAVSceneObjectComponent::EnsureForActor(Screen);
        Tag->DisplayName=FText::FromString(TEXT("Projection test"));
        Tag->ObjectType=ETSAVObjectType::Video;
        FTSAVProjectionSpec P;P.Side=25;P.Rise=15;P.Projector=TEXT("Preview projector");
        for(bool Rear:{false,true})
        {
            P.bRear=Rear;
            if(!Screen->Configure(P))return false;
            if(!Screen->GetTransform().InverseTransformPosition(Screen->LensWorld()).Equals(FVector(Rear?548.64:-548.64,25,15),.02))return false;
        }
        P.Distance=-1;if(Screen->Configure(P))return false;
        P.Distance=548.64;P.bRear=false;Screen->Configure(P);
        Doc->PlanJson=TEXT("{\"state\":{\"inventory\":{\"list\":[]}},\"paths\":[]}");
        const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("PlanTest.tsav"));
        const auto OldSession=Doc->PlanSession;
        if(!Doc->SaveProject(Path)||!Doc->LoadProject(Path)||!Doc->PlanJson.Contains(TEXT("inventory"))||OldSession==Doc->PlanSession)return false;
        int32 N=0;for(TActorIterator<ATSAVProjection> S(W); S; ++S)
        {
            if(S->GetSpec().Projector!=P.Projector||!S->GetSpec().Lens().Equals(P.Lens(),.01))return false;
            ++N;
        }
        if(N!=1)return false;
        if(FParse::Param(FCommandLine::Get(),TEXT("TSAVVariantQA")))
        {
            const auto Session=Doc->PlanSession.ToString();
            auto Request=MakeShared<FJsonObject>(),Design=MakeShared<FJsonObject>();
            Request->SetStringField(TEXT("session"),Session);
            Request->SetNumberField(TEXT("revision"),Doc->PlanRevision);
            Request->SetStringField(TEXT("op"),TEXT("capture"));
            if(!TSAVVariants::Run(*API,*Doc,Request,Session,Design).IsEmpty() ||
               Design->GetArrayField(TEXT("items")).IsEmpty())return false;
            Design->SetStringField(TEXT("id"),TEXT("A"));
            const auto Previous=Doc->PlanJson;
            auto Plan=MakeShared<FJsonObject>(),State=MakeShared<FJsonObject>(),Engineering=MakeShared<FJsonObject>();
            Engineering->SetArrayField(TEXT("designs"),{MakeShared<FJsonValueObject>(Design)});
            State->SetObjectField(TEXT("engineering"),Engineering);
            Plan->SetObjectField(TEXT("state"),State);
            Doc->PlanJson.Reset();
            if(!FJsonSerializer::Serialize(Plan,TJsonWriterFactory<>::Create(&Doc->PlanJson)))return false;
            for(TActorIterator<ATSAVProjection> S(W);S;++S)S->AddActorWorldOffset(FVector(10,0,0));
            auto Fresh=MakeShared<FJsonObject>();
            if(!TSAVVariants::Run(*API,*Doc,Request,Session,Fresh).IsEmpty())return false;
            Request->SetStringField(TEXT("op"),TEXT("apply"));
            Request->SetStringField(TEXT("id"),TEXT("A"));
            Request->SetStringField(TEXT("basis"),Design->GetStringField(TEXT("basis")));
            if(TSAVVariants::Run(*API,*Doc,Request,Session,Fresh).IsEmpty())return false;
            Request->SetStringField(TEXT("basis"),Fresh->GetStringField(TEXT("basis")));
            const auto Issue=TSAVVariants::Run(*API,*Doc,Request,Session,Fresh);
            if(!Issue.IsEmpty()){UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("Variant failed %s"),*Issue);return false;}
            auto Correct=[W](double X)
            {
                int32 Found=0;
                for(TActorIterator<ATSAVProjection> S(W);S;++S)
                    if(!FMath::IsNearlyEqual(S->GetActorLocation().X,X,.01))return false;else ++Found;
                return Found==1;
            };
            auto* History=W->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
            if(!Correct(-180) || !History->Undo() || !Correct(-170) || !History->Redo() || !Correct(-180))return false;
            Doc->PlanJson=Previous;
            UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_VARIANTS_PASS"));
        }
        int Panels=0,PA=0,FOH=0,Seats=0,Coordinates=0;
        auto Snapshot=API->Snapshot();
        for(const auto& Data: Snapshot->GetArrayField(TEXT("devices")))
        {
            auto D=Data->AsObject();
            if(D->HasField(TEXT("seats")))
            {
                const auto& Points=D->GetArrayField(TEXT("seats"));
                if(Points.Num()!=3*D->GetIntegerField(TEXT("qty")))return false;
                Seats+=Points.Num()/3;
            }
            if(D->HasField(TEXT("panelGrid")))
            {
                const int32 Count=D->GetArrayField(TEXT("panelGrid")).Num();
                if(D->GetArrayField(TEXT("cabinetMap")).Num()!=9*Count ||
                   D->GetIntegerField(TEXT("tileWidth"))!=192 || D->GetIntegerField(TEXT("tileHeight"))!=96)return false;
                Coordinates+=Count;
            }
            if(D->GetStringField(TEXT("category"))==TEXT("FOH"))FOH++;
            if(D->GetStringField(TEXT("key")).StartsWith(TEXT("panel:")) && D->GetStringField(TEXT("model")).Contains(TEXT("192 x 96")))Panels+=D->GetIntegerField(TEXT("qty"));
            if(D->GetStringField(TEXT("category"))==TEXT("Audio"))PA+=D->GetIntegerField(TEXT("qty"));
        }
        UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PLAN_SCENE panels=%d pa=%d foh=%d"),Panels,PA,FOH);
        if(!FOH||!PA||Panels!=Options.Video.Columns*Options.Video.Rows*2)return false;
        if(Seats!=Options.Guests || Coordinates!=Panels)return false;
        UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PLANNER_GEOMETRY_PASS seats=%d cabinets=%d"),Seats,Coordinates);
        CastChecked<ATSAVPlayerController>(W->GetFirstPlayerController())->ViewFrom(Layout.ViewLocation,Layout.ViewTarget);
        return true;
    }
    static FDelayedAutoRegisterHelper Run(EDelayedRegisterRunPhase::EndOfEngineInit, []{
        if(GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerQA")))return;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step=0,Start=FPlatformTime::Seconds(),Tool=TWeakObjectPtr<UTSAVEquipmentWidget>()](float)mutable
        {
            UWorld* W=nullptr;
            for(auto& Context:GEngine->GetWorldContexts()) if(auto* Candidate=Context.World();Candidate && Candidate->IsGameWorld() && Candidate->HasBegunPlay() && Cast<ATSAVPlayerController>(Candidate->GetFirstPlayerController())) {W=Candidate;break;}
            if(!W||!W->GetGameInstance())return true;
            auto* Doc=W->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
            auto* API=W->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>();
            if(Step==0)
            {
                if(!Setup(W)){UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_PLANNER_FAIL"));FPlatformMisc::RequestExit(false);return false;}
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PLANNER_PASS"));
                if(FParse::Param(FCommandLine::Get(),TEXT("TSAVScheduleQA")))
                {
                    const FString Sample=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ScheduleQA/Production check.tsav"));
                    if(!Doc->SaveProject(Sample) || !Doc->SaveProject(Sample))
                    {
                        UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_SCHEDULE_SAVE_FAIL"));FPlatformMisc::RequestExit(false);return false;
                    }
                    API->OpenSchedule(true);
                }
                if(FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerWindowQA")))
                {
                    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PLAN_WINDOW %s"),*API->OpenPlanner(true,TEXT("power")));
                }
                if(FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerBridge")))
                {
                    auto URL=API->OpenPlanner(false);
                    if(!URL.StartsWith(TEXT("http://127.0.0.1:"))){UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_PLAN_SERVER_FAIL %s"),*URL);FPlatformMisc::RequestExit(false);return false;}
                    FFileHelper::SaveStringToFile(URL,*(FPaths::ProjectSavedDir()/TEXT("PlannerLocal.txt")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
                }
            }
            if(FParse::Param(FCommandLine::Get(),TEXT("TSAVScheduleQA")))
            {
                if(!Step)Step=1;
                const auto Folder=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Exports");
                if(FPlatformTime::Seconds()-Start<60. &&
                   (!IFileManager::Get().FileExists(*(Folder/TEXT("Event-schedule.ics"))) || ++Step<45))return true;
                if(API->CaptureWindow())UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SCHEDULE_CAPTURE"));
                FPlatformMisc::RequestExit(false);return false;
            }
            if(FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerBridge")))
            {
                ++Step;
                const auto Stop=FPaths::ProjectSavedDir()/TEXT("StopPlanner.txt");
                if(!IFileManager::Get().FileExists(*Stop)&&FPlatformTime::Seconds()-Start<400.)return true;
                const auto Plan=Doc->PlanJson;const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("PlanHttp.tsav"));
                if(Doc->IsDirty()&&Doc->SaveProject(File)&&Doc->LoadProject(File)&&Doc->PlanJson==Plan)
                    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PLANNER_ROUNDTRIP_PASS"));
            }
            else if(FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerWindowQA")))
            {
                if(!Doc->PlanJson.Contains(TEXT("\"windowTest\":true")))
                {
                    ++Step;
                    if(FPlatformTime::Seconds()-Start<70.)return true;
                    UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_WINDOW_NO_RESPONSE"));
                }
                else
                {
                    const bool WireTest=FParse::Param(FCommandLine::Get(),TEXT("TSAVWireMapQA"));
                    if(Step>=0)
                    {
                        if(WireTest)
                        {
                            AActor* Desk=nullptr;
                            for(TActorIterator<ATSAVEventScenery> It(W);It;++It)
                                if(It->GetSettings().Kind==ETSAVEventPiece::ControlDesk){Desk=*It;break;}
                            if(!Desk){UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_MAP_NO_FOH"));FPlatformMisc::RequestExit(false);return false;}
                            auto* Cable=W->GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>();
                            Cable->Choose(Cable->Presets().IndexOfByPredicate([](const FTSAVWirePreset& P){return FString(P.Id)==TEXT("dmx");}));
                            Cable->ConnectPort(Desk,TEXT("Universe 1"),TEXT("XLR 5"),TEXT("out"));
                            Cable->Start(Desk);
                            Cable->bFloor=true;
                            Cable->Click(nullptr,Desk->GetActorLocation()+FVector(-80,450,0),true);
                            TActorIterator<ATSAVDMXFixture> Light(W);
                            if(Light)
                            {
                                Cable->Click(nullptr,FVector(Light->GetActorLocation().X,Desk->GetActorLocation().Y+450,0),true);
                                Cable->Click(*Light,Light->GetActorLocation(),false);++Light;Cable->bFloor=false;
                                if(Light)Cable->Click(*Light,Light->GetActorLocation(),false);
                            }
                            Cable->Finish();
                            API->OpenPlanner(true,TEXT("cable"));
                        }
                        else API->OpenPlanner();
                        Step=-42;
                    }
                    if(WireTest&&!Doc->PlanJson.Contains(TEXT("\"mapTest\":true")))
                    {
                        if(FPlatformTime::Seconds()-Start<64.)return true;
                        UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_MAP_NO_RESPONSE"));
                        FPlatformMisc::RequestExit(false);return false;
                    }
                    // Exercise both directions with a populated cable map open in the real embedded planner.
                    if(WireTest && FParse::Param(FCommandLine::Get(),TEXT("TSAVUnitWindowQA")))
                    {
                        if(Step==-42){TSAVUnits::SetFeet(false);Step=-41;return true;}
                        if(Step==-41 || Step==-40)
                        {
                            if(!Doc->PlanJson.Contains(Step==-41?TEXT("\"metricSeen\":true"):TEXT("\"imperialSeen\":true")))
                            {
                                if(FPlatformTime::Seconds()-Start<80.)return true;
                                UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_UNIT_WINDOW_FAIL step=%d"),Step);
                                FPlatformMisc::RequestExit(false);return false;
                            }
                            if(Step==-41){TSAVUnits::SetFeet(true);Step=-40;return true;}
                            UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_UNIT_WINDOW_PASS cable map and labels switched twice"));
                        }
                    }
                    if(++Step<0)return true;
                    const bool Captured=API->CaptureWindow();
                    if(WireTest&&Captured){UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_MAP_PASS"));}
                    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PLANNER_WINDOW_PASS capture=%d"),Captured);
                }
            }
            else if(FParse::Param(FCommandLine::Get(),TEXT("TSAVEquipmentScreens")))
            {
                if(FScreenshotRequest::IsScreenshotRequested())return true;
                if(Step==12)
                {
                    auto* Player=CastChecked<ATSAVPlayerController>(W->GetFirstPlayerController());
                    Player->ViewFrom(FVector(-1140,550,480),FVector(-410,-40,258));
                }
                if(Step==17) FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Throw.png")),true,false);
                if(Step==10) FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ProjectionRoom.png")),true,false);
                if(Step==20||Step==80)
                {
                    if(Tool.IsValid())Tool->RemoveFromParent();
                    Tool=CreateWidget<UTSAVEquipmentWidget>(W->GetFirstPlayerController());
                    Tool->bProjection=Step==20;
                    Tool->AddToViewport(300);
                }
                if(Step==48||Step==108)FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/(Step==48?TEXT("Projection.png"):TEXT("AudioTool.png"))),true,false);
                if(++Step<120)return true;
            }
            FPlatformMisc::RequestExit(false);return false;
        }),.01f);
    });
}
#endif
