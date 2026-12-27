// Copyright TSAV. All Rights Reserved.
// A design alternative replaces ONLY these product families. The venue,
// seating, operator positions, cable assignments and timeline stay shared.
#include "TSAVVariants.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Audio/TSAVAudio.h"
#include "Drape/TSAVDrape.h"
#include "Rigging/TSAVF34.h"
#include "Stage/TSAVStage.h"
#include "Video/TSAVProjection.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Lighting/TSAVLightingShow.h"
#include "Timeline/TSAVTimeline.h"
#include "TSAVLEDWall.h"
#include "TSAVDMXFixture.h"
#include "TSAVStateSerializable.h"
#include "TSAVMediaSurfaceActor.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Misc/ScopeExit.h"

namespace TSAVVariants
{
    using FValues=TArray<TSharedPtr<FJsonValue>>;

    // Never resolve caller-supplied class names or packages.
    static UClass* Family(const FString& Name,bool Studio)
    {
        if(Studio && Name==ATSAVLightingShow::StaticClass()->GetName())return ATSAVLightingShow::StaticClass();
        for (UClass* Type : {ATSAVStage::StaticClass(),ATSAVAudioActor::StaticClass(),
             ATSAVDrape::StaticClass(),ATSAVF34Rig::StaticClass(),ATSAVProjection::StaticClass(),
             ATSAVConfidenceMonitor::StaticClass(),ATSAVLEDWall::StaticClass(),ATSAVDMXFixture::StaticClass()})
            if (Type->GetName()==Name) return Type;
        return nullptr;
    }

