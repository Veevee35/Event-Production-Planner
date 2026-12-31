// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVPlanningSubsystem.h"
#include "Misc/Base64.h"
#include "TSAVVariants.h"
#include "TSAVBroadcast65.h"
#include "TSAVCrewVideo.h"
#include "TSAVCrewHost.h"
#include "TSAVStudio65.h"
#include "Scene/TSAVCrowdGeometry.h"
#include "TSAVLiveSnapshot.h"
#include "Components/SpotLightComponent.h"
#include "DynamicRHI.h"
#include "HAL/PlatformMemory.h"
#include "TSAVAssetCache.h"
#include "Components/PrimitiveComponent.h"
#include "CollisionQueryParams.h"
#include "Core/TSAVUnits.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Timeline/TSAVTimeline.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVFurnitureCatalog.h"
#include "Stage/TSAVStage.h"
#include "Rigging/TSAVF34.h"
#include "Imports/TSAVModel.h"
#include "Scene/TSAVSceneGenerator.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVPlayerController.h"
#include "Audio/TSAVAudio.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Video/TSAVProjection.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "Video/TSAVCameraActor.h"
#include "TSAVLEDWall.h"
#include "TSAVLEDPanel.h"
#include "TSAVVideoSwitcher.h"
#include "TSAVDMXFixture.h"
#include "Library/DMXEntityFixturePatch.h"
#include "TSAVDMXFixtureCatalog.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "TSAVSharedLayout.h"
#include "Drape/TSAVDrape.h"
#include "Cable/TSAVCableSubsystem.h"
#include "Common/TcpSocketBuilder.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"

namespace TSAVPlanning
{
    using FObj=TSharedRef<FJsonObject>;
    static FString Encode(FObj Object)
    {
        FString Data; FJsonSerializer::Serialize(Object,TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Data));return Data;
    }
    static TSharedPtr<FJsonObject> Parse(const FString& S)
    {
        TSharedPtr<FJsonObject> O;
        if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S),O))return nullptr;
        return O;
    }
    static void Loc(FObj Item,FVector P)
    {
        Item->SetNumberField(TEXT("x"),P.X*.01);Item->SetNumberField(TEXT("y"),P.Y*.01);Item->SetNumberField(TEXT("z"),P.Z*.01);
    }
    // Keep the room meshes in Unreal. Only a bounded batch of eye-to-target
    // segments crosses the planner bridge when the user requests a mesh check.
    static bool TraceVenue(UWorld* World, const FObj& Request, const FObj& Out)
    {
        const TArray<TSharedPtr<FJsonValue>>* Eyes=nullptr;
        auto Read=[&](const TSharedPtr<FJsonObject>& O,FVector& P)
        {
            if(!O || !O->TryGetNumberField(TEXT("x"),P.X) || !O->TryGetNumberField(TEXT("y"),P.Y) ||
                !O->TryGetNumberField(TEXT("z"),P.Z) || P.ContainsNaN() || P.GetAbsMax()>50000.)return false;
            P*=100.;
            return true;
        };
        FVector Goal;
        if(!Read(Request,Goal) || !Request->TryGetArrayField(TEXT("eyes"),Eyes) || Eyes->Num()>512)return false;
        TArray<UPrimitiveComponent*> Parts;
        for(TActorIterator<ATSAVModel> It(World);It;++It)
        {
            if(It->GetSpec().bStage)continue;
            TInlineComponentArray<UPrimitiveComponent*> Meshes(*It);
            for(auto* Part:Meshes)
                if(Part->IsCollisionEnabled() && Part->Bounds.SphereRadius>0 && Part->IsPhysicsStateCreated())
                    Parts.Add(Part);
        }
        FCollisionQueryParams Query;
        Query.bTraceComplex=true;
        TArray<TSharedPtr<FJsonValue>> Hits;
        for(const auto& Eye:*Eyes)
        {
            FVector From;
            if(!Eye || Eye->Type!=EJson::Object || !Read(Eye->AsObject(),From))return false;
            double Nearest=1.;
            for(auto* Part:Parts)
            {
                FHitResult Hit;
                if(Part->LineTraceComponent(Hit,From,Goal,Query) && Hit.Time>0 && Hit.Time<Nearest)
                    Nearest=Hit.Time;
            }
            Hits.Add(MakeShared<FJsonValueNumber>(Nearest));
        }
        Out->SetNumberField(TEXT("parts"),Parts.Num());
        Out->SetArrayField(TEXT("hits"),Hits);
        return true;
    }
    static FString CoverageKey(const ATSAVAudioActor* A)
    {
        const FString State=A->CaptureTSAVState()+TEXT("|")+A->GetActorTransform().ToString();
        return FString::Printf(TEXT("%08x"),FCrc::StrCrc32(*State));
    }
    static bool CanEditCoverage(const ATSAVAudioActor* A)
    {
        const auto* M=A->GetModel();
        const FRotator R=A->GetActorRotation();
        return M && M->Kind!=ETSAVAudioKind::Amp && M->Kind!=ETSAVAudioKind::Processor &&
            A->GetActorScale3D().Equals(FVector::OneVector,.0001) &&
            FMath::Abs(R.Pitch)<.001 && FMath::Abs(R.Roll)<.001;
    }
    static FString ApplyCoverage(UWorld* World, const TSharedPtr<FJsonObject>& Req, const FString& Session, int32 Revision)
    {
        FString Id,Key,Expected;
        int32 Prior=0;
        if(!Req || !Req->TryGetStringField(TEXT("session"),Expected) || Expected!=Session ||
           !Req->TryGetNumberField(TEXT("revision"),Prior) || Revision!=Prior ||
           !Req->TryGetStringField(TEXT("id"),Id)||!Req->TryGetStringField(TEXT("coverageKey"),Key))
            return TEXT("The plan changed. Refresh the room and review your edits.");
        for(TActorIterator<ATSAVAudioActor> It(World);It;++It)
        {
            ATSAVAudioActor* A=*It;
            auto* Obj=A->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(!Obj || Obj->ObjectId.ToString()!=Id)continue;
            if(Obj->bLocked||!CanEditCoverage(A))return TEXT("Unlock this speaker and check scale and mount orientation in the room.");
            if(Key!=CoverageKey(A))return TEXT("This speaker moved or changed. Refresh before applying.");
            double X,Y,Z,Yaw,Tilt;
            const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
            if(!Req->TryGetNumberField(TEXT("x"),X)||!Req->TryGetNumberField(TEXT("y"),Y)||
               !Req->TryGetNumberField(TEXT("z"),Z)||!Req->TryGetNumberField(TEXT("yaw"),Yaw)||
               !Req->TryGetNumberField(TEXT("tilt"),Tilt)||!Req->TryGetArrayField(TEXT("jointAnglesDeg"),Values)||
               !Values||Values->Num()!=A->GetCount()-1||!FMath::IsFinite(X)||!FMath::IsFinite(Y)||
               !FMath::IsFinite(Z)||!FMath::IsFinite(Yaw)||!FMath::IsFinite(Tilt)||
               FMath::Abs(X)>10000||FMath::Abs(Y)>10000||Z<0||Z>1000||FMath::Abs(Yaw)>3600)
                return TEXT("Check position, height, rotation and cabinet count.");
            TArray<float> Angles;
            for(const auto& Val:*Values)
            {
                if(!Val || Val->Type!=EJson::Number || !FMath::IsFinite(Val->AsNumber()))return TEXT("Enter an angle for each joint.");
                Angles.Add(Val->AsNumber());
            }
            auto* Cmd=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
            const FString Before=A->CaptureTSAVState();
            const FTransform Pose=A->GetActorTransform();
            const FString Product=A->GetModel()->Id;
            const bool bSameAngles=FMath::IsNearlyEqual(float(Tilt),A->GetTiltDeg(),.0001f) && Angles==A->GetJointAnglesDeg();
            if(A->IsSideways() && Tilt!=0.) return TEXT("A rotated front fill rests level on its side. Use yaw to aim it.");
            if(!Cmd || !FTSAVAudioCatalog::Valid(A->GetCount(),A->GetSplayDeg(),Tilt,Angles)||
               !A->Configure(Product,A->GetCount(),A->GetSplayDeg(),A->IsFlown(),Tilt,Angles,
                   FMath::Max(1,A->GetMotorCount()),bSameAngles ? A->GetPickPoint() : 0,A->IsSideways()))
                return TEXT("Use 0 to 15 degrees per joint, top tilt -45 to 75, bottom tilt up to 85.");
            A->SetActorLocationAndRotation(FVector(X,Y,Z)*100.,FRotator(0,Yaw,0));
            Cmd->CommitAppliedActorStates({A},{Before},FText::FromString(TEXT("PA coverage and splay")),{Pose});
            return FString();
        }
        return TEXT("This speaker is no longer in the room.");
    }
    static void Dims(FObj Item,double W,double D,double H)
    {
        Item->SetNumberField(TEXT("width"),W*.01);Item->SetNumberField(TEXT("depth"),D*.01);Item->SetNumberField(TEXT("height"),H*.01);
    }
    template<typename T>
    static void LED(FObj D,const T& Panel,int X,int Y,bool Towers)
    {
        D->SetNumberField(TEXT("panelWatts"),Panel.PanelWatts);
        D->SetNumberField(TEXT("panelPowerFactor"),Panel.PanelPowerFactor);
        D->SetNumberField(TEXT("circuitVolts"),Panel.CircuitVolts);
        D->SetNumberField(TEXT("panelsPerCircuit"),Panel.PanelsPerCircuit);
        D->SetBoolField(TEXT("panelPowerConfirmed"),Panel.bPanelPowerConfirmed);
        D->SetNumberField(TEXT("columns"),X);D->SetNumberField(TEXT("rows"),Y);
        D->SetBoolField(TEXT("useFantekTowers"),Towers);
    }
    static void Dispose(FSocket*& Socket)
    {
        if(Socket){Socket->Close();ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);Socket=nullptr;}
    }
    static FString Asset(const FString& Name)
    {
        FString Text;
        for(const FString& Path : { FPaths::Combine(FPaths::RootDir(),TEXT("ShowPlanner"),Name),
                                     FPaths::Combine(FPaths::ProjectDir(),TEXT("Build/ShowPlanner"),Name)})
        {
            if(!FFileHelper::LoadFileToString(Text,*Path))continue;
            if(Name==TEXT("index.html"))
            {
                TArray<uint8> Image;
                const FString Icon=FPaths::GetPath(Path)/TEXT("AppIcon.png");
                if(FFileHelper::LoadFileToArray(Image,*Icon))
                    Text.ReplaceInline(TEXT("/AppIcon.png"),*(TEXT("data:image/png;base64,")+FBase64::Encode(Image)));
            }
            break;
        }
        return Text;
    }
}

