// Copyright TSAV. All Rights Reserved.
#include "TSAVStudio65.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVSceneGenerator.h"
#include "Scene/TSAVCrowdGeometry.h"
#include "Timeline/TSAVTimeline.h"
#include "Video/TSAVCameraActor.h"
#include "CineCameraComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/LightComponent.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Misc/Base64.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/PlatformProcess.h"

namespace TSAVStudio65
{
    using JObject=TSharedRef<FJsonObject>;
    using Array=TArray<TSharedPtr<FJsonValue>>;
    static FString Text(JObject Req,const TCHAR* Field){FString V;Req->TryGetStringField(Field,V);return V;}
    static double N(JObject Req,const TCHAR* Field,double Fallback=0)
    {
        double V;
        return Req->TryGetNumberField(Field,V)&&FMath::IsFinite(V)?FMath::Clamp(V,-1000000.,1000000.):Fallback;
    }
    static void Finish(JObject Out,bool OK,FString Msg)
    {
        Out->SetStringField(TEXT("message"),Msg);Out->SetBoolField(TEXT("ok"),OK);
    }
    static JObject Camera(FString Name,FVector L,FRotator R,double Zoom)
    {
        auto J=MakeShared<FJsonObject>();
        J->SetStringField(TEXT("name"),Name);
        J->SetNumberField(TEXT("x"),L.X);J->SetNumberField(TEXT("y"),L.Y);J->SetNumberField(TEXT("z"),L.Z);
        J->SetNumberField(TEXT("yaw"),R.Yaw);J->SetNumberField(TEXT("pitch"),R.Pitch);
        J->SetNumberField(TEXT("fov"),Zoom);return J;
    }
    static bool Frame(UWorld* World,JObject Req,JObject Out)
    {
        if(!FApp::CanEverRender()||!World->GetFirstPlayerController())return false;
        int32 W=FMath::Clamp(int32(N(Req,TEXT("pixels"),960)),320,3840);
        int32 H=W*9/16;
        static TWeakObjectPtr<ASceneCapture2D> Last;
        auto* Shot=Last.Get();
        if(!Shot || Shot->GetWorld()!=World)
        {
            FActorSpawnParameters Params;Params.ObjectFlags=RF_Transient;
            Shot=World->SpawnActor<ASceneCapture2D>(Params);
            if(!Shot)return false;
            Last=Shot;
        }
        auto* C=Shot->GetCaptureComponent2D();
        C->bCaptureEveryFrame=false;C->bCaptureOnMovement=false;
        C->CaptureSource=ESceneCaptureSource::SCS_FinalColorLDR;
        C->FOVAngle=FMath::Clamp(N(Req,TEXT("fov"),60),10.,150.);
        C->PostProcessSettings.bOverride_AutoExposureMethod=true;
        C->PostProcessSettings.AutoExposureMethod=AEM_Manual;
        C->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure=true;
        C->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure=false;
        C->PostProcessSettings.bOverride_AutoExposureBias=true;
        C->PostProcessSettings.AutoExposureBias=FMath::Clamp(N(Req,TEXT("ev")),-12.,12.);
        C->SetWorldLocationAndRotation(FVector(N(Req,TEXT("x")),N(Req,TEXT("y")),N(Req,TEXT("z"))),
            FRotator(N(Req,TEXT("pitch")),N(Req,TEXT("yaw")),0));
        UTextureRenderTarget2D* Target=C->TextureTarget;
        if(!Target||Target->SizeX!=W||Target->SizeY!=H)
        {
            Target=NewObject<UTextureRenderTarget2D>(C);
            C->TextureTarget=Target;
            Target->InitCustomFormat(W,H,PF_B8G8R8A8,false);
            Target->UpdateResourceImmediate(true);
        }
        struct FOld {ULightComponent* Light; FLinearColor Color;float Power;};
        TArray<FOld> Old;
        const TSharedPtr<FJsonObject>* Look=nullptr;
        if(Req->TryGetObjectField(TEXT("lights"),Look))
            for(TActorIterator<AActor> It(World);It;++It)
                if(auto* I=It->FindComponentByClass<UTSAVSceneObjectComponent>())
                {
                    TInlineComponentArray<ULightComponent*> Channels(*It);
                    for(auto* L:Channels)
                    {
                        const TSharedPtr<FJsonObject>* Channel=nullptr;
                        FString Color;FLinearColor Tint=FLinearColor::White;double Strength=0;
                        if((*Look)->TryGetObjectField(I->ObjectId.ToString()+TEXT("/")+L->GetName(),Channel) &&
                            (*Channel)->TryGetStringField(TEXT("color"),Color)&&Tint.InitFromString(Color)&&
                            (*Channel)->TryGetNumberField(TEXT("power"),Strength)&&Strength>=0&&Strength<=1.e10)
                        {
                            Old.Add({L,L->GetLightColor(),L->Intensity});
                            L->SetLightColor(Tint);L->SetIntensity(Strength);
                        }
                    }
                }
        C->CaptureScene();
        for(const auto& L:Old){L.Light->SetLightColor(L.Color);L.Light->SetIntensity(L.Power);}
        TArray<FColor> Pixels;
        if(!Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) || Pixels.Num()!=W*H)return false;
        TArray64<uint8> Image;
        if(!FImageUtils::CompressImage(Image,TEXT("jpg"),FImageView(Pixels.GetData(),W,H),
            FMath::Clamp(int32(N(Req,TEXT("quality"),90)),50,100)))return false;
        Out->SetStringField(TEXT("image"),FBase64::Encode(Image.GetData(),uint32(Image.Num())));
        return true;
    }
    static void Prepare(UWorld* World,UTSAVProjectSubsystem* Doc,UTSAVCommandSubsystem* Commands,JObject Req,JObject Out)
    {
        const FString Name=Text(Req,TEXT("name")).TrimStartAndEnd(),Preset=Text(Req,TEXT("preset"));
        const TArray<FString> Presets={TEXT("Conference"),TEXT("Concert"),TEXT("Worship"),TEXT("Banquet")};
        int32 P=Presets.IndexOfByKey(Preset);
        FTSAVEventOptions O;
        O.Guests=int32(N(Req,TEXT("guests")));
        O.RoomWidthCm=N(Req,TEXT("widthCm"));O.RoomDepthCm=N(Req,TEXT("depthCm"));
        O.Video.Cameras=N(Req,TEXT("cameras"),2);
        O.bAdvanced=true;
        Req->TryGetBoolField(TEXT("audio"),O.bAudio);
        Req->TryGetBoolField(TEXT("video"),O.bVideo);
        Req->TryGetBoolField(TEXT("lighting"),O.bLighting);
        FString Msg;
        if(P<0||Name.IsEmpty()||Name.Len()>100||!UTSAVProjectSubsystem::IsProjectNameValid(Name,Msg))
            return Finish(Out,false,Msg.IsEmpty()?TEXT("Check the project name and event format."):Msg);
        O.Preset=ETSAVEventPreset(P);
        bool Test=false;Req->TryGetBoolField(TEXT("preview"),Test);
        if(!Test && (Commands->ShowLocked()||Commands->EditingTransform()))return Finish(Out,false,TEXT("Finish the active edit or unlock the show."));
        FTSAVEventLayout L;
        if(!FTSAVEventBuilder::Plan(O,L,Msg)||(!Test&&!FTSAVEventBuilder::Build(World,O,L,Msg)))return Finish(Out,false,Msg);
        if(!Test)Doc->SetProjectName(Name);
        Out->SetNumberField(TEXT("stageWidthCm"),L.StageWidthCm);Out->SetNumberField(TEXT("stageDepthCm"),L.StageDepthCm);
        Out->SetNumberField(TEXT("widthCm"),L.RoomWidthCm);Out->SetNumberField(TEXT("depthCm"),L.RoomDepthCm);
        Finish(Out,true,Test?TEXT("The layout fits. Check the stage and seating before building."):TEXT("Built an editable room. Review and save it from the main window."));
    }
    static void Scenic(UWorld* World,UTSAVCommandSubsystem* Commands,JObject Req,JObject Out)
    {
        if(Commands->ShowLocked()||Commands->EditingTransform())return Finish(Out,false,TEXT("Finish the edit or unlock the room first."));
        const TMap<FString,ETSAVScenicKind> Kinds={{TEXT("flat"),ETSAVScenicKind::Flat},{TEXT("portal"),ETSAVScenicKind::Portal},
          {TEXT("sign"),ETSAVScenicKind::Sign},{TEXT("underlay"),ETSAVScenicKind::Underlay},{TEXT("trace"),ETSAVScenicKind::Trace}};
        const auto* Kind=Kinds.Find(Text(Req,TEXT("kind")));
        if(!Kind)return Finish(Out,false,TEXT("Choose a scenic type."));
        FTSAVScenicSettings S; S.Kind=*Kind;
        S.Width=N(Req,TEXT("width"));S.Depth=N(Req,TEXT("depth"));S.Height=N(Req,TEXT("height"));
        S.Columns=N(Req,TEXT("parts"),1);S.Rows=1;S.Thickness=N(Req,TEXT("beam"),18);
        S.Artwork65=Text(Req,TEXT("image"));S.Finish65=Text(Req,TEXT("color"));
        const Array* Line=nullptr;
        if(Req->TryGetArrayField(TEXT("points"),Line))
            for(auto& V:*Line)if(V->Type==EJson::Object)
            {
                auto Pair=V->AsObject().ToSharedRef();
                S.Trace65.Add({N(Pair,TEXT("x")),N(Pair,TEXT("y"))});
            }
        if(!ATSAVSceneGenerator::Validate(S))return Finish(Out,false,TEXT("Check dimensions, line points and image size."));
        const FTransform X(FRotator(0,N(Req,TEXT("yaw")),0),FVector(N(Req,TEXT("x")),N(Req,TEXT("y")),N(Req,TEXT("z"))));
        FActorSpawnParameters Params;Params.ObjectFlags=RF_Transactional;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Actor=World->SpawnActor<ATSAVSceneGenerator>(ATSAVSceneGenerator::StaticClass(),X,Params);
        if(!Actor)return Finish(Out,false,TEXT("Could not place scenery."));
        Actor->Configure(S);
        auto* Identity=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
        Identity->DisplayName=FText::FromString(Text(Req,TEXT("label")).Left(100));
        if(!Commands->CommitSpawnedActor(Actor,FText::FromString(TEXT("Place studio scenery"))))
        {Actor->Destroy();return Finish(Out,false,TEXT("Placement was refused. Check the open room."));}
        Out->SetStringField(TEXT("id"),Identity->ObjectId.ToString());
        Finish(Out,true,TEXT("Placed in the room. Use Undo to remove this placement."));
    }
    void Handle(UTSAVPlanningSubsystem* Planner,UWorld* World,UTSAVProjectSubsystem* Doc,UTSAVCommandSubsystem* Commands,bool Build,JObject Req,JObject Out)
    {
        if(!World)return Finish(Out,false,TEXT("Open a project first."));
        if(Build)return Prepare(World,Doc,Commands,Req,Out);
        FString Op=Text(Req,TEXT("op"));
        if(Op==TEXT("place"))return Scenic(World,Commands,Req,Out);
        if(Op==TEXT("profile")||Op==TEXT("remember"))
        {
            FString Path=FPaths::GeneratedConfigDir()/TEXT("ViewPreferences65.json"),Data;
            if(Op==TEXT("profile")){FFileHelper::LoadFileToString(Data,*Path);Out->SetStringField(TEXT("data"),Data);}
            else
            {
                Data=Text(Req,TEXT("data"));
                if(Data.Len()>51200||!FFileHelper::SaveStringToFile(Data,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
                    return Finish(Out,false,TEXT("Cannot store workspace preferences."));
            }
            return Finish(Out,true,TEXT("Preferences ready."));
        }
        if(Op==TEXT("saveLayout")||Op==TEXT("restoreLayout"))
        {
            bool Save=Op==TEXT("saveLayout");
            int32 Count=Planner->Workspace65(Save);
            return Finish(Out,Count>=0,Count<0?FString(TEXT("Save a desktop layout first.")):
                FString::Printf(TEXT("%s %d available tabs and the viewer position."),Save?TEXT("Saved"):TEXT("Restored"),Count));
        }
        if(Op==TEXT("views"))
        {
            Array Views,Cues;
            if(auto* PC=World->GetFirstPlayerController();PC&&PC->PlayerCameraManager)
            {
                APlayerCameraManager* M=PC->PlayerCameraManager;
                Views.Add(MakeShared<FJsonValueObject>(Camera(TEXT("Viewer"),M->GetCameraLocation(),M->GetCameraRotation(),M->GetFOVAngle())));
            }
            for(TActorIterator<ATSAVCameraActor> It(World);It;++It)if(auto* C=It->GetCineCameraComponent())
                Views.Add(MakeShared<FJsonValueObject>(Camera(It->CameraLabel.ToString(),C->GetComponentLocation(),C->GetComponentRotation(),C->FieldOfView)));
            if(auto* TL=World->GetSubsystem<UTSAVTimeline>())
                for(auto& Cue:TL->GetCues())
                {
                    auto C=MakeShared<FJsonObject>();C->SetNumberField(TEXT("at"),Cue.Seconds);C->SetStringField(TEXT("name"),Cue.Name);
                    Cues.Add(MakeShared<FJsonValueObject>(C));
                }
            Out->SetArrayField(TEXT("views"),Views);Out->SetArrayField(TEXT("cues"),Cues);
            return Finish(Out,true,TEXT("Views refreshed."));
        }
        if(Op==TEXT("look"))
        {
            auto Lights=MakeShared<FJsonObject>();
            for(TActorIterator<AActor> It(World);It;++It)if(auto* I=It->FindComponentByClass<UTSAVSceneObjectComponent>())
            {
                TInlineComponentArray<ULightComponent*> Channels(*It);
                for(auto* L:Channels)
                {
                    auto Single=MakeShared<FJsonObject>();
                    Single->SetStringField(TEXT("color"),L->GetLightColor().ToString());
                    Single->SetNumberField(TEXT("power"),L->Intensity);
                    Lights->SetObjectField(I->ObjectId.ToString()+TEXT("/")+L->GetName(),Single);
                }
            }
            Out->SetObjectField(TEXT("lights"),Lights);
            return Finish(Out,true,TEXT("Light levels captured."));
        }
        if(Op==TEXT("planner"))
        {
            return Finish(Out,true,Planner->OpenPlanner(true,Text(Req,TEXT("tab"))));
        }
        if(Op==TEXT("operations"))
        {
            return Finish(Out,true,Planner->OpenSchedule(false,TEXT("search65")));
        }
        if(Op==TEXT("pose"))
        {
            TSAVCrowd::Pose65(World,Text(Req,TEXT("pose")));
            return Finish(Out,true,TEXT("Audience preview changed."));
        }
        if(Op==TEXT("frame"))
        {
            if(!Frame(World,Req,Out))return Finish(Out,false,TEXT("Use a rendered room with an active graphics device."));
            return Finish(Out,true,TEXT("Captured."));
        }
        if(Op==TEXT("art")||Op==TEXT("drawing"))
        {
            static FProcHandle Process;
            static FString Temp;
            if(FApp::IsUnattended())return Finish(Out,false,TEXT("Use the interactive Windows app."));
            if(Op==TEXT("art"))
            {
                if(Process.IsValid()&&FPlatformProcess::IsProcRunning(Process))return Finish(Out,false,TEXT("Finish selecting the open drawing first."));
                if(Process.IsValid())FPlatformProcess::CloseProc(Process);
                if(!Temp.IsEmpty())IFileManager::Get().Delete(*Temp);
                FString Tool=FPaths::ConvertRelativePathToFull(FPaths::RootDir()/TEXT("ShowPlanner/PlannerArt.exe"));
                Temp=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/(FGuid::NewGuid().ToString()+TEXT(".jpg")));
                Process=FPlatformProcess::CreateProc(*Tool,*FString::Printf(TEXT("\"%s\" %d"),*Temp,FMath::Clamp(int32(N(Req,TEXT("page"),1)),1,3000)),true,false,false,nullptr,0,nullptr,nullptr);
            }
            if(!Process.IsValid())return Finish(Out,false,TEXT("Open the drawing picker first."));
            int32 Status=-1;
            if(!FPlatformProcess::GetProcReturnCode(Process,&Status))
            {Out->SetBoolField(TEXT("pending"),true);return Finish(Out,true,TEXT("Selecting a drawing."));}
            FPlatformProcess::CloseProc(Process);
            TArray<uint8> Bytes;
            if(Status==0&&FFileHelper::LoadFileToArray(Bytes,*Temp)&&Bytes.Num()<=3400000)
                Out->SetStringField(TEXT("image"),FBase64::Encode(Bytes));
            IFileManager::Get().Delete(*Temp);
            return Finish(Out,Out->HasField(TEXT("image")),Status==2?TEXT("Selection canceled."):TEXT("Choose a readable drawing and available page."));
        }
        if(Op==TEXT("export"))
        {
            FString Ext=Text(Req,TEXT("format")),Stem=Text(Req,TEXT("name")).Left(48);
            TArray<uint8> Bytes;
            if((Ext!=TEXT("avi")&&Ext!=TEXT("jpg"))||!FBase64::Decode(Text(Req,TEXT("bytes")),Bytes)||Bytes.Num()<16||
              (Ext==TEXT("avi")?FMemory::Memcmp(Bytes.GetData(),"RIFF",4)!=0:Bytes[0]!=255||Bytes[1]!=216))
                return Finish(Out,false,TEXT("Invalid media export."));
            for(auto& Ch:Stem)if(!FChar::IsAlnum(Ch)&&Ch!='-')Ch='_';
            FString Dir=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Exports");
            FString Leaf=TEXT("Render-")+Stem+TEXT("-")+FGuid::NewGuid().ToString().Left(8)+TEXT(".")+Ext;
            if(!IFileManager::Get().MakeDirectory(*Dir,true)||!FFileHelper::SaveArrayToFile(Bytes,*(Dir/Leaf)))return Finish(Out,false,TEXT("Could not write the media file."));
            Out->SetStringField(TEXT("file"),Leaf);
            return Finish(Out,true,TEXT("Saved ")+Leaf);
        }
        Finish(Out,false,TEXT("Unknown design operation."));
    }
}
