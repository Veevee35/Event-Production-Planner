// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Imports/TSAVModel.h"
#include "Imports/TSAVRoomBounds.h"
#include "Imports/TSAVRoomPicker.h"
#include "Imports/TSAVSeatingSurface.h"
#include "Rigging/TSAVCeilingChains.h"
#include "Interaction/TSAVPlacement.h"
#include "Interaction/TSAVPlayerController.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Misc/CommandLine.h"
#include "Scene/TSAVEventBuilder.h"
#include "Lighting/TSAVHouseLights.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "ImageUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "TSAVDMXFixture.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "TSAVPrevisRuntime.h"

namespace TSAVImportsReview
{
    static bool Fail(const FString& Why)
    {
        UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_IMPORT_FAIL %s"),*Why);
        return false;
    }

    static bool Validate(UWorld* World)
    {
        FString Message;
        const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/
            (TEXT("test model ")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".obj")));
        if (!FFileHelper::SaveStringToFile(TEXT("v 50 30 2\nv 450 30 2\nv 450 330 2\nv 50 330 2\nv 50 30 102\nf -5 -4 -3 -2\nf 1 5 2\n"),
            *File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return Fail(TEXT("test file"));
        FTSAVModelSpec S;
        const bool bRead=FTSAVModelSpec::Import(File,true,S,Message);
        IFileManager::Get().Delete(*File);
        if (!bRead) return Fail(TEXT("OBJ converter: ")+Message);
        if (!S.Valid() || S.Triangles!=3 || !S.SizeCm().Equals(FVector(300,400,100),.01) ||
            !S.bInventory || !S.bStage) return Fail(TEXT("OBJ units, bounds or inventory"));
        S.MassKg=175;
        FString First,Second;
        FTSAVModelSpec Copy;
        TArray<FString> Entries;
        bool bLibrary=S.SaveModel(First,Message) && S.SaveModel(Second,Message);
        FTSAVModelSpec::SavedModels(true,Entries);
        bLibrary=bLibrary && First!=Second && Entries.Contains(First) && Entries.Contains(Second) &&
            !FTSAVModelSpec::ReadModel(First,false,Copy,Message) &&
            !FTSAVModelSpec::ReadModel(TEXT("../")+First,true,Copy,Message) &&
            FTSAVModelSpec::ReadModel(First,true,Copy,Message) && Copy.Key==S.Key &&
            Copy.MassKg==175 && Copy.Payload==S.Payload && Copy.bInventory;
        if (!First.IsEmpty()) IFileManager::Get().Delete(*(FTSAVModelSpec::ModelFolder(true)/First));
        if (!Second.IsEmpty()) IFileManager::Get().Delete(*(FTSAVModelSpec::ModelFolder(true)/Second));
        if (!bLibrary) return Fail(TEXT("versioned model library: ")+Message);
        auto* Actor=World->SpawnActor<ATSAVModel>();
        if (!Actor || !Actor->Configure(S)) return Fail(TEXT("create stage"));
        auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
        auto* Proc=Actor->FindComponentByClass<UProceduralMeshComponent>();
        if (!Meta || !Meta->ObjectId.IsValid() || Meta->ObjectType!=ETSAVObjectType::Stage || !Proc ||
            Proc->GetNumSections()!=1 || !Proc->GetProcMeshSection(0)->bEnableCollision ||
            !Proc->GetProcMeshSection(0)->SectionLocalBox.Min.Equals(FVector(-150,-200,0),.01))
            return Fail(TEXT("identity, collision, pivot"));
        auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
        const FString Before=Actor->CaptureTSAVState();
        S.Turns=1; S.Multiplier=2.;
        if (!History || !Actor->Configure(S) || !Actor->GetSizeCm().Equals(FVector(800,600,200),.01) ||
            !History->CommitAppliedActorState(Actor,Before,FText::FromString(TEXT("Import scale check"))) ||
            !History->Undo() || Actor->CaptureTSAVState()!=Before || !History->Redo() ||
            !Actor->GetSizeCm().Equals(FVector(800,600,200),.01)) return Fail(TEXT("scale, undo or redo"));
        if (!Actor->RestoreTSAVState(Before) || Actor->GetSpec().Key!=S.Key || Actor->GetSpec().MassKg!=175 ||
            Actor->RestoreTSAVState(TEXT("{}")) || Actor->CaptureTSAVState()!=Before)
            return Fail(TEXT("embedded project state"));
        S.bStage=false;
        S.Turns=0;
        S.Multiplier=1.;
        S.UpstageDeg=90.;
        if (!S.SetRoomBoundsCm(FBox(FVector::ZeroVector,S.SizeCm())) || !Actor->Configure(S) ||
            !Proc->GetComponentTransform().TransformVectorNoScale(FVector::RightVector).Equals(FVector::ForwardVector,.001) ||
            !Actor->GetSizeCm().Equals(FVector(400,300,100),.01)) return Fail(TEXT("Embedded right wall upstage"));
        {
            if (!FTSAVSeatingSurface::Review()) return Fail(TEXT("Seating geometry, limits or grid spacing"));
            const FTransform Previous=Actor->GetActorTransform();
            const auto Collision=Proc->GetCollisionEnabled();
            Proc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Actor->SetActorTransform(FTransform(FRotator(0.,31.,0.),FVector(431.,-337.,124.),FVector(1.5,1.,.75)));
            const FTransform Floor=Proc->GetComponentTransform();
            const FVector Expected=Floor.TransformPosition(FVector(17.,-39.,0.));
            const FVector Origin=Expected+FVector(0.,0.,300.);
            const FVector Down(0.,0.,-1.);
            FTSAVSeatingSurface Surface;
            if (!FTSAVSeatingSurface::HasRoom(World) ||
                !Surface.Trace(World,Origin,Down,Message) || Surface.Model.Get()!=Actor ||
                !Surface.Hit.Equals(Expected,.001) || !Surface.Normal.Equals(FVector::UpVector,.001) ||
                !Surface.Pick(World,Origin,Down,true,Message) || Surface.Triangles.Num()!=3 ||
                !Surface.Pick(World,Origin,Down,false,Message) || Surface.Triangles.Num()!=6)
                return Fail(TEXT("Imported room seating ray and face selection. ")+Message);
            FTSAVSeatingGrid SeatingGrid;
            SeatingGrid.Yaw=Floor.Rotator().Yaw;
            SeatingGrid.RowPitch=Floor.TransformVector(FVector(100.,0.,0.)).Size();
            SeatingGrid.ColumnPitch=Floor.TransformVector(FVector(0.,100.,0.)).Size();
            TArray<FVector> Seats;
            if (!Surface.Layout(SeatingGrid,Seats,Message) || Seats.Num()!=12)
                return Fail(TEXT("Imported room seating count. ")+Message);
            for (const FVector& Seat:Seats)
            {
                const FVector Local=Floor.InverseTransformPosition(Seat);
                if (FMath::Abs(Local.Z)>.001 || FMath::Abs(Local.X)>100.001 || FMath::Abs(Local.Y)>150.001)
                    return Fail(TEXT("Seat outside the transformed imported floor"));
            }
            Actor->SetActorTransform(Previous);
            Proc->SetCollisionEnabled(Collision);
            UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ROOM_SEATING_PASS obj=1 collision=off faces=2 seats=%d holes=1 tiers=1 crop=1 ramp=1"),Seats.Num());
        }
        TArray<FString> Meshes;
        FTSAVModelSpec::Meshes(Meshes);
        const FString Cube=TEXT("/Engine/BasicShapes/Cube.Cube");
        if (!Meshes.Contains(Cube) || !FTSAVModelSpec::UseMesh(Cube,false,S,Message) ||
            !Actor->Configure(S) || S.bInventory || S.bStage || Meta->ObjectType!=ETSAVObjectType::Venue ||
            !Actor->GetSizeCm().Equals(FVector(100.),.1) || Proc->GetNumSections()!=0 ||
            !Actor->RestoreTSAVState(Actor->CaptureTSAVState()) ||
            !Actor->FindComponentByClass<UStaticMeshComponent>()->GetStaticMesh())
            return Fail(TEXT("packaged Unreal mesh: ")+Message);
        Actor->Destroy();
        if(!FTSAVModelSpec::CheckRoomBounds())return Fail(TEXT("Room plane coordinates and migration"));
        S.Multiplier=35.;
        const FBox Picked(FVector(300,120,25),FVector(3300,3320,875));
        auto Picker=TSAVRoomPicker::CreatePicker(S);
        if(!TSAVRoomPicker::Review(Picker,S,Picked))return Fail(TEXT("Six surface picks"));
        auto* Room=World->SpawnActor<ATSAVModel>();
        if(!Room || !TSAVRoomBounds::Commit(*Room,S,true,Message))return Fail(TEXT("Apply surfaces: ")+Message);
        FTransform Frame;
        FBox Interior(ForceInit);
        double Top=0.;
        if(!TSAVRoomBounds::Get(World,Frame,Interior) || !Interior.GetSize().Equals(Picked.GetSize(),.01) ||
           !TSAVRoomBounds::CeilingAt(World,FVector(10,-20,300),Top) || !FMath::IsNearlyEqual(Top,850.,.01) ||
           TSAVRoomBounds::CeilingAt(World,FVector(1600,0,100),Top))return Fail(TEXT("Finished interior or ceiling"));
        if(!UTSAVCeilingChains::Check(World))return Fail(TEXT("Chain endpoints"));
        if(!TSAVPlacement::Review(World,Message))return Fail(TEXT("Boundary constraints: ")+Message);
        if(!IsValid(Room) || !Room->RestoreTSAVState(Room->CaptureTSAVState()) ||
            !Room->GetSizeCm().Equals(Picked.GetSize(),.01)) return Fail(TEXT("Room state restore"));
        FTSAVModelSpec NewSpec=Room->GetSpec();
        NewSpec.UpstageDeg=112.5;
        if(!NewSpec.SetRoomBoundsCm(FBox(FVector(20,100,25),FVector(3200,3300,720))) ||
            !TSAVRoomBounds::Commit(*Room,NewSpec,false,Message) || !History->Undo() ||
            !Room->GetSizeCm().Equals(Picked.GetSize(),.01) || Room->GetSpec().UpstageDeg!=0. || !History->Redo() ||
            Room->GetSpec().UpstageDeg!=112.5 ||
            !Room->GetSizeCm().Equals(NewSpec.InteriorSizeCm(),.01)) return Fail(TEXT("Room edit history: ")+Message);
        if(!TSAVRoomBounds::Get(World,Frame,Interior) || !Interior.GetSize().Equals(FVector(3200.,3180.,695.),.01) ||
            !Frame.GetUnitAxis(EAxis::X).Equals(FRotator(0,-22.5,0).Vector(),.001) ||
            !TSAVRoomBounds::CeilingAt(World,Frame.TransformPosition(FVector(1590,1580,350)),Top) ||
            !FMath::IsNearlyEqual(Top,695.,.01) ||
            TSAVRoomBounds::CeilingAt(World,Frame.TransformPosition(FVector(1610,0,100)),Top))
            return Fail(TEXT("Custom upstage frame and motor ceiling"));
        auto* Asset=Room->FindComponentByClass<UStaticMeshComponent>();
        if(!Asset || !Asset->GetComponentTransform().TransformVectorNoScale(FRotator(0,112.5,0).Vector()).Equals(FVector::ForwardVector,.001))
            return Fail(TEXT("Custom upstage mesh rotation"));
        if(!TSAVPlacement::Review(World,Message))return Fail(TEXT("Rotated room constraints: ")+Message);
        Room->Destroy();
        FTSAVEventOptions Setup;
        FTSAVEventLayout Layout;
        Setup.RoomImport=S;
        if(!FTSAVEventBuilder::Plan(Setup,Layout,Message) || !FMath::IsNearlyEqual(Layout.RoomWidthCm,3200.f,.01f) ||
            !FMath::IsNearlyEqual(Layout.RoomDepthCm,3000.f,.01f) || !FMath::IsNearlyEqual(Layout.WallHeightCm,850.f,.01f))
            return Fail(TEXT("Usable venue dimensions: ")+Message);
        Setup.RoomImport.UpstageDeg=270.;
        if(!FTSAVEventBuilder::Plan(Setup,Layout,Message) || !FMath::IsNearlyEqual(Layout.RoomWidthCm,3000.f,.01f) ||
            !FMath::IsNearlyEqual(Layout.RoomDepthCm,3200.f,.01f)) return Fail(TEXT("Side wall upstage layout: ")+Message);
        Setup.RoomImport.UpstageDeg=0.;
        Setup.bAdvanced=true;
        Setup.Rig.TrimCm=1000;
        if(FTSAVEventBuilder::Plan(Setup,Layout,Message) || !Message.Contains(TEXT("ceiling")))
            return Fail(TEXT("Over-height rig: ")+Message);
        UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ROOM_SURFACES_PASS planes=6 dimensions=1 clearHeight=1 history=1 migration=1 cardinalWalls=4 customYaw=1"));
        UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_IMPORT_PASS embedded OBJ, floor pivot, scaling, orientation, collision, inventory, versioned local library, history, persistence and %d available Unreal meshes"),Meshes.Num());
        return true;
    }

    // Optional end-to-end pass on a venue supplied in the isolated test user's model shelf.
    static FAutoConsoleCommand RoomReview(TEXT("tsav.ReviewRoomAndQuit"),TEXT("Build and render a calibrated test room from Review.tsavmodel."),
        FConsoleCommandDelegate::CreateLambda([]()
    {
        if(GIsEditor || !FApp::IsUnattended())return;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step=0,Window=TSharedPtr<SWindow>(),Spec=FTSAVModelSpec()](float) mutable
        {
            if(!GEngine || FScreenshotRequest::IsScreenshotRequested())return true;
            UWorld* World=nullptr;
            for(const auto& Context:GEngine->GetWorldContexts())
                if(Context.World() && Context.World()->IsGameWorld() && Context.World()->HasBegunPlay())World=Context.World();
            auto* PC=World?Cast<ATSAVPlayerController>(World->GetFirstPlayerController()):nullptr;
            if(!PC || !PC->GetPawn())return true;
            auto Exit=[](const FString& Reason){if(!Reason.IsEmpty())Fail(Reason);FPlatformMisc::RequestExit(false);return false;};
            auto File=[](const TCHAR* Name){return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/Name);};
            FString Message;
            if(Step==0)
            {
                if(!FTSAVModelSpec::ReadModel(TEXT("Review.tsavmodel"),false,Spec,Message) || !Spec.HasRoomBounds())
                    return Exit(TEXT("Room review read: ")+Message);
                const FBox Requested=Spec.RoomBoundsCm();
                Spec.ResetRoomBounds();
                auto Panel=TSAVRoomPicker::CreatePicker(Spec);
                if(!TSAVRoomPicker::Review(Panel,Spec,Requested))return Exit(TEXT("Picking surfaces"));
                Window=SNew(SWindow).ClientSize(FVector2D(1100,710)).UseOSWindowBorder(true)[Panel];
                FSlateApplication::Get().AddWindow(Window.ToSharedRef());
            }
            if(Step==10)
            {
                TArray<FColor> Pixels;
                FIntVector Size=FIntVector::ZeroValue;
                if(!FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(),Pixels,Size)||Pixels.IsEmpty())
                    return Exit(TEXT("Capture room picker"));
                for(auto& Pixel:Pixels)Pixel.A=255;
                if(!FImageUtils::SaveImageByExtension(*File(TEXT("RoomPicker.png")),FImageView(Pixels.GetData(),Size.X,Size.Y)))
                    return Exit(TEXT("Write room picker"));
                Window->RequestDestroyWindow();
                Window.Reset();
                FTSAVEventOptions Setup;
                Setup.RoomImport=Spec;
                Setup.bAdvanced=FParse::Param(FCommandLine::Get(),TEXT("TSAVAdvancedRoom"));
                Setup.FOH.bEnabled=true;
                if(Setup.bAdvanced)Setup.Truss=FTSAVDrapeSpec().HeaderRig;
                if (FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropCurve")))
                {
                    Setup.Backdrop.bEnabled=true;
                    Setup.Backdrop.Bend(-4.f,true);
                    Setup.Video.SideOffsetCm=120;
                    Setup.bDrape=true;
                    Setup.Drape.Width=1260;
                    Setup.Drape.Height=488;
                    Setup.Drape.Color=FColor(48,70,108);
                    Setup.Rig.bPerimeter=Setup.bAdvanced;
                    Setup.Rig.UplightCount=80;
                }
                FTSAVEventLayout Layout;
                if(!FTSAVEventBuilder::Build(World,Setup,Layout,Message))return Exit(TEXT("Build calibrated show: ")+Message);
                const bool bHouse=FParse::Param(FCommandLine::Get(),TEXT("TSAVHouseGrid"));
                auto* House=World->GetSubsystem<UTSAVHouseLights>();
                if(bHouse)
                {
                    FTSAVHouseSettings Grid;
                    Grid.bEnabled=true;
                    Grid.Zones[0].Level=.05f;
                    House->SetSettings(Grid);
                }
                int32 Checked=0;
                for(TActorIterator<AActor> It(World);It;++It)
                {
                    const auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();
                    if(!Meta || Meta->ObjectType==ETSAVObjectType::Venue)continue;
                    FVector Correction;
                    if(!TSAVPlacement::Fit({*It},Correction) || !Correction.IsNearlyZero(.01))
                        return Exit(TEXT("Outside venue: ")+Meta->DisplayName.ToString());
                    ++Checked;
                }
                FString Stored;
                if(!Spec.SaveModel(Stored,Message))return Exit(Message);
                auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
                const FString Scene=File(TEXT("RoomShow.tsav"));
                if(!Project->SaveProject(Scene) || !Project->LoadProject(Scene))return Exit(TEXT("Show round trip"));
                auto* Room=TSAVRoomBounds::Find(World);
                if(!Room || !Room->GetSpec().InteriorSizeCm().Equals(Spec.InteriorSizeCm(),.01)) return Exit(TEXT("Saved interior"));
                if(!Layout.Uplights.IsEmpty())
                {
                    int32 RearCount=0, Recesses=0;
                    const double Rear=Room->GetInteriorWorldBounds().Min.X;
                    for(TActorIterator<ATSAVDMXFixture> It(World);It;++It)
                    {
                        const auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();
                        if(!Meta || !Meta->DisplayName.ToString().StartsWith(TEXT("Uplight ")))continue;
                        const auto* Light=It->GetBeamLightComponent();
                        const FVector Origin=Light->GetComponentLocation(),Ray=Light->GetForwardVector();
                        if(FMath::Abs(Origin.X-Rear-30.48)>.02 || FMath::Abs(Origin.Y)>Layout.RoomWidthCm*.5-31.) continue;
                        ++RearCount;
                        if(Ray.X>=0 || Ray.Z<=0)return Exit(TEXT("Rear wash points away from the wall"));
                        FHitResult Hit;
                        if(Room->ActorLineTraceSingle(Hit,Origin,Origin+Ray*650.,ECC_Visibility,FCollisionQueryParams::DefaultQueryParam) &&
                            FMath::Abs(Hit.ImpactNormal.X)>.5 && Hit.ImpactPoint.X<Rear-5)
                        {
                            ++Recesses;
                            if(FMath::Abs(Hit.ImpactPoint.Z-225.)>2.)return Exit(TEXT("Rear wash missed the recessed wall"));
                        }
                    }
                    if(!RearCount)return Exit(TEXT("Missing rear wash"));
                    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ROOM_WASH_PASS rear=%d recessed=%d saved=1"),RearCount,Recesses);
                }
                if(bHouse)
                {
                    if(!House->IsActive() || !FMath::IsNearlyEqual(House->CeilingHeight(),Spec.InteriorSizeCm().Z,.01))
                        return Exit(TEXT("Wrong house grid height"));
                    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_ROOM_PASS row=%d col=%d z=%.2f"),
                        House->GridSize().X,House->GridSize().Y,House->CeilingHeight());
                }
                PC->ViewFrom(Layout.ViewLocation,Layout.ViewTarget);
                UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ROOM_SHOW_PASS advanced=%d contained=%d saved=1 size=%s"),int32(Setup.bAdvanced),Checked,*Spec.InteriorSizeCm().ToString());
            }
            if(Step==36)FScreenshotRequest::RequestScreenshot(File(TEXT("InsideRoom.png")),true,false);
            if(Step==39)PC->ViewFrom(FVector(-1220,-950,345),FVector(0,0,335));
            if(Step==59)FScreenshotRequest::RequestScreenshot(File(TEXT("RigRoom.png")),true,false);
            if(Step==62)
            {
                auto* Room=TSAVRoomBounds::Find(World);
                if(!Room)return Exit(TEXT("Missing venue"));
                const FVector Rear=Room->GetInteriorWorldBounds().Min;
                PC->ViewFrom(FVector(Rear.X+720,-550,320),FVector(Rear.X+270,0,80));
            }
            if(Step==83)FScreenshotRequest::RequestScreenshot(File(TEXT("FOHRoom.png")),true,false);
            if(++Step>87)return Exit(FString());
            return true;
        }),.01f);
    }));

    static FAutoConsoleCommand Command(TEXT("tsav.ValidateImportsAndQuit"),TEXT("Validate room and stage model importing in an unattended game."),
        FConsoleCommandDelegate::CreateLambda([]()
        {
            if (GIsEditor || !FApp::IsUnattended()) return;
            FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
            {
                if (!GEngine) return true;
                for (const auto& Context:GEngine->GetWorldContexts())
                {
                    UWorld* World=Context.World();
                    if (!World || !World->IsGameWorld() || !World->HasBegunPlay() || !World->GetGameInstance()) continue;
                    Validate(World);
                    FPlatformMisc::RequestExit(false);
                    return false;
                }
                return true;
            }));
        }));
}
#endif
