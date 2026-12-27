// Copyright TSAV. All Rights Reserved.
#include "TSAVBroadcast65.h"

#include "CineCameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ImageUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "MediaPlayer.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Serialization/JsonSerializer.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVVideoSwitcher.h"
#include "TextureResource.h"
#include "Timeline/TSAVTimeline.h"
#include "Video/TSAVCameraActor.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "Video/TSAVProjection.h"

namespace TSAVBroadcast65
{
    using FRows=TArray<TSharedPtr<FJsonValue>>;

    static TSharedRef<FJsonObject> Row(FRows& Rows,const FString& Id,const FString& Name)
    {
        auto Value=MakeShared<FJsonObject>();
        Value->SetStringField(TEXT("id"),Id);
        Value->SetStringField(TEXT("name"),Name);
        Rows.Add(MakeShared<FJsonValueObject>(Value));
        return Value;
    }

    static FString Label(AActor* Actor)
    {
        const auto* Id=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
        return Id && !Id->DisplayName.IsEmpty()?Id->DisplayName.ToString():Actor->GetName();
    }

    static void Vector(const TSharedRef<FJsonObject>& Value,const TCHAR* Field,const FVector& Point)
    {
        Value->SetArrayField(Field,{MakeShared<FJsonValueNumber>(Point.X),MakeShared<FJsonValueNumber>(Point.Y),MakeShared<FJsonValueNumber>(Point.Z)});
    }

    // Read the already active render target once, only on an explicit operator request.
    // No extra camera, live stream, network output, or continuous GPU readback.
    static bool Snapshot(UWorld* World,UTexture* Texture,const TSharedRef<FJsonObject>& Out)
    {
        if(!FApp::CanEverRender() || !Texture || !Texture->GetResource() ||
            Texture->GetSurfaceWidth()<2 || Texture->GetSurfaceHeight()<2)return false;
        const double Scale=FMath::Min(1.,960./FMath::Max(Texture->GetSurfaceWidth(),Texture->GetSurfaceHeight()));
        const int32 Width=FMath::Max(2,FMath::RoundToInt(Scale*Texture->GetSurfaceWidth()));
        const int32 Height=FMath::Max(2,FMath::RoundToInt(Scale*Texture->GetSurfaceHeight()));
        auto* Target=NewObject<UTextureRenderTarget2D>(GetTransientPackage(),NAME_None,RF_Transient);
        Target->RenderTargetFormat=RTF_RGBA8;
        Target->InitAutoFormat(Width,Height);
        Target->UpdateResourceImmediate(true);
        UCanvas* Canvas=nullptr;
        FVector2D Size;
        FDrawToRenderTargetContext Context;
        UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(World,Target,Canvas,Size,Context);
        if(!Canvas)return false;
        Canvas->K2_DrawTexture(Texture,FVector2D::ZeroVector,Size,FVector2D::ZeroVector,FVector2D::UnitVector,FLinearColor::White,BLEND_Opaque);
        UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(World,Context);
        auto* Resource=Target->GameThread_GetRenderTargetResource();
        TArray<FColor> Pixels;
        if(!Resource || !Resource->ReadPixels(Pixels) || Pixels.Num()!=Width*Height)return false;
        for(auto& Pixel:Pixels)Pixel.A=255;
        TArray64<uint8> Png;
        FImageUtils::PNGCompressImageArray(Width,Height,TArrayView64<const FColor>(Pixels.GetData(),Pixels.Num()),Png);
        if(Png.IsEmpty())return false;
        Out->SetStringField(TEXT("png"),FBase64::Encode(Png.GetData(),uint32(Png.Num())));
        return true;
    }

    static FString RouteID(ATSAVMediaSurfaceActor* Screen)
    {
        auto* Device=Screen->GetVideoSwitcher();
        if(!IsValid(Device) || !Screen->bUseVideoSwitcher)return TEXT("Direct");
        return Device->SwitcherId.ToString()+TEXT(":")+Screen->VideoBusName.ToString()+TEXT(":")+
            Device->GetBusInputId(Screen->VideoBusName).ToString();
    }

