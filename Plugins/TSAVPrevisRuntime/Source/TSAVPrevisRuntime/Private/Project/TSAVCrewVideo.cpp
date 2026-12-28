// Copyright TSAV. All Rights Reserved.
#include "TSAVCrewVideo.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "TSAVPrevisRuntime.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVMultiview.h"
#include "Video/TSAVCameraActor.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ImageUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHIGPUReadback.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"
#include <atomic>

namespace TSAVCrewVideo
{
    constexpr int32 Width=1280, Height=1080;
    struct FRehearsalFrame
    {
        FString Program, Preview, Image;
        TArray<FString> Labels;
        int32 Grid=2;
        double Captured=0;
    };

    // The render thread owns the readback. The encoder sees only a CPU pixel
    // copy, never a scene object. No read waits on the next frame or a network.
    struct FJob
    {
        TUniquePtr<FRHIGPUTextureReadback> GPU;
        std::atomic<bool> Checking{false}, Encoding{false}, Done{false};
        FRehearsalFrame Frame;

        void Submit(FRHICommandListImmediate& Cmd,FTextureRenderTargetResource* Resource)
        {
            FRHITexture* Texture=Resource->GetRenderTargetTexture();
            if(!Texture || Texture->GetFormat()!=PF_B8G8R8A8){Done=true;return;}
            GPU=MakeUnique<FRHIGPUTextureReadback>(TEXT("TSAVCrewVideo"));
            Cmd.Transition(FRHITransitionInfo(Texture,ERHIAccess::Unknown,ERHIAccess::CopySrc));
            GPU->EnqueueCopy(Cmd,Texture,FResolveRect(0,0,Width,Height));
            Cmd.Transition(FRHITransitionInfo(Texture,ERHIAccess::CopySrc,ERHIAccess::SRVMask));
        }
        void Poll(const TSharedPtr<FJob,ESPMode::ThreadSafe>& Self)
        {
            if(!GPU || !GPU->IsReady()){Checking=false;return;}
            int32 Pitch=0,Rows=0;
            const auto* Data=static_cast<const FColor*>(GPU->Lock(Pitch,&Rows));
            if(!Data){Done=true;return;}
            if(Pitch<Width || (Rows>0 && Rows<Height)){GPU->Unlock();Done=true;return;}
            TArray<FColor> Pixels;
            Pixels.SetNumUninitialized(Width*Height);
            for(int32 Y=0;Y<Height;++Y)
                FMemory::Memcpy(Pixels.GetData()+Y*Width,Data+Y*Pitch,Width*sizeof(FColor));
            GPU->Unlock();
            GPU.Reset();
            Encoding=true;
            Async(EAsyncExecution::ThreadPool,[Self,Pixels=MoveTemp(Pixels)]() mutable
            {
                TArray64<uint8> Bytes;
                for(int32 Quality : {74,52,34})
                {
                    Bytes.Reset();
                    if(FImageUtils::CompressImage(Bytes,TEXT("jpg"),FImageView(Pixels.GetData(),Width,Height),Quality)
                        && !Bytes.IsEmpty() && Bytes.Num()<=512*1024)
                    {
                        Self->Frame.Image=FBase64::Encode(Bytes.GetData(),uint32(Bytes.Num()));
                        break;
                    }
                }
                Self->Done=true;
            });
        }
    };

    static FString BusName(const ATSAVVideoSwitcher& Device,FName Bus)
    {
        return Device.GetBusInputId(Bus).IsValid()?Device.GetBusInputLabel(Bus).ToString().Left(80):FString();
    }
    static ATSAVCameraActor* Camera(const FTSAVVideoInput& Input,UWorld* World)
    {
        auto* Source=Cast<ATSAVCameraActor>(Input.ProviderActor.Get());
        if(IsValid(Source))return Source;
        if(Input.ProviderId.IsValid())
            for(TActorIterator<ATSAVCameraActor> It(World);It;++It)
                if(It->CameraId==Input.ProviderId)return *It;
        return nullptr;
    }
    static void Draw(UCanvas& Canvas,UTexture* Texture,FVector2D Position,FVector2D Size)
    {
        if(!Texture || !Texture->GetResource() || Texture->GetSurfaceWidth()<=0 || Texture->GetSurfaceHeight()<=0)
            return;
        const FVector2D Source(Texture->GetSurfaceWidth(),Texture->GetSurfaceHeight());
        const FVector2D Fit=Source*FMath::Min(Size.X/Source.X,Size.Y/Source.Y);
        Canvas.K2_DrawTexture(Texture,Position+(Size-Fit)*.5,Fit,FVector2D::ZeroVector,
                              FVector2D::UnitVector,FLinearColor::White,BLEND_Opaque);
    }
}