    static FString Sequence(const FValues& Values)
    {
        FString Buffer;
        FJsonSerializer::Serialize(Values,TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Buffer));
        return FString::Printf(TEXT("%08x-%d"),FCrc::StrCrc32(*Buffer),Buffer.Len());
    }

    // Recall only a saved entry in this project's committed planner document.
    static TSharedPtr<FJsonObject> Lookup(const UTSAVProjectSubsystem& Doc,const FString& Id)
    {
        TSharedPtr<FJsonObject> Root;
        const TSharedPtr<FJsonObject>* State=nullptr;
        const TSharedPtr<FJsonObject>* Studies=nullptr;
        const FValues* Designs=nullptr;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Doc.PlanJson),Root) || !Root ||
            !Root->TryGetObjectField(TEXT("state"),State) || !(*State)->TryGetObjectField(TEXT("engineering"),Studies) ||
            !(*Studies)->TryGetArrayField(TEXT("designs"),Designs))return nullptr;
        for(const auto& Value:*Designs)
        {
            FString Saved,Project;
            if(!Value || Value->Type!=EJson::Object)continue;
            const auto Design=Value->AsObject();
            if(Design && Design->TryGetStringField(TEXT("id"),Saved) && Saved==Id &&
               Design->TryGetStringField(TEXT("project"),Project) && Project==Doc.GetProjectId().ToString())return Design;
        }
        return nullptr;
    }

    FString Run(UTSAVPlanningSubsystem& Planner,UTSAVProjectSubsystem& Doc,
        const TSharedPtr<FJsonObject>& Request,const FString& Session,const TSharedRef<FJsonObject>& Out)
    {
        FString Expected,Op;
        int32 Revision=-1;
        auto* World=Planner.GetWorld();
        if (!World || !Request || !Request->TryGetStringField(TEXT("op"),Op) ||
            !Request->TryGetStringField(TEXT("session"),Expected) || Expected!=Session ||
            !Request->TryGetNumberField(TEXT("revision"),Revision) || Revision!=Doc.PlanRevision)
            return TEXT("The show changed. Refresh the room and try again.");
        auto* Game=World->GetGameInstance();
        auto* Commands=Game->GetSubsystem<UTSAVCommandSubsystem>();
        if (!Commands)return TEXT("This room cannot accept edits.");
        const bool Studio=Op==TEXT("studioCapture") || Op==TEXT("studioApply");
        if(Commands->EditingTransform())return TEXT("Finish moving the object first.");
        if(Commands->ShowLocked() && Op!=TEXT("capture") && Op!=TEXT("studioCapture"))return TEXT("Show locked.");
        TArray<AActor*> Current;
        TSet<FGuid> Reserved;
        TSet<FGuid> Members;
        FValues Objects;
        int64 Characters=0;
        for(TActorIterator<AActor> It(World);It;++It)
        {
            auto* Tag=It->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(!Tag)continue;
            auto* State=Cast<ITSAVStateSerializable>(*It);
            if(!State || !Family(It->GetClass()->GetName(),Studio) || Tag->bLocked)
            {
                Reserved.Add(Tag->ObjectId);
                continue;
            }
            if(Objects.Num()>=2000 || !Tag->ObjectId.IsValid() || Members.Contains(Tag->ObjectId))
                return TEXT("Use at most 2,000 unlocked design objects with unique IDs.");
            const FString Payload=State->CaptureTSAVState();
            Characters+=Payload.Len();
            if(Payload.IsEmpty() || Characters>8000000)return TEXT("Object data is unavailable or exceeds 8 million characters.");
            auto Row=MakeShared<FJsonObject>();
            Row->SetStringField(TEXT("id"),Tag->ObjectId.ToString());
            Row->SetStringField(TEXT("family"),It->GetClass()->GetName());
            Row->SetStringField(TEXT("name"),Tag->DisplayName.ToString());
            Row->SetNumberField(TEXT("kind"),static_cast<uint8>(Tag->ObjectType));
            Row->SetBoolField(TEXT("visible"),Tag->bVisible);
            Row->SetStringField(TEXT("state"),Payload);
            const auto T=It->GetActorTransform();
            const auto P=T.GetLocation(),S=T.GetScale3D();
            const auto Q=T.GetRotation();
            FValues Pose;
            for(double V : {P.X,P.Y,P.Z,Q.X,Q.Y,Q.Z,Q.W,S.X,S.Y,S.Z})Pose.Add(MakeShared<FJsonValueNumber>(V));
            Row->SetArrayField(TEXT("pose"),Pose);
            Current.Add(*It);
            Members.Add(Tag->ObjectId);
            Objects.Add(MakeShared<FJsonValueObject>(Row));
        }
        if(Op==TEXT("capture")||Op==TEXT("studioCapture"))
        {
            Out->SetStringField(TEXT("basis"),Sequence(Objects));
            Out->SetArrayField(TEXT("objects"),Objects);
            Out->SetStringField(TEXT("project"),Doc.GetProjectId().ToString());
            const auto Scene=Planner.Snapshot();
            FValues Items;
            for(const auto& V:Scene->GetArrayField(TEXT("devices")))
            {
                const auto D=V->AsObject();
                FGuid Id;
                if(!FGuid::Parse(D->GetStringField(TEXT("id")).Left(32),Id) || !Members.Contains(Id))continue;
                auto Item=MakeShared<FJsonObject>();
                for(const TCHAR* Field:{TEXT("id"),TEXT("x"),TEXT("y"),TEXT("z"),TEXT("width"),TEXT("depth"),
                    TEXT("height"),TEXT("yaw"),TEXT("category"),TEXT("key"),TEXT("model"),TEXT("qty"),TEXT("massKg")})
                    if(D->HasField(Field)) Item->SetField(Field,D->TryGetField(Field));
                Items.Add(MakeShared<FJsonValueObject>(Item));
            }
            Out->SetArrayField(TEXT("items"),Items);
            return {};
        }
        FString Id,Basis;
        if((!Studio && (Op!=TEXT("apply") || !Request->TryGetStringField(TEXT("id"),Id))) ||
            !Request->TryGetStringField(TEXT("basis"),Basis) || Basis!=Sequence(Objects))
            return TEXT("Equipment changed since preview. Compare the alternative again.");
        const auto Saved=Studio?Request:Lookup(Doc,Id);
        const FValues* Rows=nullptr;
        // Sequence is used only as an optimistic token for the *live* room.
        // JSON round-trips through JS normalize signed zeros and decimal precision.
        // The saved actors are instead validated structurally and by RestoreTSAVState.
        if(!Saved || !Saved->TryGetArrayField(TEXT("objects"),Rows) || (!Studio && Rows->IsEmpty()) || Rows->Num()>2000)
            return TEXT("This alternative is incomplete or belongs to another project.");
        if(auto* Output=World->GetSubsystem<UTSAVArtNetOutput>();Output && Output->Sending())
            return TEXT("Disarm Art-Net before switching a design.");
        if(auto* Timeline=World->GetSubsystem<UTSAVTimeline>();Timeline && Timeline->Playing())
            return TEXT("Pause show playback before switching a design.");

        // Stage all replacements, including restoring the class-specific settings,
        // before committing one undoable event edit. Locked objects remain shared.
        TArray<AActor*> Staged;
        bool bCommitted=false;
        ON_SCOPE_EXIT
        {
            if(!bCommitted)
            {
                for(auto* Actor:Staged)if(IsValid(Actor))Actor->Destroy();
                for(TActorIterator<ATSAVMediaSurfaceActor> It(World);It;++It)It->RefreshMedia();
            }
        };
        int32 Programs=0;
        for(const auto& V:*Rows)
        {
            FString FamilyName,Title,Key,Payload;
            int32 Kind=0;
            bool Visible=false;
            FGuid Object;
            const FValues* Pose=nullptr;
            auto Row=V && V->Type==EJson::Object ? V->AsObject() : nullptr;
            if(!Row || !Row->TryGetStringField(TEXT("id"),Key) || !FGuid::Parse(Key,Object) || !Object.IsValid() ||
               !Row->TryGetStringField(TEXT("family"),FamilyName) || !Family(FamilyName,Studio) ||
               !Row->TryGetStringField(TEXT("name"),Title) || !Row->TryGetBoolField(TEXT("visible"),Visible) ||
               !Row->TryGetNumberField(TEXT("kind"),Kind) || !StaticEnum<ETSAVObjectType>()->IsValidEnumValue(Kind) ||
               !Row->TryGetStringField(TEXT("state"),Payload) || Payload.IsEmpty() ||
               !Row->TryGetArrayField(TEXT("pose"),Pose) || Pose->Num()!=10)
                return TEXT("An alternative object is invalid.");
            if(Reserved.Contains(Object))return TEXT("This design conflicts with a locked object or another shared item. Review its lock.");
            if(Studio && FamilyName==ATSAVLightingShow::StaticClass()->GetName() && ++Programs>1)
                return TEXT("Resolve duplicate lighting programs before applying.");
            Reserved.Add(Object);
            double A[10];
            for(int32 N=0;N<10;++N)
                if(!(*Pose)[N] || (*Pose)[N]->Type!=EJson::Number ||
                   !(*Pose)[N]->TryGetNumber(A[N]) || !FMath::IsFinite(A[N]) ||
                   FMath::Abs(A[N])>(N<3?5000000.:10000.))return TEXT("Review alternative coordinates.");
            FTransform T(FQuat(A[3],A[4],A[5],A[6]),FVector(A[0],A[1],A[2]),FVector(A[7],A[8],A[9]));
            if(!T.IsValid())return TEXT("Invalid alternative pose.");
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            auto* Actor=World->SpawnActor<AActor>(Family(FamilyName,Studio),T,Params);
            if(!Actor)return TEXT("Could not stage an alternative object.");
            Staged.Add(Actor);
            auto* Tag=UTSAVSceneObjectComponent::EnsureForActor(Actor);
            auto* State=Cast<ITSAVStateSerializable>(Actor);
            if(!Tag || !State)return TEXT("Object is missing its design data.");
            Tag->ObjectId=Object;
            Tag->ObjectType=static_cast<ETSAVObjectType>(Kind);
            Tag->DisplayName=FText::FromString(Title);
            Tag->SetObjectVisible(Visible);
            if(!State->RestoreTSAVState(Payload))return TEXT("An object could not be restored. Check its linked assets and mode.");
        }
        for(auto* User:Game->GetLocalPlayers())
            if(auto* Selection=User->GetSubsystem<UTSAVSelectionSubsystem>())Selection->ClearSelection();
        Commands->CommitEventEdit(Current,Staged,[](bool){});
        bCommitted=true;
        return {};
    }
}