    bool Handle(UWorld* World,const FString& Body,const TSharedRef<FJsonObject>& Out,int32& Code)
    {
        if(!World || !World->GetGameInstance())return false;
        auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
        if(!Project || !History)return false;
        TSharedPtr<FJsonObject> Request;
        if(Body.Len()>8192 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body),Request) || !Request)
        {Code=400;return false;}
        auto Field=[&](const TCHAR* Name){FString Result;Request->TryGetStringField(Name,Result);return Result;};
        auto Issue=[&](const FString& Text){Out->SetStringField(TEXT("issue"),Text);return true;};
        const FString Op=Field(TEXT("op"));
        const FString Session=Project->PlanSession.ToString();
        const bool Reading=Op==TEXT("scan") || Op==TEXT("track");
        if(!Reading && Field(TEXT("session"))!=Session)return Issue(TEXT("The room changed. Refresh before continuing."));
        Out->SetStringField(TEXT("room"),Project->GetProjectName());
        Out->SetStringField(TEXT("session"),Session);
        Out->SetBoolField(TEXT("locked"),History->ShowLocked());

        FRows Routers;
        ATSAVVideoSwitcher* Device=nullptr;
        const FString RouterID=Field(TEXT("router"));
        for(TActorIterator<ATSAVVideoSwitcher> It(World);It;++It)
        {
            const FString Id=It->SwitcherId.ToString();
            Row(Routers,Id,Label(*It));
            if((!Device && RouterID.IsEmpty() && Reading) || RouterID==Id)Device=*It;
        }
        Out->SetArrayField(TEXT("routers"),Routers);
        if(!Device)return Issue(TEXT("Open the room and select an existing video switcher."));
        const auto* Object=Device->FindComponentByClass<UTSAVSceneObjectComponent>();
        const bool Locked=History->ShowLocked() || !Object || Object->bLocked;
        Out->SetBoolField(TEXT("locked"),Locked);
        Out->SetStringField(TEXT("router"),Device->SwitcherId.ToString());
        const FName Program(TEXT("Program")),Preview(TEXT("Preview"));
        const FString Current=Device->GetBusInputId(Program).ToString();
        const FString Cued=Device->GetBusInputId(Preview).ToString();

        if(Op==TEXT("frame"))
        {
            const FString Bus=Field(TEXT("bus"));
            if(Bus!=TEXT("Program") && Bus!=TEXT("Preview") && Bus!=TEXT("Aux 1") && Bus!=TEXT("Aux 2"))
                return Issue(TEXT("Choose a public switcher bus."));
            const FName Key(*Bus);
            if(Field(TEXT("input"))!=Device->GetBusInputId(Key).ToString())return Issue(TEXT("Source changed. Read the room again."));
            UTexture* Image=Device->GetOutputTexture(Key);
            if(!Image)
            {
                // A media/NDI input may already be decoded by a routed display.
                for(TActorIterator<ATSAVMediaSurfaceActor> It(World);It;++It)
                    if(It->GetVideoSwitcher()==Device && It->bUseVideoSwitcher &&
                       Device->GetBusInputId(It->VideoBusName)==Device->GetBusInputId(Key) &&
                       It->GetMediaPlayer() && It->GetMediaPlayer()->IsPlaying())
                    {Image=It->GetDisplayedVideoTexture();if(Image)break;}
            }
            if(!Snapshot(World,Image,Out))return Issue(TEXT("No active picture on this bus. Check playback or route to a screen first."));
            return true;
        }

        if(!Reading && Locked)return Issue(TEXT("Unlock the room and switcher before changing a route."));
        if(Op==TEXT("patch") || Op==TEXT("follow"))
        {
            const FString Target=Field(TEXT("target"));
            ATSAVMediaSurfaceActor* Screen=nullptr;
            FGuid ScreenID;
            for(TActorIterator<ATSAVMediaSurfaceActor> It(World);It;++It)
            {
                const auto* Id=It->FindComponentByClass<UTSAVSceneObjectComponent>();
                if(Id && !Id->bLocked && Id->ObjectId.IsValid() && Id->ObjectId.ToString()==Target)
                {Screen=*It;ScreenID=Id->ObjectId;break;}
            }
            if(!Screen || Field(TEXT("expected"))!=RouteID(Screen))return Issue(TEXT("The screen was locked or changed. Refresh its route."));
            const TArray<FString> Before={Device->CaptureTSAVState(),Screen->CaptureTSAVState()};
            FName Bus=Program;
            if(Op==TEXT("patch"))
            {
                TArray<FString> Names,Spout;
                FString A,B;
                Device->ListExternalSources(Names,Spout,A,B);
                const FString Sender=Field(TEXT("sender"));
                if(!Names.Contains(Sender) || Sender.IsEmpty())return Issue(TEXT("This sender is no longer advertised. Scan again."));
                const FGuid Id=Device->AddExternalInput(TEXT("ndi://")+Sender);
                if(!Id.IsValid())return Issue(TEXT("The switcher rejected the sender name."));
                // One private crosspoint per screen preserves every shared bus.
                Bus=Device->SetConfidenceInput(ScreenID,Id);
                if(Bus.IsNone())
                {
                    Device->RestoreTSAVState(Before[0]);
                    return Issue(TEXT("Could not patch this screen."));
                }
            }
            Screen->SetVideoRoute(Device,Bus);
            if(Screen->GetMediaPlayer() && !Screen->GetMediaPlayer()->IsPlaying() && Op==TEXT("patch"))Screen->PlayMedia();
            History->CommitAppliedActorStates({Device,Screen},Before,FText::FromString(TEXT("Patch display input")));
        }
        else if(Op==TEXT("preview") || Op==TEXT("cut"))
        {
            if(Current!=Field(TEXT("program")) || Cued!=Field(TEXT("preview")))
                return Issue(TEXT("Program or Preview changed. Review the camera recommendation again."));
            const FString Choice=Field(TEXT("camera"));
            const auto* Input=Device->Inputs.FindByPredicate([&](const FTSAVVideoInput& Item){
                return Item.InputId.ToString()==Choice && Item.Kind==ETSAVVideoInputKind::CameraFeed;
            });
            if(!Input)return Issue(TEXT("Camera unavailable. Refresh switcher inputs."));
            ATSAVCameraActor* Camera=nullptr;
            for(TActorIterator<ATSAVCameraActor> It(World);It;++It)
                if(It->GetTSAVVideoSourceId()==Input->ProviderId){Camera=*It;break;}
            if(!Camera)return Issue(TEXT("The camera is no longer in the room."));
            const FString Before=Device->CaptureTSAVState();
            if(Op==TEXT("cut"))
            {
                if(Cued!=Choice || Current==Choice)return Issue(TEXT("Cue this camera in Preview first."));
                Device->Cut();
            }
            else if(!Device->SetBusInput(Preview,Input->InputId))return Issue(TEXT("Camera preview failed."));
            History->CommitAppliedActorState(Device,Before,FText::FromString(Op==TEXT("cut")?TEXT("Cut to reviewed shot"):TEXT("Cue recommended shot")));
        }
        else if(!Reading){Code=400;return false;}

        Out->SetStringField(TEXT("program"),Device->GetBusInputId(Program).ToString());
        Out->SetStringField(TEXT("preview"),Device->GetBusInputId(Preview).ToString());
        Out->SetBoolField(TEXT("sending"),Device->IsNDIProgramActive());
        FRows Buses,Cameras,People;
        for(const auto& Bus:Device->Buses)
        {
            if(ATSAVVideoSwitcher::IsConfidenceBus(Bus.Name))continue;
            auto Item=Row(Buses,Bus.SelectedInputId.ToString(),Bus.Name.ToString());
            Item->SetStringField(TEXT("source"),Device->GetBusInputLabel(Bus.Name).ToString());
        }
        Out->SetArrayField(TEXT("buses"),Buses);
        for(TActorIterator<ATSAVCameraActor> It(World);It;++It)
        {
            const FGuid Source=It->GetTSAVVideoSourceId();
            const auto* Input=Device->Inputs.FindByPredicate([Source](const FTSAVVideoInput& Item){
                return Item.Kind==ETSAVVideoInputKind::CameraFeed && Item.ProviderId==Source;
            });
            auto* Lens=It->GetCineCameraComponent();
            if(!Input || !Lens)continue;
            auto Item=Row(Cameras,Input->InputId.ToString(),Label(*It));
            Vector(Item,TEXT("eye"),Lens->GetComponentLocation());
            Vector(Item,TEXT("forward"),Lens->GetForwardVector());
            Vector(Item,TEXT("right"),Lens->GetRightVector());
            Vector(Item,TEXT("up"),Lens->GetUpVector());
            Item->SetNumberField(TEXT("fov"),Lens->GetHorizontalFieldOfView());
        }
        Out->SetArrayField(TEXT("cameras"),Cameras);
        if(auto* Timeline=World->GetSubsystem<UTSAVTimeline>())
        {
            Out->SetNumberField(TEXT("position"),Timeline->Position());
            for(const auto& Track:Timeline->GetData().Performers)
            {
                FVector Feet;
                if(Timeline->BlockingPosition(Track.Id,Feet))
                    Vector(Row(People,Track.Id.ToString(),Track.Name),TEXT("feet"),Feet);
            }
        }
        Out->SetArrayField(TEXT("people"),People);
        if(Op==TEXT("track") || Op==TEXT("cut") || Op==TEXT("preview"))return true;

        FRows Senders,Screens;
        TArray<FString> Names,Spout;
        FString Status,Other;
        Device->ListExternalSources(Names,Spout,Status,Other);
        for(const auto& Name:Names)Senders.Add(MakeShared<FJsonValueString>(Name));
        Out->SetStringField(TEXT("status"),Status);
        Out->SetArrayField(TEXT("senders"),Senders);
        for(TActorIterator<ATSAVMediaSurfaceActor> It(World);It;++It)
        {
            const auto* Id=It->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(!Id || !Id->ObjectId.IsValid())continue;
            auto Item=Row(Screens,Id->ObjectId.ToString(),Label(*It));
            Item->SetStringField(TEXT("kind"),It->IsA<ATSAVConfidenceMonitor>()?TEXT("Confidence"):It->IsA<ATSAVProjection>()?TEXT("Projection"):TEXT("LED"));
            Item->SetBoolField(TEXT("locked"),Id->bLocked);
            Item->SetBoolField(TEXT("mapped"),It->IsCanvasMappingValid());
            Item->SetStringField(TEXT("expected"),RouteID(*It));
            auto* Active=It->GetVideoSwitcher();
            FString Route=TEXT("Direct media");
            if(IsValid(Active) && It->bUseVideoSwitcher)
            {
                const FName Bus=It->VideoBusName;
                const bool Dedicated=ATSAVVideoSwitcher::IsConfidenceBus(Bus);
                Route=Dedicated?FString(TEXT("Independent")):Bus.ToString();
                const FGuid Selected=Active->GetBusInputId(Bus);
                const auto* Input=Active->Inputs.FindByPredicate([Selected](const FTSAVVideoInput& Entry){return Entry.InputId==Selected;});
                if(Input && !Input->NotesOwnerId.IsValid())
                {
                    Route+=TEXT(" / ")+Input->Label.ToString();
                    if(Input->StreamUrl.StartsWith(TEXT("ndi://")))
                    {
                        const auto* Player=It->GetMediaPlayer();
                        Item->SetStringField(TEXT("signal"),Player && Player->IsPlaying()?TEXT("Playing"):Active->GetExternalStatus(Selected));
                    }
                }
            }
            Item->SetStringField(TEXT("route"),Route);
        }
        Out->SetArrayField(TEXT("screens"),Screens);
        return true;
    }
}