// One lease per local desktop. The desk holds all server credentials and
// distributes the latest frame. No network sender is created by this module.
struct FTSAVCrewVideoLease
{
    TWeakObjectPtr<ATSAVVideoSwitcher> Router;
    FGuid Session, Project;
    TSharedPtr<FTSAVBusFeed> Program, Preview;
    TStrongObjectPtr<UTextureRenderTarget2D> Target;
    TSharedPtr<TSAVCrewVideo::FJob,ESPMode::ThreadSafe> Job;
    TSAVCrewVideo::FRehearsalFrame Latest;
    double Until=0, Next=0;
    int32 Seq=0;

    void DrawFrame(double Now)
    {
        using namespace TSAVCrewVideo;
        auto* Device=Router.Get();
        if(!Device)return;
        Next=Now+.125;
        if(!Target.IsValid())
        {
            Target.Reset(NewObject<UTextureRenderTarget2D>(GetTransientPackage(),NAME_None,RF_Transient));
            Target->ClearColor=FLinearColor::Black;
            Target->InitCustomFormat(Width,Height,PF_B8G8R8A8,true);
            Target->UpdateResourceImmediate(true);
            Program=Device->AcquireBusFeed(TEXT("Program"));
            Preview=Device->AcquireBusFeed(TEXT("Preview"));
        }
        auto Sample=[&](const TSharedPtr<FTSAVBusFeed>& Feed)->UTexture*
        {
            FString Signal;
            UTexture* Result=Device->SampleBusFeed(Feed,Signal);
            return Signal.IsEmpty() || Signal==TEXT("Paused") ? Result : nullptr;
        };
        UTexture* PGM=Sample(Program);
        UTexture* PVW=Sample(Preview);
        const auto Live=Device->GetBusInputId(TEXT("Program")),Cued=Device->GetBusInputId(TEXT("Preview"));
        const auto Feeds=TSAVMultiview::OrderedInputs(*Device);
        const int32 Count=FMath::Min(16,Feeds.Num());
        TArray<UTexture*,TInlineAllocator<16>> Tiles;
        FRehearsalFrame Frame;
        Frame.Program=BusName(*Device,TEXT("Program"));
        Frame.Preview=BusName(*Device,TEXT("Preview"));
        Frame.Captured=Now;
        Frame.Grid=Count<=4?2:Count<=9?3:4;
        for(int32 I=0;I<Count;++I)
        {
            const auto& Input=*Feeds[I];
            auto* Source=Camera(Input,Device->GetWorld());
            // Reuse live camera outputs. Match the saved proxy width and
            // monitor timebase to avoid rebuilding desktop multiview textures.
            UTexture* Tile=Source?Source->SampleMonitor(Device->TileWidth?Device->TileWidth:320,
                FMath::Clamp(Device->TileRate,1,8),FPlatformTime::Seconds()):nullptr;
            Tiles.Add(Tile);
            Frame.Labels.Add((Source?Source->GetTSAVVideoSourceName():Input.Label).ToString().Left(80));
        }
        UCanvas* Canvas=nullptr;
        FVector2D Size;
        FDrawToRenderTargetContext Context;
        UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(Device,Target.Get(),Canvas,Size,Context);
        if(!Canvas)return;
        Canvas->K2_DrawTexture(nullptr,FVector2D::ZeroVector,Size,FVector2D::ZeroVector,
                               FVector2D::UnitVector,FLinearColor::Black,BLEND_Opaque);
        Draw(*Canvas,PGM,{0,0},{640,360});
        Draw(*Canvas,PVW,{640,0},{640,360});
        const FVector2D Cell(1280./Frame.Grid,720./Frame.Grid);
        for(int32 I=0;I<Count;++I)
        {
            const FVector2D Pos((I%Frame.Grid)*Cell.X,360.+(I/Frame.Grid)*Cell.Y);
            Draw(*Canvas,Tiles[I],Pos,Cell);
            const auto Id=Feeds[I]->InputId;
            const FLinearColor Edge=Id==Live?FLinearColor(1,.02,.06):Id==Cued?
                FLinearColor(.01,.92,.24):FLinearColor(.035,.06,.10);
            Canvas->K2_DrawBox(Pos+FVector2D(2,2),Cell-FVector2D(4,4),4,Edge);
            Canvas->K2_DrawTexture(nullptr,Pos+FVector2D(5,Cell.Y-33),FVector2D(Cell.X-10,28),
                FVector2D::ZeroVector,FVector2D::UnitVector,FLinearColor(0,0,0,.75),BLEND_Translucent);
            Canvas->K2_DrawText(GEngine->GetMediumFont(),Frame.Labels[I].Left(20),
                Pos+FVector2D(12,Cell.Y-31),FVector2D(1.2,1.2),FLinearColor::White);
        }
        UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(Device,Context);
        if(auto* Resource=Target->GameThread_GetRenderTargetResource())
        {
            Job=MakeShared<FJob,ESPMode::ThreadSafe>();
            Job->Frame=MoveTemp(Frame);
            auto Pending=Job;
            ENQUEUE_RENDER_COMMAND(TSAVCrewSubmit)([Pending,Resource](FRHICommandListImmediate& Cmd)
            {
                Pending->Submit(Cmd,Resource);
            });
        }
    }
};