TSharedRef<FJsonObject> UTSAVPlanningSubsystem::Snapshot() const
{
    using namespace TSAVPlanning;
    auto* Doc=GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
    auto Scene=MakeShared<FJsonObject>();
    Scene->SetBoolField(TEXT("imperial"),TSAVUnits::Feet());
    Scene->SetStringField(TEXT("name"),Doc->GetProjectName());
    Scene->SetStringField(TEXT("id"),Doc->GetProjectId().ToString());
    auto Room=MakeShared<FJsonObject>();
    Room->SetNumberField(TEXT("width"),20);Room->SetNumberField(TEXT("depth"),30);
    Room->SetNumberField(TEXT("cx"),0);Room->SetNumberField(TEXT("cy"),0);
    Room->SetBoolField(TEXT("estimated"),true);
    TSharedPtr<FJsonObject> ImportedBounds;
    TArray<TSharedPtr<FJsonValue>> Devices;
    const auto* Catalog=Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
    for(TActorIterator<AActor> It(GetWorld());It;++It)
    {
        AActor* Actor=*It;
        auto* Obj=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
        if(!Obj || !Obj->ObjectId.IsValid())continue;
        const FString Id=Obj->ObjectId.ToString();
        const FString Title=Obj->DisplayName.ToString();
        const FVector Position=Actor->GetActorLocation();
        FVector Scale=Actor->GetActorScale3D().GetAbs();
        auto Device=[&](FString Category,FString Key,FString Name,int32 Qty=1,FString Suffix=TEXT("")) -> FObj
        {
            FObj D=MakeShared<FJsonObject>(); Devices.Add(MakeShared<FJsonValueObject>(D));
            D->SetStringField(TEXT("id"),Id+Suffix);D->SetStringField(TEXT("name"),Title+Suffix);
            D->SetStringField(TEXT("key"),Key);D->SetStringField(TEXT("category"),Category);
            D->SetStringField(TEXT("model"),Name); D->SetNumberField(TEXT("qty"),Qty);
            D->SetNumberField(TEXT("yaw"),Actor->GetActorRotation().Yaw);
            Loc(D,Position);return D;
        };
        auto Contacts=[&](FObj D,const TArray<FVector>& Points,const TCHAR* Field)
        {
            if(Points.IsEmpty())return;
            TArray<TSharedPtr<FJsonValue>> Coordinates;
            Coordinates.Reserve(Points.Num()*3);
            const FTransform Pose=Actor->GetActorTransform();
            for(const FVector& Point:Points)
            {
                const FVector P=Pose.TransformPosition(Point);
                for(int Axis=0;Axis<3;++Axis)
                    Coordinates.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(P[Axis]*10)*.001));
            }
            D->SetArrayField(Field,Coordinates);
        };
        if(const auto* Piece=Cast<ATSAVEventScenery>(Actor))
        {
            auto& S=Piece->GetSettings();
            if(S.Kind==ETSAVEventPiece::Room || S.Kind==ETSAVEventPiece::Outdoor)
            {
                Room->SetNumberField(TEXT("width"),S.Width*Scale.Y*.01);Room->SetNumberField(TEXT("depth"),S.Depth*Scale.X*.01);
                Room->SetNumberField(TEXT("cx"),Position.X*.01);Room->SetNumberField(TEXT("cy"),Position.Y*.01);
                Room->SetBoolField(TEXT("estimated"),false);
                Device(TEXT("Venue"),TEXT("venue"),Title,0)->SetBoolField(TEXT("powered"),false);
                continue;
            }
            if(S.Kind==ETSAVEventPiece::Audience){Device(TEXT("Audience"),TEXT("audience"),Title,0)->SetBoolField(TEXT("powered"),false);continue;}
            if(S.Kind==ETSAVEventPiece::CustomFurniture)
            {
                const auto& Item=TSAVFurnish::Item(S.FurnitureType);
                auto Entry=Device(TEXT("Furniture"),Item.Stock,Item.Name,S.Count);
                if(Piece->GetSeatContacts().IsEmpty())Contacts(Entry,S.Contacts,TEXT("furniturePoints"));
                else Contacts(Entry,Piece->GetSeatContacts(),TEXT("seats"));
                Dims(Entry,S.Width*Scale.Y,S.Depth*Scale.X,S.Height*Scale.Z);
                Entry->SetBoolField(TEXT("powered"),false);
                continue;
            }
            const int32 PerTable=FTSAVEventBuilder::SeatsPerTable(S.Kind);
            if(S.Kind==ETSAVEventPiece::Seats || S.Kind==ETSAVEventPiece::Chevron || PerTable>0)
            {
                auto Seating=Device(TEXT("Furniture"),TEXT("seat"),TEXT("Chair"),S.Count);
                Seating->SetBoolField(TEXT("powered"),false);
                Contacts(Seating,Piece->GetSeatContacts(),TEXT("seats"));
                Seating->SetNumberField(TEXT("seatsPerTable"),PerTable);
            Seating->SetNumberField(TEXT("seatsPerRow"),S.Columns*FMath::Max(1,PerTable));
                if(PerTable>0)
                {
                    const bool Desk=S.Kind==ETSAVEventPiece::Classroom,Long=S.Kind==ETSAVEventPiece::Communal;
                    Device(TEXT("Furniture"),Desk?TEXT("desk"):Long?TEXT("banquet"):TEXT("round"),
                        Desk?TEXT("Classroom desk"):Long?TEXT("Banquet table"):TEXT("Round table"),
                        FMath::DivideAndRoundUp(S.Count,PerTable),TEXT(" / tables"))->SetBoolField(TEXT("powered"),false);
                }
                continue;
            }
            FString Label=StaticEnum<ETSAVEventPiece>()->GetNameStringByValue(int64(S.Kind));
            FString Category=TEXT("Scenery");
            if(S.Kind==ETSAVEventPiece::ControlDesk){Category=TEXT("FOH"); Label=TEXT("FOH workstation set");}
            if(S.Kind==ETSAVEventPiece::CameraRiser){Category=TEXT("Staging"); Label=TEXT("4 x 4 ft camera riser");}
            if(S.Kind==ETSAVEventPiece::OperatorDeck){Category=TEXT("Staging"); Label=TEXT("4 x 4 ft operator deck");}
            if(S.Kind==ETSAVEventPiece::CameraPole){Category=TEXT("Video"); Label=S.Count==2 ? TEXT("Dual PTZ Schedule 40 pole with 18 in plate") : TEXT("PTZ Schedule 40 pole with 18 in plate");}
            if(S.Kind==ETSAVEventPiece::CameraStand){Category=TEXT("Video"); Label=TEXT("Camera tripod");}
            if(S.Kind==ETSAVEventPiece::SoundStack){Category=TEXT("Audio");Label=TEXT("PA stack (generic)");}
            FObj Entry=Device(Category,TEXT("set:")+Label,Label);
            Dims(Entry,S.Width*Scale.Y,S.Depth*Scale.X,S.Height*Scale.Z);
            if(S.Kind==ETSAVEventPiece::OperatorDeck || S.Kind==ETSAVEventPiece::CameraRiser ||
               S.Kind==ETSAVEventPiece::CameraPole || S.Kind==ETSAVEventPiece::CameraStand)
                Entry->SetBoolField(TEXT("powered"),false);
            if(S.Kind==ETSAVEventPiece::OperatorDeck)
            {
                const int32 Steps=FTSAVEventVideo::StairSteps(S.Height);
                const float Run=Steps*FTSAVEventVideo::Tread;
                const bool Rear=S.Columns==1;
                const float Offset=(FTSAVEventVideo::RiserSide+Run)*.5f;
                auto Flight=Device(TEXT("Staging"),FString::Printf(TEXT("operator-stairs-%d"),Steps),
                    FString::Printf(TEXT("Camera operator stairs (%d treads)"),Steps),1,TEXT(" / stairs"));
                Flight->SetBoolField(TEXT("powered"),false);
                Flight->SetBoolField(TEXT("part"),true);
                Dims(Flight,(Rear ? FTSAVEventVideo::StairWidth : Run)*Scale.Y,(Rear ? Run : FTSAVEventVideo::StairWidth)*Scale.X,S.Height*Scale.Z);
                Loc(Flight,Actor->GetActorTransform().TransformPosition(Rear ? FVector(-Offset,0,0) : FVector(0,S.Columns==2 ? -Offset : Offset,0)));
            }
            if(S.Kind==ETSAVEventPiece::ControlDesk)
            {
                Loc(Entry,Position+FVector(0,0,Piece->GetFOHHeightCm()*Scale.Z));
                const auto& Station=Piece->GetFOHSpec();
                if (Station.LegacyTableWidth==0.f)
                {
                    auto Tables=Device(TEXT("Furniture"),TEXT("foh-table-8ft"),TEXT("8 ft FOH table"),Station.TableCount,TEXT(" / tables"));
                    Dims(Tables,FTSAVFOHStage::TableLength*Scale.Y,90.*Scale.X,76.*Scale.Z);
                    Loc(Tables,Position+FVector(0,0,Station.Top()*Scale.Z));
                    Tables->SetBoolField(TEXT("powered"),false);
                    Tables->SetBoolField(TEXT("part"),true);
                }
                for(const auto& Item:Piece->GetFOHItems())
                {
                    auto Part=Device(TEXT("Stage"),Item.Key,Item.Label,Item.Qty,TEXT(" / ")+Item.Key);
                    Part->SetStringField(TEXT("name"),Title+TEXT(" / ")+Item.Label);
                    Part->SetBoolField(TEXT("powered"),false);Part->SetBoolField(TEXT("part"),true);
                }
            }
            if(Category==TEXT("Scenery") && S.Kind!=ETSAVEventPiece::Backdrop) Entry->SetBoolField(TEXT("powered"),false);
        }
        else if(auto* Drape=Cast<ATSAVDrape>(Actor))
            Drape->AppendPlannerDevices(Devices,Id,Title);
        else if(auto* Stage=Cast<ATSAVStage>(Actor))
        {
            const auto& S=Stage->GetSpec();
            auto Deck=Device(TEXT("Stage"),TEXT("stage:assembly"),TEXT("Stage"),0);
            Deck->SetBoolField(TEXT("powered"),false);
            if(!Scale.Equals(FVector::OneVector,.001))Deck->SetStringField(TEXT("review"),TEXT("Stage is scaled. Reset scale to 1 and use Decks to match the equipment list to physical dimensions."));
            Dims(Deck,S.Width*Scale.Y,S.Depth*Scale.X,S.Height*Scale.Z);
            for(const auto& Item:Stage->GetItems())
            {
                auto Part=Device(TEXT("Stage"),Item.Key,Item.Label,Item.Qty,TEXT(" / ")+Item.Key);
                Part->SetStringField(TEXT("name"),Title+TEXT(" / ")+Item.Label);
                Part->SetBoolField(TEXT("powered"),false);
                Part->SetBoolField(TEXT("part"),true);
            }
        }
        else if(auto* Rig=Cast<ATSAVF34Rig>(Actor))
        {
            Rig->AppendPlannerDevices(Devices,Id,Title);
        }
        else if(auto* Model=Cast<ATSAVModel>(Actor))
        {
            const auto& S=Model->GetSpec();
            const FVector Size=Model->GetSizeCm();
            if(!S.bStage)
            {
                const FBox Bounds=S.HasRoomBounds()?Model->GetInteriorWorldBounds():Model->GetComponentsBoundingBox(true);
                if(Bounds.IsValid && Bounds.GetSize().GetMin()>=0 && Bounds.GetSize().X>0 && Bounds.GetSize().Y>0)
                {
                    ImportedBounds=MakeShared<FJsonObject>();
                    ImportedBounds->SetNumberField(TEXT("width"),Bounds.GetSize().Y*.01);
                    ImportedBounds->SetNumberField(TEXT("depth"),Bounds.GetSize().X*.01);
                    ImportedBounds->SetNumberField(TEXT("cx"),Bounds.GetCenter().X*.01);
                    ImportedBounds->SetNumberField(TEXT("cy"),Bounds.GetCenter().Y*.01);
                    ImportedBounds->SetBoolField(TEXT("estimated"),false);
                }
            }
            FObj D=S.bInventory?Device(S.bStage?TEXT("Stage asset"):TEXT("Venue"),S.Key,S.Name):
                Device(TEXT("Model"),S.Key,S.Name,0);
            D->SetBoolField(TEXT("powered"),false);
            D->SetBoolField(TEXT("venueMesh"),!S.bStage);
            if(S.bStage)
            {
                const FBox Bounds=Model->GetComponentsBoundingBox(true);
                if(Bounds.IsValid)
                {
                    auto Shape=MakeShared<FJsonObject>();
                    Loc(Shape,Bounds.GetCenter());
                    Dims(Shape,Bounds.GetSize().Y,Bounds.GetSize().X,Bounds.GetSize().Z);
                    D->SetObjectField(TEXT("scenicBounds"),Shape);
                }
            }
            if(S.bInventory)
            {
                Dims(D,Size.Y,Size.X,Size.Z);
                D->SetNumberField(TEXT("massKg"),S.MassKg);
            }
        }
        else if(auto* A=Cast<ATSAVAudioActor>(Actor))
        {
            const auto* M=A->GetModel(); if(!M)continue;
            auto D=Device(TEXT("Audio"),TEXT("pa:")+M->Id,M->Model,A->GetCount());
            D->SetStringField(TEXT("brand"),M->Brand);D->SetStringField(TEXT("source"),M->Source);
            D->SetNumberField(TEXT("massKg"),M->MassKg);D->SetBoolField(TEXT("estimated"),M->bEstimated);
            D->SetBoolField(TEXT("powered"),M->bPowered && !M->bRemoteDC);D->SetBoolField(TEXT("remoteDC"),M->bRemoteDC);
            D->SetBoolField(TEXT("speaker"),M->Kind!=ETSAVAudioKind::Amp && M->Kind!=ETSAVAudioKind::Processor);
            D->SetBoolField(TEXT("flown"),A->IsFlown());D->SetNumberField(TEXT("splay"),A->GetSplayDeg());
            D->SetNumberField(TEXT("tilt"),A->GetTiltDeg());
            D->SetNumberField(TEXT("motors"),A->GetMotorCount());
            D->SetNumberField(TEXT("pickPoint"),A->GetPickPoint());
            D->SetBoolField(TEXT("sideways"),A->IsSideways());
            TArray<FVector> PAHoists;
            A->GetMotorPositions(PAHoists);
            for(int32 I=0;I<PAHoists.Num();++I)
            {
                auto Motor=Device(TEXT("Hoist"),TEXT("pa:chain-hoist"),TEXT("PA chain hoist"),1,
                    FString::Printf(TEXT(" / Motor %d"),I+1));
                Loc(Motor,PAHoists[I]);
                Motor->SetBoolField(TEXT("part"),true);
                Motor->SetBoolField(TEXT("powered"),true);
                Motor->SetBoolField(TEXT("estimated"),true);
            }
            const TCHAR* Kinds[]={TEXT("Array"),TEXT("Sub"),TEXT("Monitor"),TEXT("Fill"),TEXT("Amp"),TEXT("Processor")};
            D->SetStringField(TEXT("audioKind"),Kinds[static_cast<uint8>(M->Kind)]);
            D->SetStringField(TEXT("coverageKey"),CoverageKey(A));
            D->SetBoolField(TEXT("locked"),Obj->bLocked);
            D->SetBoolField(TEXT("coverageEditable"),CanEditCoverage(A) && !Obj->bLocked);
            if(auto* Local=GetGameInstance()->GetFirstGamePlayer())
                if(auto* Selection=Local->GetSubsystem<UTSAVSelectionSubsystem>();Selection && Selection->GetPrimarySelection()==A)
                    Scene->SetStringField(TEXT("coverageSelection"),Id);
            TArray<FTransform> Faces;
            const FVector Cabinet=A->GetCabinetFaces(Faces);
            D->SetNumberField(TEXT("cabinetHeight"),Cabinet.Z*.01);
            D->SetNumberField(TEXT("cabinetDepth"),Cabinet.X*.01);
            D->SetNumberField(TEXT("cabinetWidth"),Cabinet.Y*.01);
            TArray<TSharedPtr<FJsonValue>> Boxes;
            for(const auto& Face:Faces)
            {
                auto Box=MakeShared<FJsonObject>();Loc(Box,Face.GetLocation());
                const FRotator R=Face.Rotator();
                Box->SetNumberField(TEXT("yaw"),R.Yaw);
                Box->SetNumberField(TEXT("tilt"),R.Pitch);
                Boxes.Add(MakeShared<FJsonValueObject>(Box));
            }
            D->SetArrayField(TEXT("cabinets"),Boxes);
            TArray<TSharedPtr<FJsonValue>> Joints;
            for(float Angle:A->GetJointAnglesDeg())Joints.Add(MakeShared<FJsonValueNumber>(Angle));
            D->SetArrayField(TEXT("jointAnglesDeg"),Joints);
            FVector Size=FTSAVAudioCatalog::SizeCm(*M,A->GetCount(),A->GetSplayDeg(),A->IsFlown(),A->GetTiltDeg(),A->GetJointAnglesDeg(),A->IsSideways());
            Dims(D,Size.Y,Size.X,Size.Z);
        }
        else if(auto* Monitor=Cast<ATSAVConfidenceMonitor>(Actor))
        {
            const float Diagonal=Monitor->GetDiagonalInches();
            const FVector Size=ATSAVConfidenceMonitor::SizeCm(Diagonal);
            auto D=Device(TEXT("Video"),FString::Printf(TEXT("confidence:%.1f"),Diagonal),
                FString::Printf(TEXT("%.1f in confidence monitor"),Diagonal));
            Dims(D,Size.Y*Scale.Y,Size.X*Scale.X,Size.Z*Scale.Z);
        }
        else if(auto* Screen=Cast<ATSAVProjection>(Actor))
        {
            const auto& P=Screen->GetSpec();
            const FString Size=FString::Printf(TEXT("%.1f x %.1f cm"),P.Width,P.Height);
            const FString DisplaySize=FString::Printf(TEXT("%.2f x %.2f %s"),TSAVUnits::ToDisplay(P.Width),TSAVUnits::ToDisplay(P.Height),TSAVUnits::DistanceUnit());
            auto D=Device(TEXT("Video"),TEXT("screen:")+Size,TEXT("Screen ")+DisplaySize);
            Dims(D,P.Width,6,P.Height);D->SetBoolField(TEXT("powered"),false);
            // Preserve pitch, roll and physical scale when tracing a projection grid.
            const FTransform ScreenPose=Screen->GetActorTransform();
            auto Right=MakeShared<FJsonObject>(),Up=MakeShared<FJsonObject>();
            Loc(Right,ScreenPose.TransformVector(FVector(0,P.Width,0)));
            Loc(Up,ScreenPose.TransformVector(FVector(0,0,P.Height)));
            D->SetObjectField(TEXT("rightEdge"),Right);
            D->SetObjectField(TEXT("upEdge"),Up);
            auto Lens=Device(TEXT("Video"),TEXT("projector:")+P.Projector,P.Projector,1,TEXT(" / lens"));
            Loc(Lens,Screen->LensWorld());Lens->SetNumberField(TEXT("throw"),P.Distance*.01);
        }
        else if(auto* Wall=Cast<ATSAVLEDWall>(Actor))
        {
            const FIntPoint Pixels=Wall->GetWallResolutionPixels();
            const int X=FMath::Max(1,Wall->Columns),Y=FMath::Max(1,Wall->Rows);
            const FString Panel=FString::Printf(TEXT("LED %.1f x %.1f mm / %d x %d px"),Wall->GetEffectivePanelWidthCm()*10,Wall->GetEffectivePanelHeightCm()*10,Pixels.X/X,Pixels.Y/Y);
            // Inventory matching uses a stable key even when the displayed unit changes.
            const FString PanelLabel=TSAVUnits::Feet()?FString::Printf(TEXT("LED %.3f x %.3f in / %d x %d px"),Wall->GetEffectivePanelWidthCm()/2.54,Wall->GetEffectivePanelHeightCm()/2.54,Pixels.X/X,Pixels.Y/Y):Panel;
            auto D=Device(TEXT("Video"),TEXT("panel:")+Panel,PanelLabel,Wall->PanelLinks.Num());
            LED(D,*Wall,X,Y,Wall->bUseFantekTowers);
            const auto Resolution=Wall->GetEffectivePanelResolution();
            D->SetNumberField(TEXT("tilePixels"),double(Resolution.X)*Resolution.Y);
            D->SetNumberField(TEXT("tileWidth"),Resolution.X);
            D->SetNumberField(TEXT("tileHeight"),Resolution.Y);
            D->SetNumberField(TEXT("canvasWidth"),Wall->CanvasResolution.X);
            D->SetNumberField(TEXT("canvasHeight"),Wall->CanvasResolution.Y);
            D->SetBoolField(TEXT("canvasMapped"),Wall->bUseCanvasMapping);
            D->SetBoolField(TEXT("canvasValid"),Wall->IsCanvasMappingValid());
            D->SetNumberField(TEXT("cabinetWidth"),Wall->GetEffectivePanelWidthCm()*Scale.Y*.01);
            D->SetNumberField(TEXT("cabinetHeight"),Wall->GetEffectivePanelHeightCm()*Scale.Z*.01);
            D->SetNumberField(TEXT("cabinetDepth"),Wall->GetEffectivePanelDepthCm()*Scale.X*.01);
            TArray<TSharedPtr<FJsonValue>> Patch;
            TArray<TSharedPtr<FJsonValue>> Grid;
            for(const auto& Link:Wall->PanelLinks)
            {
                TArray<TSharedPtr<FJsonValue>> Tile;
                Tile.Add(MakeShared<FJsonValueNumber>(Link.GridPosition.X));
                Tile.Add(MakeShared<FJsonValueNumber>(Link.GridPosition.Y));
                Grid.Add(MakeShared<FJsonValueArray>(Tile));
                const FVector P=Wall->GetActorTransform().TransformPosition(Link.RearSocket);
                const int32 Cell=Link.GridPosition.X+X*Link.GridPosition.Y;
                const FIntPoint Data=Wall->CabinetDataLinks.IsValidIndex(Cell) ?
                    Wall->CabinetDataLinks[Cell] : FIntPoint::ZeroValue;
                // Physical index matches panelGrid. Crop XY, world socket XYZ,
                // orientation, then the optional one-based manual signal patch.
                for(double Value:{double(Link.CanvasPixelPosition.X),double(Link.CanvasPixelPosition.Y),
                    P.X*.01,P.Y*.01,P.Z*.01,double(Link.ColumnAngleDegrees),double(Link.RowAngleDegrees),
                    double(Data.X),double(Data.Y)})
                    Patch.Add(MakeShared<FJsonValueNumber>(Value));
            }
            D->SetArrayField(TEXT("cabinetMap"),Patch);
            D->SetArrayField(TEXT("panelGrid"),Grid);
            const int32 FirstSupport=Devices.Num();
            Wall->AppendSupportDevices(Devices,D);
            for(int32 Index=FirstSupport;Index<Devices.Num();++Index)
            {
                const auto Part=Devices[Index]->AsObject();
                const FString PartKey=Part->GetStringField(TEXT("key"));
                FString Display;
                if(PartKey.StartsWith(TEXT("led:flybar:"))&&TSAVUnits::Feet())
                    Display=FString::Printf(TEXT("LED fly bar / %.3f in"),Wall->GetEffectivePanelWidthCm()/2.54);
                if(PartKey==TEXT("rig:gac-flex-3")&&!TSAVUnits::Feet())Display=TEXT("GAC Flex steel-core spanset / 0.9144 m");
                if(PartKey==TEXT("rig:shackle-5-8")&&!TSAVUnits::Feet())Display=TEXT("Bow shackle / 15.875 mm");
                if(!Display.IsEmpty())
                {
                    Part->SetStringField(TEXT("name"),Title+TEXT(" / ")+Display);
                    Part->SetStringField(TEXT("model"),Display);
                }
            }
            Dims(D,Wall->GetWallWidthCm(),Wall->GetEffectivePanelDepthCm(),Wall->GetWallHeightCm());
        }
        else if(auto* Spot=Cast<ATSAVDMXFixture>(Actor))
        {
            FString K=Spot->FixtureDefinitionId.ToString();
            const auto* Data=Catalog?Catalog->FindFixture(Spot->FixtureDefinitionId):nullptr;
            auto D=Device(Spot->IsShowAccessory()?TEXT("Accessories"):TEXT("Lighting"),TEXT("light:")+K,Data?Data->DisplayName.ToString():K);
            if(const auto* Beam=Spot->GetBeamLightComponent())
            {
                const auto Aim=Beam->GetForwardVector().Rotation();
                D->SetNumberField(TEXT("beamYaw"),Aim.Yaw);
                D->SetNumberField(TEXT("beamPitch"),Aim.Pitch);
                D->SetNumberField(TEXT("beamAngle"),Beam->OuterConeAngle*2.f);
                D->SetNumberField(TEXT("beamLevel"),Beam->IsVisible()?FMath::Clamp(Beam->Intensity/FMath::Max(Spot->MaximumIntensityLumens,1.f),0.f,1.f):0.f);
            }
            if(Spot->IsShowAccessory() && Data && Data->bReviewPatch && Data->SourceWatts==0)D->SetBoolField(TEXT("powered"),false);
            if(Data)D->SetStringField(TEXT("brand"),Data->Manufacturer.ToString());
            if(const auto* Patch=Spot->GetFixturePatch())
            {
                D->SetNumberField(TEXT("universe"),Patch->GetUniverseID());
                D->SetNumberField(TEXT("address"),Patch->GetStartingChannel());
                D->SetNumberField(TEXT("span"),Patch->GetChannelSpan());
                if(const auto* Mode=Patch->GetActiveMode())D->SetStringField(TEXT("mode"),Mode->ModeName);
            }
            if(Data && Data->SourceWatts>0)
            {
                D->SetNumberField(TEXT("watts"),Data->SourceWatts);
                D->SetStringField(TEXT("review"),TEXT("GDTF power estimate. Confirm the fixture input rating before allocating power."));
            }
        }
        else if(const auto* Scenic=Cast<ATSAVSceneGenerator>(Actor))
        {
            auto& S=Scenic->Settings;
            if(S.Kind==ETSAVScenicKind::Crowd){Device(TEXT("Audience"),TEXT("crowd"),Title,0)->SetBoolField(TEXT("powered"),false);continue;}
            const FString Item=StaticEnum<ETSAVScenicKind>()->GetNameStringByValue(int64(S.Kind));
            const FString Label=FString::Printf(TEXT("%s %.2f x %.2f x %.2f m"),*Item,S.Width*.01,S.Depth*.01,S.Height*.01);
            auto D=Device(S.Kind==ETSAVScenicKind::Stage?TEXT("Stage"):TEXT("Rig & stage"),TEXT("scenic:")+Label,FString::Printf(TEXT("%s %.2f x %.2f x %.2f %s"),*Item,TSAVUnits::ToDisplay(S.Width),TSAVUnits::ToDisplay(S.Depth),TSAVUnits::ToDisplay(S.Height),TSAVUnits::DistanceUnit()));
            Dims(D,S.Width*Scale.Y,S.Depth*Scale.X,S.Height*Scale.Z);
            // These older scenic generators use local X for width. Keep
            // inventory dimensions unchanged and export the moving body
            // separately. A looping animation uses a stable zero reference.
            if(S.Kind==ETSAVScenicKind::Lift || S.Kind==ETSAVScenicKind::Rail)
            {
                const bool Lift=S.Kind==ETSAVScenicKind::Lift;
                const double H=Lift?FMath::Min(FMath::Min3(S.Thickness,S.Width,S.Depth),S.Height):S.Height;
                const FVector Offset=S.bAnimate?(Lift?FVector::ZeroVector:FVector(-.5*S.Width,0,0)):Scenic->GetMotionOffset();
                const auto Pose=Scenic->GetActorTransform();
                auto Moving=MakeShared<FJsonObject>();
                Loc(Moving,Pose.TransformPosition(Offset+FVector(0,0,H*.5)));
                Dims(Moving,S.Depth*Scale.Y,(Lift?S.Width:S.Depth)*Scale.X,H*Scale.Z);
                Moving->SetNumberField(TEXT("yaw"),Pose.Rotator().Yaw);
                Moving->SetNumberField(TEXT("stroke"),(Lift?S.Height*Scale.Z:S.Width*Scale.X)*.01);
                Moving->SetNumberField(TEXT("position"),S.bAnimate?0.:double(S.Position));
                Moving->SetBoolField(TEXT("animated"),S.bAnimate);
                Moving->SetBoolField(TEXT("lift"),Lift);
                D->SetObjectField(TEXT("movingBody"),Moving);
            }
            if(S.Kind!=ETSAVScenicKind::Lift)D->SetBoolField(TEXT("powered"),false);
        }
        else if(Cast<ATSAVVideoSwitcher>(Actor))Device(TEXT("Video"),TEXT("switcher"),TEXT("Video switcher"));
        else if(auto* Camera=Cast<ATSAVCameraActor>(Actor))
            Device(TEXT("Video"),Camera->IsPTZ()?TEXT("ptz-camera"):TEXT("camera"),Camera->IsPTZ()?TEXT("PTZ camera"):TEXT("Camera"));
        else if(auto* Single=Cast<ATSAVLEDPanel>(Actor))
        {
            const FIntPoint R=Single->GetNativePixelResolution();
            const FString Label=FString::Printf(TEXT("LED %.1f x %.1f mm / %d x %d px"),Single->GetEffectiveWidthCm()*10,Single->GetEffectiveHeightCm()*10,R.X,R.Y);
            const FString PanelLabel=TSAVUnits::Feet()?FString::Printf(TEXT("LED %.3f x %.3f in / %d x %d px"),Single->GetEffectiveWidthCm()/2.54,Single->GetEffectiveHeightCm()/2.54,R.X,R.Y):Label;
            auto D=Device(TEXT("Video"),TEXT("panel:")+Label,PanelLabel);
            LED(D,*Single,1,1,false);
            Dims(D,Single->GetEffectiveWidthCm(),Single->GetEffectiveDepthCm(),Single->GetEffectiveHeightCm());
        }
        else
        {
            const bool Fixture=Obj->ObjectType==ETSAVObjectType::Fixture;
            const FString ClassName=Actor->GetClass()->GetName();
            Device(Fixture?TEXT("Lighting"):TEXT("Other"),Fixture?ClassName:TEXT("prop:")+Title,Fixture?ClassName:Title);
        }
    }
    Scene->SetObjectField(TEXT("room"),ImportedBounds?ImportedBounds.ToSharedRef():Room);
    if (auto* Time=GetWorld()->GetSubsystem<UTSAVTimeline>()) for (const auto& P:Time->GetData().Props)
    {
        auto Item=MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("id"),P.Id.ToString());
        Item->SetStringField(TEXT("name"),P.Name);
        Item->SetStringField(TEXT("key"),TEXT("blocking:")+(P.Name.StartsWith(TEXT("Handheld"))?FString(TEXT("mic")):P.Name.StartsWith(TEXT("Tablet"))?FString(TEXT("tablet")):FString(TEXT("folder"))));
        Item->SetStringField(TEXT("model"),P.Name);
        Item->SetStringField(TEXT("category"),TEXT("Props"));
        Item->SetNumberField(TEXT("qty"),1);
        Item->SetBoolField(TEXT("powered"),false);
        Item->SetBoolField(TEXT("part"),true);
        Loc(Item,P.Keys.IsEmpty()?FVector::ZeroVector:P.Keys[0].Position);
        Devices.Add(MakeShared<FJsonValueObject>(Item));
    }
    Scene->SetArrayField(TEXT("devices"),Devices);
    return Scene;
}

void UTSAVPlanningSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Collection.InitializeDependency<UTSAVProjectSubsystem>();
    TSAVUnits::OnChanged().AddUObject(this,&UTSAVPlanningSubsystem::UnitsChanged);
    HandleTicker=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this,&UTSAVPlanningSubsystem::Tick));
}
void UTSAVPlanningSubsystem::Deinitialize()
{
    CrewVideoLease.Reset();
    CrewHost.Reset();
    CrewRelay.Reset();
    DeskMicrophone.Reset();
    TSAVUnits::OnChanged().RemoveAll(this);
    CloseWindow();
    FTSTicker::GetCoreTicker().RemoveTicker(HandleTicker);
    for(auto& C:Clients)TSAVPlanning::Dispose(C.Connection);
    Clients.Reset();
    TSAVPlanning::Dispose(Listener);
    Super::Deinitialize();
}
FString UTSAVPlanningSubsystem::OpenPlanner(bool Launch,FString Department)
{
    if(Launch) NextTab=(Department==TEXT("cable") || Department==TEXT("inventory") || Department==TEXT("rigging") || Department==TEXT("power") || Department==TEXT("coverage") || Department==TEXT("pa") || Department==TEXT("crew") || Department==TEXT("impact") || Department==TEXT("engineering") || Department==TEXT("floor") || Department==TEXT("analysis") || Department==TEXT("truck"))?Department:FString();
    if(TSAVPlanning::Asset(TEXT("index.html")).IsEmpty())return TEXT("ShowPlanner folder missing. Restore the complete app package.");
    if(!Listener)
    {
        Listener=FTcpSocketBuilder(TEXT("Event Production Planner"))
            .BoundToEndpoint(FIPv4Endpoint(FIPv4Address(127,0,0,1),0)).AsNonBlocking().Listening(16);
        if(!Listener)return TEXT("Could not open a local planning window. Check local permissions and try again.");
        Origin=FString::Printf(TEXT("http://127.0.0.1:%d"),Listener->GetPortNo());
        Secret=FGuid::NewGuid().ToString(EGuidFormats::Digits)+FGuid::NewGuid().ToString(EGuidFormats::Digits);
    }
    FString URL=Origin+TEXT("/#")+Secret;
    if(!Launch) return URL;
    return ShowWindowFor(URL);
}
FString UTSAVPlanningSubsystem::ToggleOverlay()
{
    bOverlay=!bOverlay;
    return bOverlay?TEXT("Cable routes visible. Edit paths in Show planner."):TEXT("Cable routes hidden.");
}
bool UTSAVPlanningSubsystem::Handle(const FString& Path,const FString& Body,FString& Response,int32& Code)
{
    using namespace TSAVPlanning;
    auto* Doc=GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
    if(!Doc)return false;
    auto Out=MakeShared<FJsonObject>();
    const FString Session=Doc->PlanSession.ToString();
    if(PlannerSession!=Doc->PlanSession){PlannerSession=Doc->PlanSession;LastPlannerEdit=0;}
    auto* Authority=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
    if(Authority && Authority->ShowLocked() && (Path==TEXT("/api/save")||Path==TEXT("/api/coverage")||Path==TEXT("/api/wall")))
    {Code=423;return false;}
    if(Path==TEXT("/api/station"))
    {
        const auto Memory=FPlatformMemory::GetStats();
        Out->SetStringField(TEXT("build"),TEXT("6.10.1"));
        Out->SetStringField(TEXT("gpu"),FPlatformMisc::GetPrimaryGPUBrand());
        Out->SetStringField(TEXT("processor"),FPlatformMisc::GetCPUBrand());
        Out->SetNumberField(TEXT("cpu"),FPlatformTime::GetCPUTime().CPUTimePct);
        Out->SetNumberField(TEXT("ram"),double(Memory.UsedPhysical)/1048576.);
        Out->SetNumberField(TEXT("free"),double(Memory.AvailablePhysical)/1048576.);
        const double Elapsed=FApp::GetDeltaTime();
        if(Elapsed>0.)Out->SetNumberField(TEXT("fps"),1./Elapsed);
        if(GDynamicRHI && FApp::CanEverRender())
        {
            const auto Cycles=RHIGetGPUFrameCycles();
            if(Cycles)Out->SetNumberField(TEXT("gpuMs"),FPlatformTime::ToMilliseconds(Cycles));
        }
    }
    else if(Path==TEXT("/api/crew-host") && (HasPlannerViews() || ScheduleView.IsValid()))
    {
        if(Body.Len()>32768){Code=400;return false;}
        if(!FTSAVCrewHost::Handle(CrewHost,CrewRelay,Parse(Body),Out,Code))return false;
    }
    else if(Path==TEXT("/api/crew-video") && (HasPlannerViews() || ScheduleView.IsValid()))
    {
        if(Body.Len()>2048){Code=400;return false;}
        if(!FTSAVCrewVideo::Handle(this,Parse(Body),Out,Code))return false;
    }
    else if(Path==TEXT("/api/broadcast65") && ScheduleView.IsValid())
    {
        if(!TSAVBroadcast65::Handle(GetWorld(),Body,Out,Code))return false;
    }
    else if(Path==TEXT("/api/studio65") || Path==TEXT("/api/build65"))
    {
        auto Req=Parse(Body);
        if(!Req || !Authority){Code=400;return false;}
        FString Expected;
        if(Req->TryGetStringField(TEXT("session"),Expected) && Expected!=Session){Code=409;return false;}
        TSAVStudio65::Handle(this,GetWorld(),Doc,Authority,Path.EndsWith(TEXT("build65")),Req.ToSharedRef(),Out);
    }
    else if(Path==TEXT("/api/live-snapshot"))
    {
        TSAVLiveSnapshot::Read(GetWorld(),Out);
    }
    else if(Path==TEXT("/api/asset") || Path==TEXT("/api/showlock"))
    {
        auto Req=Parse(Body);FString Expected;
        if(!Req||!Req->TryGetStringField(TEXT("session"),Expected)||Expected!=Session||!Authority){Code=409;return false;}
        if(Path==TEXT("/api/asset"))
        {
            if(!TSAVAssetCache::Handle(Req,Doc->GetProjectId().ToString(),Out)){Code=422;return false;}
        }
        else
        {
            bool Locked=false;FString Booking;
            if(!Req->TryGetStringField(TEXT("scope"),Booking)||Booking.IsEmpty()||Booking.Len()>600||
               !Req->TryGetBoolField(TEXT("locked"),Locked)||
               (Authority->ShowLocked()&&Authority->LockedBooking!=Booking)){Code=423;return false;}
            if(Locked && Authority->EditingTransform())Authority->CancelTransformTransaction();
            Authority->LockedBooking=Locked ? Booking : FString();
        }
    }
    else if(Path==TEXT("/api/collab"))
    {
        auto Req=Parse(Body); FString Expected;
        if(!Req||!Req->TryGetStringField(TEXT("session"),Expected)||Expected!=Session){Code=409;return false;}
        TSAVSharedLayout::Exchange(GetWorld(),GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>(),Req,Out);
    }
    else if(Path==TEXT("/api/microphone"))
    {
        if(!ControlDeskMicrophone(Parse(Body),Out))return false;
    }
    else if(Path.StartsWith(TEXT("/api/desk/")))
    {
        if(!HandleSchedule(Path,Body,Out,Code))return false;
    }
    else if(Path==TEXT("/api/load") || Path==TEXT("/api/scene"))
    {
        Out->SetObjectField(TEXT("scene"),Snapshot());
        if(Path==TEXT("/api/load"))
        {
            Out->SetStringField(TEXT("initialTab"),NextTab);
            NextTab.Reset();
            Out->SetBoolField(TEXT("embedded"),HasPlannerViews());
            Out->SetBoolField(TEXT("workbench"),PlannerView.IsValid() && !PlannerWindow.IsValid());
            TArray<TSharedPtr<FJsonValue>> Windows;
            for(const auto& Entry:Detached)Windows.Add(MakeShared<FJsonValueString>(Entry.Key));
            Out->SetArrayField(TEXT("detached"),Windows);
#if !UE_BUILD_SHIPPING
            Out->SetBoolField(TEXT("unitTest"),FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVUnitWindowQA")));
            Out->SetBoolField(TEXT("mapTest"),FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVWireMapQA")));
            Out->SetBoolField(TEXT("windowTest"),FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerWindowQA")));
#endif
            // Make the same product list available to warehouse users even before
            // placing an actor. Keep this out of the recurring scene refresh.
            TArray<TSharedPtr<FJsonValue>> Products;
            const TCHAR* KindNames[]={TEXT("Array"),TEXT("Sub"),TEXT("Monitor"),TEXT("Fill"),TEXT("Amp"),TEXT("Processor")};
            for(const auto& M:FTSAVAudioCatalog::All())
            {
                auto Product=MakeShared<FJsonObject>();
                Product->SetStringField(TEXT("key"),TEXT("pa:")+M.Id);
                Product->SetStringField(TEXT("name"),M.Label());
                Product->SetStringField(TEXT("category"),TEXT("Audio"));
                Product->SetStringField(TEXT("kind"),KindNames[int32(M.Kind)]);
                Product->SetStringField(TEXT("brand"),M.Brand);
                Product->SetStringField(TEXT("model"),M.Model);
                Product->SetStringField(TEXT("source"),M.Source);
                Product->SetBoolField(TEXT("estimated"),M.bEstimated);
                Product->SetBoolField(TEXT("powered"),M.bPowered && !M.bRemoteDC);
                Product->SetBoolField(TEXT("remoteDC"),M.bRemoteDC);
                Product->SetNumberField(TEXT("massKg"),M.MassKg);
                Product->SetNumberField(TEXT("widthMm"),FMath::RoundToDouble(M.WidthCm*100.)/10.);
                Product->SetNumberField(TEXT("depthMm"),FMath::RoundToDouble(M.DepthCm*100.)/10.);
                Product->SetNumberField(TEXT("heightMm"),FMath::RoundToDouble(M.HeightCm*100.)/10.);
                Products.Add(MakeShared<FJsonValueObject>(Product));
            }
            Out->SetArrayField(TEXT("audio"),Products);
            UTSAVCableSubsystem::Catalog(Out);
            auto Plan=Parse(Doc->PlanJson);
            if(!Plan && !Doc->PlanJson.IsEmpty()){Code=422;return false;}
            Out->SetObjectField(TEXT("plan"),Plan?Plan.ToSharedRef():MakeShared<FJsonObject>());
        }
    }
    else if(Path==TEXT("/api/field") && HasPlannerViews())
    {
        const auto Request=Parse(Body);
        FString Expected, Page;
        if (!Request || !Request->TryGetStringField(TEXT("session"),Expected) || Expected!=Session){Code=409;return false;}
        if (!Request->TryGetStringField(TEXT("page"),Page) || (Page!=TEXT("network") && Page!=TEXT("trace") && Page!=TEXT("impact"))){Code=400;return false;}
        Out->SetStringField(TEXT("message"),OpenSchedule(false,FName(*Page)));
    }
    else if(Path==TEXT("/api/window") && HasPlannerViews())
    {
        const auto Request=Parse(Body);
        FString Expected;
        if(!Request || !Request->TryGetStringField(TEXT("session"),Expected) || Expected!=Session){Code=409;return false;}
        if(!ControlWindow(Request)){Code=400;return false;}
    }
    else if((Path==TEXT("/api/crew-copy") || Path==TEXT("/api/package") || Path==TEXT("/api/export") || Path==TEXT("/api/pick") || Path==TEXT("/api/folder")) && (HasPlannerViews() || ScheduleView.IsValid()))
    {
        if(!HandleFiles(Path,Body,Out,Code))return false;
    }
    else if(Path==TEXT("/api/sightlines"))
    {
        auto Req=Parse(Body);
        FString Expected;
        if(!Req || !Req->TryGetStringField(TEXT("session"),Expected) || Expected!=Session){Code=409;return false;}
        if(!TraceVenue(GetWorld(),Req.ToSharedRef(),Out)){Code=400;return false;}
    }
    else if(Path==TEXT("/api/variant"))
    {
        const FString Problem=TSAVVariants::Run(*this,*Doc,Parse(Body),Session,Out);
        Out->SetBoolField(TEXT("ok"),Problem.IsEmpty());
        if(!Problem.IsEmpty())Out->SetStringField(TEXT("error"),Problem);
    }
    else if(Path==TEXT("/api/coverage"))
    {
        const FString Error=ApplyCoverage(GetWorld(),Parse(Body),Session,Doc->PlanRevision);
        Out->SetBoolField(TEXT("ok"),Error.IsEmpty());
        if(!Error.IsEmpty())Out->SetStringField(TEXT("error"),Error);
    }
    else if(Path==TEXT("/api/wall"))
    {
        auto Req=Parse(Body);
        FString Expected;
        if(!Req || !Req->TryGetStringField(TEXT("session"),Expected) || Expected!=Session){Code=409;return false;}
        GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>()->PlanWall(Req,Snapshot(),Out);
    }
    else if(Path==TEXT("/api/save"))
    {
        auto Req=Parse(Body); FString Expected;
        int32 Revision=-1;
        const TSharedPtr<FJsonObject>* Plan=nullptr;
        const TSharedPtr<FJsonObject>* State=nullptr;
        if(!Req || !Req->TryGetStringField(TEXT("session"),Expected) || !Req->TryGetNumberField(TEXT("revision"),Revision) ||
            !Req->TryGetObjectField(TEXT("plan"),Plan) || !(*Plan)->TryGetObjectField(TEXT("state"),State)) {Code=400;return false;}
        if(Expected!=Session || Revision<LastPlannerEdit || Revision>Doc->PlanRevision){Code=409;return false;}
        if(Revision!=Doc->PlanRevision)
        {
            // Only a native cable edit intervened. Keep unrelated pending planner
            // edits, but never overwrite a route that both windows edited.
            bool Changed=true;
            auto Latest=Parse(Doc->PlanJson);
            const TSharedPtr<FJsonObject>* LatestState=nullptr;
            const TSharedPtr<FJsonObject>* LatestCable=nullptr;
            if(!Req->TryGetBoolField(TEXT("cableEdited"),Changed)||Changed||!Latest||
                !Latest->TryGetObjectField(TEXT("state"),LatestState)||!(*LatestState)->TryGetObjectField(TEXT("cable"),LatestCable))
            {Code=409;return false;}
            (*State)->SetObjectField(TEXT("cable"),*LatestCable);
            Out->SetObjectField(TEXT("cable"),*LatestCable);
        }
        const FString Data=Encode(Plan->ToSharedRef());
        if(Data!=Doc->PlanJson)
        {
            Doc->PlanJson=Data; LastPlannerEdit=++Doc->PlanRevision;
            Doc->MarkDirty();
            if(!Detached.IsEmpty())NotifyViews(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavwire',{detail:%d}))"),Doc->PlanRevision));
        }
    }
    else return false;
    Out->SetBoolField(TEXT("showLocked"),Authority && Authority->ShowLocked());
    Out->SetStringField(TEXT("session"),Session);
    Out->SetNumberField(TEXT("revision"),Doc->PlanRevision);
    Out->SetBoolField(TEXT("dirty"),Doc->IsDirty());
    Response=Encode(Out);Code=200;
    return true;
}

void UTSAVPlanningSubsystem::Poll(FClient& C)
{
    // One request per socket. Static assets are an allowlist, never arbitrary disk paths.
    // Three 64 x 64 LED walls can contribute 24,576 editable cable legs plus ports and derived paths.
    constexpr int32 MaxSize=96*1024*1024;
    if(C.Response.IsEmpty())
    {
        uint32 Available=0;
        if(!C.Connection->HasPendingData(Available) || !Available) return;
        const int32 Offset=C.Request.Num(), Count=FMath::Min(uint32(262144),Available);
        if(Offset+Count>MaxSize+16384){C.Started=0;return;}
        C.Request.AddUninitialized(Count);
        int32 N=0;
        if(!C.Connection->Recv(C.Request.GetData()+Offset,Count,N) || N<=0){C.Started=0;return;}
        // Throttled windows may need many frames for large plans. Expire idle
        // connections, not requests that are still making progress.
        C.Started=FPlatformTime::Seconds();
        C.Request.SetNum(Offset+N,EAllowShrinking::No);
        const uint8* Bytes=C.Request.GetData();
        int32 Stop=0;
        for(int32 I=3;I<FMath::Min(C.Request.Num(),16384);I++)
            if(Bytes[I-3]==13 && Bytes[I-2]==10 && Bytes[I-1]==13 && Bytes[I]==10){Stop=I+1;break;}
        if(!Stop){if(C.Request.Num()>=16384) C.Started=0;return;}
        FUTF8ToTCHAR Header(reinterpret_cast<const ANSICHAR*>(Bytes),Stop);
        FString H(Header.Length(),Header.Get());
        TArray<FString> Lines;H.ParseIntoArrayLines(Lines,true);
        TArray<FString> Request;
        if(Lines.Num())Lines[0].ParseIntoArrayWS(Request);
        if(Request.Num()!=3){C.Started=0;return;}
        TMap<FString,FString> Fields;
        for(int I=1;I<Lines.Num();++I)
        {
            FString K,V;
            if(Lines[I].Split(TEXT(":"),&K,&V))Fields.Add(K.ToLower(),V.TrimStartAndEnd());
        }
        const int32 Size=FCString::Atoi(*Fields.FindRef(TEXT("content-length")));
        if(Size<0 || Size>MaxSize || Fields.Contains(TEXT("transfer-encoding"))){C.Started=0;return;}
        if(C.Request.Num()-Stop<Size)return;
        FString Mime=TEXT("text/plain"),Data=TEXT("Unavailable");
        const FString& Path=Request[1];
        int Code=404;
        const bool Allowed=TEXT("http://")+Fields.FindRef(TEXT("host"))==Origin &&
            (!Fields.Contains(TEXT("origin")) || Fields.FindRef(TEXT("origin"))==Origin);
        if(Allowed && Path.StartsWith(TEXT("/api/")) && Fields.FindRef(TEXT("x-tsav"))==Secret &&
              ((Path==TEXT("/api/asset") || Path==TEXT("/api/showlock") || Path==TEXT("/api/microphone") || Path==TEXT("/api/collab") || Path==TEXT("/api/desk/beltpack") || Path==TEXT("/api/desk/team") || Path==TEXT("/api/desk/history") || Path==TEXT("/api/desk/save") || Path==TEXT("/api/desk/gear") || Path==TEXT("/api/sightlines") || Path==TEXT("/api/wall") || Path==TEXT("/api/save") || Path==TEXT("/api/variant") || Path==TEXT("/api/coverage") || Path==TEXT("/api/crew-host") || Path==TEXT("/api/crew-copy") || Path==TEXT("/api/desk/title") || Path==TEXT("/api/crew-video") || Path==TEXT("/api/broadcast65") || Path==TEXT("/api/build65") || Path==TEXT("/api/studio65") || Path==TEXT("/api/package") || Path==TEXT("/api/export") || Path==TEXT("/api/pick") || Path==TEXT("/api/folder") || Path==TEXT("/api/field") || Path==TEXT("/api/window"))?Request[0]==TEXT("POST"):Request[0]==TEXT("GET")))
        {
            FString Body;
            if(Size>0)
            {
                FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Bytes+Stop),Size);
                Body=FString(Converter.Length(),Converter.Get());
            }
            Mime=TEXT("application/json");
            if(!Handle(Path,Body,Data,Code)) Data=TEXT("{}");
        }
        else if(Allowed && Request[0]==TEXT("GET"))
        {
            const FString Name=Path==TEXT("/")?TEXT("index.html"):Path.Mid(1);
            static const TSet<FString> Files={TEXT("index.html"),TEXT("coverage.js"),TEXT("coverage.css"),TEXT("units.js"),TEXT("app.js"),TEXT("app.css"),TEXT("power.js"),TEXT("power.css"),
                TEXT("truck.js"),TEXT("truck.css"),TEXT("cable.js"),TEXT("led.js"),TEXT("cable.css"),TEXT("inventory.js"),TEXT("pa.js"),TEXT("rigging.js"),TEXT("rigging.css"),
                TEXT("analysis.js"),TEXT("analysis.css"),TEXT("crew.js"),TEXT("crew-qr.js"),TEXT("crew.css"),TEXT("rehearsal69.js"),
                TEXT("desk.html"),TEXT("desk.js"),TEXT("desk.css"),TEXT("calendar.js"),TEXT("calendar.css"),TEXT("booking.js"),TEXT("booking.css"),
                TEXT("beltpack.html"),TEXT("beltpack.js"),TEXT("live-ui.css"),TEXT("live-ui.js"),TEXT("production-tools.css"),TEXT("production-tools.js"),TEXT("collab.css"),TEXT("collab.js"),TEXT("spatial63.js"),TEXT("spatial63.css"),TEXT("workflow63.js"),TEXT("workflow63.css"),TEXT("av64.js"),TEXT("av64.css"),TEXT("hardware64.js"),TEXT("hardware64.css"),TEXT("workspace65.js"),TEXT("workspace65.css"),TEXT("studio65.js"),TEXT("studio65.css"),TEXT("planning65.js"),TEXT("planning65.css"),TEXT("broadcast65.js"),TEXT("broadcast65.css"),TEXT("guide65.js"),TEXT("tour64.js"),TEXT("tour64.css"),TEXT("recovery64.js"),TEXT("stations63.js"),TEXT("av62.js"),TEXT("sheets62.js"),TEXT("showdesk.js"),TEXT("showdesk.css"),TEXT("delivery.js"),TEXT("purchasing.js"),TEXT("delivery.css"),TEXT("engineering-tools.js"),TEXT("engineering-tools.css"),
                TEXT("channels.js"),TEXT("channel-audio.js"),TEXT("channels.css"),TEXT("desktop-mic.js"),
                TEXT("assets.js"),TEXT("assets.css"),TEXT("airports.js"),TEXT("roster.js"),TEXT("roster.css"),TEXT("fleet.js"),TEXT("fleet.css"),
                TEXT("thermal.js"),TEXT("operations.js"),TEXT("operations.css"),TEXT("team.js"),TEXT("team.css"),
                TEXT("changesheets.js"),TEXT("changesheets.css"),TEXT("seals.js"),TEXT("seals.css"),
                TEXT("network.js"),TEXT("network.css"),TEXT("trace.js"),TEXT("trace.css"),
                TEXT("logistics.js"),TEXT("logistics.css"),TEXT("fieldtools.js"),TEXT("fieldtools.css"),
                TEXT("engineering.js"),TEXT("engineering.css"),TEXT("impact.js"),TEXT("impact.css"),
                TEXT("server.js"),TEXT("server.css"),TEXT("office.js"),TEXT("office.css"),TEXT("floor.js"),TEXT("floor.css"),
                TEXT("warehouse.js"),TEXT("warehouse.css"),TEXT("business.js"),TEXT("business.css")};
            if(Files.Contains(Name))
            {
                Mime=Name.EndsWith(TEXT(".js"))?TEXT("text/javascript"):Name.EndsWith(TEXT(".css"))?TEXT("text/css"):TEXT("text/html");
                Data=TSAVPlanning::Asset(Name);Code=Data.IsEmpty()?404:200;
            }
        }
        FTCHARToUTF8 D(*Data);
        FString Meta=FString::Printf(TEXT("HTTP/1.1 %d %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; media-src 'self' blob:; object-src 'none'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'%s\r\n\r\n"),Code,Code==200?TEXT("OK"):TEXT("Rejected"),*Mime,D.Length(),
            (Path==TEXT("/desk.html") || Path==TEXT("/") || Path==TEXT("/index.html"))?TEXT("; connect-src 'self' https: wss: http://localhost:* http://127.0.0.1:* ws://localhost:* ws://127.0.0.1:*"):TEXT(""));
        FTCHARToUTF8 Enc(*Meta);
        C.Response.Append(reinterpret_cast<const uint8*>(Enc.Get()),Enc.Length());
        C.Response.Append(reinterpret_cast<const uint8*>(D.Get()),D.Length());
        C.Started=FPlatformTime::Seconds();
    }
    int32 Wrote=0;
    if(C.Connection->Send(C.Response.GetData()+C.Sent,C.Response.Num()-C.Sent,Wrote) && Wrote>0)
    {
        C.Sent+=Wrote;
        C.Started=FPlatformTime::Seconds();
    }
    if(C.Sent==C.Response.Num()) C.Started=0;
}

bool UTSAVPlanningSubsystem::Tick(float)
{
    if(CrewVideoLease)FTSAVCrewVideo::Tick(this);
    if(DeskMicrophone)PumpDeskMicrophone();
    if(!GetWorld() || !GetGameInstance())return true;
    TSAVCrowd::Tick65(GetWorld());
    if(const auto* PC=Cast<ATSAVPlayerController>(GetWorld()->GetFirstPlayerController()); PC && PC->ShowDesignGuides())
        if(auto* Wire=GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>())Wire->Render(bOverlay);
    if(!Listener)return true;
    bool bPending=false;
    while(Clients.Num()<16 && Listener->HasPendingConnection(bPending) && bPending)
    {
        auto* Socket=Listener->Accept(TEXT("Event Production Planner local client"));if(!Socket)break;
        Socket->SetNonBlocking(true);
        auto& Client=Clients.AddDefaulted_GetRef();Client.Connection=Socket;Client.Started=FPlatformTime::Seconds();
    }
    for(int I=Clients.Num()-1;I>=0;--I)
    {
        auto& Client=Clients[I];Poll(Client);
        if(!Client.Started || FPlatformTime::Seconds()-Client.Started>18.)
        {TSAVPlanning::Dispose(Client.Connection);Clients.RemoveAtSwap(I);}
    }
    return true;
}
