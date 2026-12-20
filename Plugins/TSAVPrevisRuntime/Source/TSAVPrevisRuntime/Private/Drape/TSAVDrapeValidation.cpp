// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Drape/TSAVDrape.h"
#include "Drape/TSAVDrapeWidget.h"

#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Scene/TSAVScenerySurface.h"
#include "TSAVPrevisRuntime.h"
#include "UnrealClient.h"

namespace TSAVDrapeValidation
{
    static ATSAVDrape* Fail(const TCHAR* Why)
    {
        UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_DRAPE_FAIL %s"),Why);
        return nullptr;
    }

    static int32 Parts(ATSAVDrape* Actor,const TCHAR* Name)
    {
        TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Actor);
        for(auto* Mesh:Meshes)if(Mesh->GetFName()==FName(Name))return Mesh->GetInstanceCount();
        return INDEX_NONE;
    }

    static ATSAVDrape* Check(UWorld* World)
    {
        auto* Commands=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
        FTSAVDrapeSpec Ground;
        Ground.Color=FColor(32,76,116);
        Ground.Width=609.6f;
        Ground.Height=304.8f;
        Ground.Clearance=25.f;
        if(Ground.Bays()!=2 || Ground.Top()!=Ground.Height || Ground.Bottom()!=0.f)return Fail(TEXT("Initial dimensions"));
        auto* Actor=World->SpawnActor<ATSAVDrape>(FVector::ZeroVector,FRotator::ZeroRotator);
        if(!Actor || !Commands || !Actor->Configure(Ground))return Fail(TEXT("Create ground drape"));
        const auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
        if(!Meta || !Meta->ObjectId.IsValid() || Meta->ObjectType!=ETSAVObjectType::Scenic)return Fail(TEXT("Identity"));
        if(Parts(Actor,TEXT("Crossbars"))!=2 || Parts(Actor,TEXT("Floor plates"))!=3 ||
            Parts(Actor,TEXT("Uprights"))!=6 || Parts(Actor,TEXT("Suspension marks"))!=0 ||
            Parts(Actor,TEXT("F34 tubes")) || Parts(Actor,TEXT("Motors")))
            return Fail(TEXT("Ground equipment"));
        auto* Surface=Actor->FindComponentByClass<UProceduralMeshComponent>();
        const auto* Pick=Actor->FindComponentByClass<UBoxComponent>();
        if(!Surface || !Pick || Pick->GetCollisionEnabled()!=ECollisionEnabled::QueryOnly ||
            Surface->GetNumSections()!=1)return Fail(TEXT("Fabric visibility or picking"));
        const auto* Section=Surface->GetProcMeshSection(0);
        if(!Section || Section->ProcVertexBuffer.Num()<1000 || Section->ProcIndexBuffer.Num()%6 ||
            Section->SectionLocalBox.GetSize().X<7 || Section->SectionLocalBox.GetSize().Z<295 ||
            FMath::Abs(Section->SectionLocalBox.GetSize().Y-Ground.Width)>.1)return Fail(TEXT("Pleat geometry"));
        for(uint32 Index:Section->ProcIndexBuffer)
            if(Index>=uint32(Section->ProcVertexBuffer.Num()))return Fail(TEXT("Mesh indices"));
        TArray<TSharedPtr<FJsonValue>> Rows;
        Actor->AppendPlannerDevices(Rows,TEXT("Assembly"),TEXT("Ground test"));
        if(Rows.Num()!=5 || Rows[0]->AsObject()->GetBoolField(TEXT("flown")) ||
            Rows[0]->AsObject()->GetIntegerField(TEXT("qty"))!=0 || Rows[4]->AsObject()->GetIntegerField(TEXT("qty"))!=3)
            return Fail(TEXT("Ground pull list"));
        if(!Commands->CommitSpawnedActor(Actor,FText::FromString(TEXT("Pipe and drape"))))return Fail(TEXT("Spawn history"));
        const auto Before=Actor->CaptureTSAVState();
        auto Flown=Ground;
        Flown.bFlown=true;
        Flown.Width=740;
        Flown.Color=FColor(138,22,41);
        if(!Actor->Configure(Flown) || !Commands->CommitAppliedActorState(Actor,Before,FText::FromString(TEXT("Fly drape"))))
            return Fail(TEXT("Edit history"));
        if(Parts(Actor,TEXT("Crossbars"))!=3 || Parts(Actor,TEXT("Floor plates")) || Parts(Actor,TEXT("Uprights")) ||
            !Parts(Actor,TEXT("Suspension marks")) || Parts(Actor,TEXT("F34 tubes"))<12 ||
            Parts(Actor,TEXT("Motors"))!=10 || Parts(Actor,TEXT("Lift hooks"))<2 ||
            Surface->GetProcMeshSection(0)->SectionLocalBox.Min.Z<Flown.Clearance)
            return Fail(TEXT("Flown equipment"));
        Actor->SetActorLocationAndRotation(FVector(500,50,10),FRotator(0,90,0));
        TArray<FVector> Motors;
        Actor->GetMotorPositions(Motors);
        Rows.Reset();
        Actor->AppendPlannerDevices(Rows,TEXT("Assembly"),TEXT("Flown test"));
        if(Rows.Num()<7 || !Rows[0]->AsObject()->GetBoolField(TEXT("flown")) ||
            Rows[1]->AsObject()->GetIntegerField(TEXT("qty"))!=3 || !Rows[1]->AsObject()->GetStringField(TEXT("key")).Contains(Flown.ColorName()) ||
            Rows[3]->AsObject()->GetIntegerField(TEXT("qty"))!=4)
            return Fail(TEXT("Flown pull list"));
        const auto Rig=Rows[0]->AsObject()->GetObjectField(TEXT("rig"));
        if(!Rig || Rig->GetArrayField(TEXT("picks")).Num()!=2 || Rig->GetNumberField(TEXT("motorWLL"))!=500 ||
            !FMath::IsNearlyEqual(Rig->GetNumberField(TEXT("length")),7.5,.001) || Motors.Num()!=2 ||
            !Motors[0].Equals(FVector(800,62,Flown.Top()+68),.01))
            return Fail(TEXT("Drape header span, world motor position or mass reference"));
        int32 Hoists=0;
        for(int32 I=1;I<Rows.Num();++I)
        {
            if(!Rows[I]->AsObject()->GetBoolField(TEXT("part")) ||
                Rows[I]->AsObject()->GetStringField(I<4?TEXT("parentId"):TEXT("rigId"))!=TEXT("Assembly"))return Fail(TEXT("Inventory linkage"));
            const auto Row=Rows[I]->AsObject();
            if(Row->GetStringField(TEXT("category"))!=TEXT("Hoist"))continue;
            const FVector M(Row->GetNumberField(TEXT("x")),Row->GetNumberField(TEXT("y")),Row->GetNumberField(TEXT("z")));
            if(!Motors.IsValidIndex(Hoists) || !Motors[Hoists].Equals(M*100,.01) || !Row->GetBoolField(TEXT("powered")))
                return Fail(TEXT("Hoist planner and physical position disagree"));
            ++Hoists;
        }
        if(Hoists!=2)return Fail(TEXT("Drape motor quantity"));
        Actor->SetActorLocationAndRotation(FVector::ZeroVector,FRotator::ZeroRotator);
        const auto After=Actor->CaptureTSAVState();
        auto Invalid=Flown;
        Invalid.Height=-20;
        if(Actor->Configure(Invalid) || Actor->RestoreTSAVState(TEXT("{}")) || Actor->CaptureTSAVState()!=After)
            return Fail(TEXT("Invalid settings changed scene"));
        if(Before.IsEmpty() || Before==After || !Commands->Undo() || Actor->CaptureTSAVState()!=Before ||
            Parts(Actor,TEXT("Motors")) || Parts(Actor,TEXT("F34 tubes")) ||
            !Commands->Redo() || Actor->CaptureTSAVState()!=After || Parts(Actor,TEXT("Motors"))!=10)
            return Fail(TEXT("Support undo or redo"));
        TSharedPtr<FJsonObject> Legacy;
        if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(After),Legacy) || !Legacy)return Fail(TEXT("Flown JSON"));
        Legacy->RemoveField(TEXT("bAutoMotorSpacing"));
        Legacy->SetNumberField(TEXT("version"),2);
        FString Previous;
        if(!FJsonSerializer::Serialize(Legacy.ToSharedRef(),TJsonWriterFactory<>::Create(&Previous)) ||
            !Actor->RestoreTSAVState(Previous) || Actor->GetSpec().bAutoMotorSpacing ||
            Actor->GetSpec().HeaderRig.Picks!=2 || Actor->GetSpec().HeaderRig.EndInsetPercent!=10.f)
            return Fail(TEXT("Existing project motor positions changed"));
        Legacy->RemoveField(TEXT("headerRig"));
        Legacy->SetNumberField(TEXT("version"),1);
        FString Original;
        if(!FJsonSerializer::Serialize(Legacy.ToSharedRef(),TJsonWriterFactory<>::Create(&Original)))return Fail(TEXT("Legacy JSON"));
        // Both limits apply to the assembled truss. A 1701 cm drape needs
        // 1725 cm of truss and a third motor even though 1701 fits two.
        for(const float Width:{30.f,1590.f,1700.f,1701.f,3100.f,6096.f})
        {
            auto Wide=Flown;
            Wide.Width=Width;
            if(!Actor->Configure(Wide) || !Actor->RestoreTSAVState(Actor->CaptureTSAVState()) ||
                !Actor->GetSpec().bAutoMotorSpacing)return Fail(TEXT("Automatic drape spacing persistence"));
            Actor->GetMotorPositions(Motors);
            TArray<FVector> Eyes;
            Actor->AppendCeilingPicks(Eyes);
            Rows.Reset();
            Actor->AppendPlannerDevices(Rows,TEXT("Assembly"),TEXT("Wide drape"));
            const auto& Points=Rows[0]->AsObject()->GetArrayField(TEXT("supportPoints"));
            const double Span=Rows[0]->AsObject()->GetNumberField(TEXT("headerM"))*100.;
            if(Motors.Num()!=FMath::Max(2,1+FMath::CeilToInt((Span-16.*30.48)/(40.*30.48))) ||
                Motors.Num()!=Points.Num() || Motors.Num()!=Eyes.Num() || Parts(Actor,TEXT("Motors"))!=5*Motors.Num() ||
                Span*.5+Motors[0].Y>8.*30.48 || Span*.5-Motors.Last().Y>8.*30.48)
                return Fail(TEXT("Drape end inset or auto pick quantity"));
            for(int32 I=0;I<Motors.Num();++I)
            {
                if(!Eyes[I].Equals(Motors[I]+FVector(0,0,34.5),.01) ||
                    !FMath::IsNearlyEqual(Points[I]->AsObject()->GetNumberField(TEXT("y"))*100.,Motors[I].Y,.01) ||
                    (I>0 && FVector::Dist(Motors[I],Motors[I-1])>40.*30.48))
                    return Fail(TEXT("Drape auto spacing, inventory or ceiling chain"));
            }
        }
        Flown.bAutoMotorSpacing=false;
        Flown.HeaderRig.Picks=3;
        if(!Actor->Configure(Flown) || !Actor->RestoreTSAVState(Actor->CaptureTSAVState()) ||
            Actor->GetSpec().bAutoMotorSpacing || Parts(Actor,TEXT("Motors"))!=15 || !Actor->RestoreTSAVState(Original) ||
            Actor->CaptureTSAVState()!=After || !Actor->RestoreTSAVState(Before) ||
            Actor->GetSpec().Color!=Ground.Color || Actor->GetSpec().bFlown)
            return Fail(TEXT("Header persistence and legacy migration"));
        UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_DRAPE_PASS ground=2 bays/3 plates flown=3 bays/4 points inventory=1 color=1 clearance=1 undo=1 redo=1 header=F34 motors=2,3 legacy=1 autoSpacing=1"));
        return Actor;
    }

    static void Display(UWorld* World,ATSAVPlayerController* PC,ATSAVDrape* Actor)
    {
        Actor->SetActorLocation(FVector(0,-314,0));
        auto Flown=Actor->GetSpec();
        Flown.bFlown=true;
        Flown.Clearance=73;
        Flown.Color=FColor(129,22,39);
        if(auto* Other=World->SpawnActor<ATSAVDrape>(FVector(0,314,0),FRotator::ZeroRotator))Other->Configure(Flown);
        if(auto* Key=World->SpawnActor<ADirectionalLight>(FVector(0,0,825),FRotator(-28,40,0)))
        {
            auto* Sun=CastChecked<UDirectionalLightComponent>(Key->GetLightComponent());
            Sun->SetMobility(EComponentMobility::Movable);
            Sun->SetIntensity(48.f);
        }
        if(auto* Floor=World->SpawnActor<AStaticMeshActor>(FVector(0,0,-4),FRotator::ZeroRotator))
        {
            auto* Mesh=Floor->GetStaticMeshComponent();
            Mesh->SetMobility(EComponentMobility::Movable);
            Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
            Mesh->SetWorldScale3D(FVector(150,150,.078));
            TSAVScenery::Tint(Mesh,FColor(84,91,103),.6f);
        }
        PC->ViewFrom(FVector(-1030,-112,355),FVector(0,0,170));
    }

    static FAutoConsoleCommand Command(TEXT("tsav.ValidateDrapeAndQuit"),
        TEXT("Validate drape geometry, undo, restore and inventory. Add -TSAVDrapeScreens to capture the assembly and options."),
        FConsoleCommandDelegate::CreateLambda([]()
        {
            if(GIsEditor || !FApp::IsUnattended())return;
            FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frame=0,Actor=TWeakObjectPtr<ATSAVDrape>()](float) mutable
            {
                if(!GEngine)return true;
                for(const auto& Context:GEngine->GetWorldContexts())
                {
                    UWorld* World=Context.World();
                    if(!World || !World->IsGameWorld() || !World->HasBegunPlay())continue;
                    auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
                    if(!PC)continue;
                    ++Frame;
                    if(Frame==1)
                    {
                        Actor=Check(World);
                        if(Actor.IsValid() && FParse::Param(FCommandLine::Get(),TEXT("TSAVDrapeScreens")))
                        {
                            Display(World,PC,Actor.Get());
                            return true;
                        }
                    }
                    else if(Frame==30 || Frame==60)
                    {
                        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/
                            (Frame==30?TEXT("Drape.png"):TEXT("DrapeTool.png"))),Frame==60,false);
                        return true;
                    }
                    else if(Frame==40)
                    {
                        if(auto* Panel=CreateWidget<UTSAVDrapeWidget>(PC))
                        {
                            Panel->Editing=Actor;
                            Panel->AddToViewport(1090);
                        }
                        return true;
                    }
                    else if(Frame<72 || FScreenshotRequest::IsScreenshotRequested())return true;
                    FPlatformMisc::RequestExit(false);
                    return false;
                }
                return true;
            }));
        }));
}
#endif