void FTSAVCrewVideo::Tick(UTSAVPlanningSubsystem* Owner)
{
    auto& Lease=Owner->CrewVideoLease;
    if(!Lease)return;
    const double Now=FPlatformTime::Seconds();
    auto* Doc=Owner->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
    if(!Doc || Lease->Until<Now || !Lease->Router.IsValid() || Lease->Router->GetWorld()!=Owner->GetWorld() ||
       Lease->Session!=Doc->PlanSession || Lease->Project!=Doc->GetProjectId())
    {
        Lease.Reset();
        return;
    }
    if(const auto Job=Lease->Job)
    {
        if(Job->Done)
        {
            if(!Job->Frame.Image.IsEmpty())
            {
                Lease->Latest=MoveTemp(Job->Frame);
                Lease->Seq=++Owner->CrewVideoSequence;
            }
            Lease->Job.Reset();
        }
        else if(!Job->Encoding && !Job->Checking.exchange(true))
        {
            ENQUEUE_RENDER_COMMAND(TSAVCrewRead)([Job](FRHICommandListImmediate&){Job->Poll(Job);});
        }
    }
    if(!Lease->Job && Now>=Lease->Next)Lease->DrawFrame(Now);
}

bool FTSAVCrewVideo::Handle(UTSAVPlanningSubsystem* Owner,const TSharedPtr<FJsonObject>& Request,
                           const TSharedRef<FJsonObject>& Out,int32& Code)
{
    if(!Request){Code=400;return false;}
    auto* Doc=Owner->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
    if(!Doc || !Owner->GetWorld()){Code=409;return false;}
    auto Field=[&](const TCHAR* Key){FString Text;Request->TryGetStringField(Key,Text);return Text;};
    const auto Op=Field(TEXT("op"));
    if(Op!=TEXT("status") && Op!=TEXT("pull") && Op!=TEXT("stop")){Code=400;return false;}
    auto& Lease=Owner->CrewVideoLease;
    Out->SetStringField(TEXT("project"),Doc->GetProjectId().ToString(EGuidFormats::DigitsWithHyphens));
    Out->SetStringField(TEXT("projectName"),Doc->GetProjectName());
    Out->SetStringField(TEXT("session"),Doc->PlanSession.ToString());
    FGuid Selected;
    const FString Requested=Field(TEXT("router"));
    const bool HasId=FGuid::Parse(Requested,Selected);
    ATSAVVideoSwitcher* Device=nullptr;
    TArray<TSharedPtr<FJsonValue>> Routers;
    for(TActorIterator<ATSAVVideoSwitcher> It(Owner->GetWorld());It;++It)
    {
        if(!It->SwitcherId.IsValid())continue;
        auto Item=MakeShared<FJsonObject>();
        const auto* Object=It->FindComponentByClass<UTSAVSceneObjectComponent>();
        Item->SetStringField(TEXT("id"),It->SwitcherId.ToString());
        Item->SetStringField(TEXT("name"),Object && !Object->DisplayName.IsEmpty()?
            Object->DisplayName.ToString():It->GetName());
        Routers.Add(MakeShared<FJsonValueObject>(Item));
        if((Requested.IsEmpty() && !Device) || (HasId && It->SwitcherId==Selected))Device=*It;
    }
    Out->SetArrayField(TEXT("routers"),Routers);
    Out->SetStringField(TEXT("router"),Device?Device->SwitcherId.ToString():FString());
    Out->SetStringField(TEXT("jpeg"),FString());
    Out->SetNumberField(TEXT("seq"),0);
    auto Status=[&](const FString& Note){Out->SetStringField(TEXT("status"),Note);return true;};
    if(Op==TEXT("stop")){Lease.Reset();return Status(TEXT("Stopped"));}
    if(!Device)return Status(TEXT("Choose a switcher in the open room."));
    if(!FApp::CanEverRender() || GUsingNullRHI)return Status(TEXT("Rendering is unavailable."));
    if(Op==TEXT("status"))return Status(TEXT("Ready"));

    // A stale tab must never silently publish a different room or switcher.
    FGuid Project,Session;
    if(!FGuid::Parse(Field(TEXT("project")),Project) || !FGuid::Parse(Field(TEXT("session")),Session) ||
       Project!=Doc->GetProjectId() || Session!=Doc->PlanSession || !HasId || Selected!=Device->SwitcherId)
        return Status(TEXT("Room or switcher changed. Link the show again."));
    const double Now=FPlatformTime::Seconds();
    if(!Lease || Lease->Router.Get()!=Device || Lease->Project!=Project || Lease->Session!=Session || Lease->Until<Now)
    {
        Lease=MakeShared<FTSAVCrewVideoLease>();
        Lease->Router=Device;
        Lease->Session=Session;
        Lease->Project=Project;
    }
    Lease->Until=Now+2.;
    const auto& Latest=Lease->Latest;
    if(Latest.Image.IsEmpty())return Status(TEXT("Starting video"));
    if(Now-Latest.Captured>1.5)return Status(TEXT("Waiting for a fresh frame"));
    int32 After=0;
    Request->TryGetNumberField(TEXT("after"),After);
    if(After!=Lease->Seq)Out->SetStringField(TEXT("jpeg"),Latest.Image);
    Out->SetNumberField(TEXT("seq"),Lease->Seq);
    Out->SetStringField(TEXT("program"),Latest.Program);
    Out->SetStringField(TEXT("preview"),Latest.Preview);
    Out->SetNumberField(TEXT("grid"),Latest.Grid);
    TArray<TSharedPtr<FJsonValue>> Labels;
    for(const FString& Name : Latest.Labels)Labels.Add(MakeShared<FJsonValueString>(Name));
    Out->SetArrayField(TEXT("labels"),Labels);
    return Status(TEXT("Live"));
}

#if !UE_BUILD_SHIPPING
bool FTSAVCrewVideo::Review(UTSAVPlanningSubsystem* Owner,int32 Step)
{
    auto Finish=[&](bool Pass,const FString& Detail)
    {
        if(Pass){UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CREW_VIDEO_PASS %s"),*Detail);}
        else {UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_CREW_VIDEO_FAIL %s"),*Detail);}
        FPlatformMisc::RequestExit(false);
        return false;
    };
    if(!Owner)return Finish(false,TEXT("No planner subsystem."));
    auto Req=MakeShared<FJsonObject>();
    auto Query=[&](const TCHAR* Op)
    {
        int32 Code=0;
        auto Out=MakeShared<FJsonObject>();
        Req->SetStringField(TEXT("op"),Op);
        if(!Handle(Owner,Req,Out,Code))Out->SetStringField(TEXT("status"),TEXT("Rejected"));
        return Out;
    };
    auto State=Query(TEXT("status"));
    if(Step>40)return Finish(false,State->GetStringField(TEXT("status")));
    if(State->GetStringField(TEXT("router")).IsEmpty())return true;
    for(const auto* Key:{TEXT("project"),TEXT("session"),TEXT("router")})
        Req->SetStringField(Key,State->GetStringField(Key));
    if(Step==0)
    {
        if(Owner->CrewVideoLease)return Finish(false,TEXT("Unexpected status capture"));
        Req->SetStringField(TEXT("project"),FGuid::NewGuid().ToString());
        Query(TEXT("pull"));
        if(Owner->CrewVideoLease)return Finish(false,TEXT("Wrong project accepted"));
        Req->SetStringField(TEXT("project"),State->GetStringField(TEXT("project")));
    }
    auto Packet=Query(TEXT("pull"));
    if(!Owner->CrewVideoLease)return Finish(false,Packet->GetStringField(TEXT("status")));
    if(Owner->CrewVideoLease->Seq<3 || Packet->GetStringField(TEXT("jpeg")).IsEmpty())return true;
    TArray<uint8> Data;
    FImage Image;
    if(!FBase64::Decode(Packet->GetStringField(TEXT("jpeg")),Data) ||
       !FImageUtils::DecompressImage(Data.GetData(),Data.Num(),Image) ||
       Image.SizeX!=TSAVCrewVideo::Width || Image.SizeY!=TSAVCrewVideo::Height ||
       Packet->GetArrayField(TEXT("labels")).IsEmpty())
        return Finish(false,TEXT("JPEG or camera list"));
    const int32 Seq=int32(Packet->GetNumberField(TEXT("seq")));
    Req->SetNumberField(TEXT("after"),Seq);
    if(!Query(TEXT("pull"))->GetStringField(TEXT("jpeg")).IsEmpty())
        return Finish(false,TEXT("Duplicate frame"));
    Query(TEXT("stop"));
    if(Owner->CrewVideoLease || !FFileHelper::SaveArrayToFile(Data,*(FPaths::ProjectSavedDir()/TEXT("CrewVideo.jpg"))))
        return Finish(false,TEXT("Release or save"));
    return Finish(true,FString::Printf(TEXT("seq=%d bytes=%d cameras=%d projectGuard=1 stop=1"),Seq,Data.Num(),
        Packet->GetArrayField(TEXT("labels")).Num()));
}
#endif
