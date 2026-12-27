// Copyright TSAV. All Rights Reserved.
#include "TSAVCrowdGeometry.h"
#include "Timeline/TSAVTimeline.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/StaticMesh.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "TSAVScenerySurface.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace TSAVCrowd
{
    struct FRing { float Z, X, Y, RadiusX, RadiusY; };

    enum class EShape { Body, Seated, Legs, Bent, Hands, Lap, Face, Hair, Long, Bun, Features, ClapIn, ClapOut, PalmIn, PalmOut, StepA, StepB, Count };
    static UStaticMesh* Shape(EShape Kind, bool bCompact)
    {
        static TWeakObjectPtr<UStaticMesh> Cached[2][int32(EShape::Count)];
        auto& Slot=Cached[bCompact?1:0][int32(Kind)];
        if(Slot.IsValid())return Slot.Get();
        FMeshDescription Mesh;
        FStaticMeshAttributes Attributes(Mesh);
        Attributes.Register();
        auto Positions=Attributes.GetVertexPositions();
        auto Normals=Attributes.GetVertexInstanceNormals();
        auto Tangents=Attributes.GetVertexInstanceTangents();
        auto Signs=Attributes.GetVertexInstanceBinormalSigns();
        auto UV=Attributes.GetVertexInstanceUVs();
        UV.SetNumChannels(1);
        const FPolygonGroupID Group=Mesh.CreatePolygonGroup();
        const FName MaterialSlot(TEXT("Crowd"));
        Attributes.GetPolygonGroupMaterialSlotNames()[Group]=MaterialSlot;
        auto Surface=[&](const TArray<FRing>& Rings, FVector3f Origin=FVector3f::ZeroVector,
                         FQuat4f Rotation=FQuat4f::Identity, int32 Segments=14)
        {
            const int32 Sides=bCompact?FMath::Min(10,Segments):Segments;
            FVertexInstanceID V[2][14];
            check(Sides>=3 && Sides<=14);
            for(int32 I=0;I<Rings.Num();++I)
            {
                const auto R=Rings[I];
                const auto Prev=Rings[FMath::Max(I-1,0)];
                const auto Next=Rings[FMath::Min(I+1,Rings.Num()-1)];
                for(int32 J=0;J<Sides;++J)
                {
                    const float A=2.f*PI*J/Sides;
                    const float C=FMath::Cos(A),S=FMath::Sin(A);
                    auto At=[&](const FRing& Ring){return FVector3f(Ring.X+Ring.RadiusX*C,Ring.Y+Ring.RadiusY*S,Ring.Z);};
                    const FVertexID Id=Mesh.CreateVertex();
                    Positions[Id]=Origin+Rotation.RotateVector(At(R));
                    const FVertexInstanceID Vertex=Mesh.CreateVertexInstance(Id);
                    V[I%2][J]=Vertex;
                    const FVector3f Around=FVector3f(-R.RadiusX*S,R.RadiusY*C,0).GetSafeNormal();
                    Normals[Vertex]=Rotation.RotateVector(FVector3f::CrossProduct(Around,At(Next)-At(Prev)).GetSafeNormal());
                    Tangents[Vertex]=Rotation.RotateVector(Around);
                    Signs[Vertex]=1;
                    UV.Set(Vertex,0,FVector2f(float(J)/Sides,float(I)/(Rings.Num()-1)));
                }
                if(!I)continue;
                const auto* Lo=V[(I-1)%2];
                const auto* Hi=V[I%2];
                for(int32 J=0;J<Sides;++J)
                {
                    const int32 K=(J+1)%Sides;
                    const FVertexInstanceID First[]={Lo[J],Hi[J],Hi[K]};
                    const FVertexInstanceID Last[]={Lo[J],Hi[K],Lo[K]};
                    Mesh.CreateTriangle(Group,First); Mesh.CreateTriangle(Group,Last);
                }
            }
        };
        // A normalized limb profile from the distal end toward the joint. Rotating
        // the section as a unit keeps horizontal thighs and forearms round.
        auto Limb=[&](FVector3f A,FVector3f B,float Lower,float Upper)
        {
            const float Length=(B-A).Size();
            const FQuat4f Axis=FQuat4f::FindBetweenNormals(FVector3f::UpVector,(B-A).GetSafeNormal());
            if (bCompact)
                Surface({{-Lower*.6f,0,0,.1f,.1f},{0,0,0,Lower,Lower},{Length,0,0,Upper,Upper},
                         {Length+Upper*.55f,0,0,.1f,.1f}},A,Axis,6);
            else
                Surface({{-Lower*.68f,0,0,.1f,.1f},{-Lower*.34f,0,0,Lower*.86f,Lower*.86f},
                         {Length*.15f,0,0,Lower,Lower},{Length*.66f,0,0,Upper,Upper},
                         {Length,0,0,Upper*.94f,Upper*.94f},{Length+Upper*.5f,0,0,Upper*.65f,Upper*.65f},
                         {Length+Upper*.71f,0,0,.1f,.1f}},A,Axis,10);
        };
        switch(Kind)
        {
        case EShape::ClapIn:
        case EShape::ClapOut:
        case EShape::Body:
        case EShape::Seated:
            Surface({{-8,0,0,.1f,.1f},{-7,0,0,12,17},{-4,0,0,13,17.5f},{12,0,0,11,15},
                     {27,0,0,12,16.5f},{37,0,0,13,19},{43,0,0,11,20},{47,0,0,9,18},
                     {50,0,0,8,11},{52,0,0,7,8},{53,0,0,.1f,.1f}});
            if (!bCompact)
                Surface({{49,0,0,8,9},{52,0,0,8.5f,9},{54,0,0,8,8.5f},{54,0,0,6,6}});
            for (float S:{-1.f,1.f})
            {
                const bool Sit=Kind==EShape::Seated;
                const FVector3f Elbow(-2,20*S,Sit?18.f:17.f);
                Limb(Elbow,FVector3f(0,17*S,43),5,6.6f);
                if(Kind==EShape::ClapIn || Kind==EShape::ClapOut)
                    Limb(FVector3f(17,Kind==EShape::ClapIn?6*S:16*S,31),Elbow,3.8f,5);
                else Limb(Sit?FVector3f(18,12*S,10):FVector3f(5,21*S,-5),Elbow,3.8f,5);
            }
            break;
        case EShape::PalmIn:
        case EShape::PalmOut:
            for(float S:{-1.f,1.f})
                Limb({21,Kind==EShape::PalmIn?3*S:17*S,39},{17,Kind==EShape::PalmIn?6*S:16*S,31},3,3.6f);
            break;
        case EShape::Hands:
        case EShape::Lap:
            for (float S:{-1.f,1.f})
            {
                if (Kind==EShape::Lap) Limb({27,9*S,9},{17,12*S,10},3,3.4f);
                else Limb({7,21*S,-14},{5,21*S,-4},2.8f,3.5f);
            }
            break;
        case EShape::Features:
            // Restrained facial landmarks for close seats. The same transform as
            // the face keeps these in place when a guest turns toward the stage.
            for (float S:{-1.f,1.f})
            {
                Surface({{8.1f,9.3f,S*3.7f,.1f,.1f},{8.45f,9.15f,S*3.7f,.55f,.56f},
                         {9.25f,9.15f,S*3.7f,.55f,.56f},{9.6f,9.3f,S*3.7f,.1f,.1f}},
                         FVector3f::ZeroVector,FQuat4f::Identity,8);
                Limb({9.75f,S*2.2f,10.6f},{8.25f,S*5.1f,10.9f},.24f,.15f);
                Limb({10.39f,0,1.65f},{9.99f,S*2.2f,1.89f},.16f,.1f);
            }
            break;
        case EShape::Face:
            Surface({{-13,0,0,5.8f,5.8f},{-5,0,0,5.6f,5.8f},{-3,5,0,5,5},{-.5f,3,0,7.3f,6.8f},
                     {4,1,0,9.3f,8.1f},{8,0,0,10,8.6f},{12,0,0,10,8.8f},{16,0,0,9.7f,8.5f},
                     {19,0,0,8,7.3f},{21,0,0,5,4.6f},{22,0,0,.1f,.1f}});
            if (!bCompact)
            {
                // A small bridge, tip and ears keep the profile legible without textures.
                Surface({{4,9,0,.3f,.3f},{5,10,0,1.5f,1.25f},{6,10,0,1.8f,1.2f},
                         {10,9,0,1.5f,1},{12,9,0,.2f,.2f}}, FVector3f::ZeroVector,FQuat4f::Identity,8);
                for(float S:{-1.f,1.f})
                    Surface({{3,0,8*S,.1f,.1f},{4,0,8*S,1.6f,1.2f},{8,0,8*S,2,1.6f},
                             {10,0,8*S,.2f,.2f}}, FVector3f::ZeroVector,FQuat4f::Identity,8);
            }
            break;
        case EShape::Long:
        case EShape::Bun:
        case EShape::Hair:
            if (Kind==EShape::Long)
                Surface({{-15,-8,0,.1f,.1f},{-14,-8,0,4,9},{-5,-7,0,6,11},{8,-5,0,8,10},
                         {14,-4,0,7,9},{19,-4,0,.1f,.1f}});
            if (Kind==EShape::Bun)
                Surface({{11,-10,0,.1f,.1f},{13,-11,0,5,5},{17,-11,0,6,6},
                         {21,-10,0,5,5},{23,-9,0,.1f,.1f}});
            if (!bCompact)
            {
                for (float S:{-1.f,1.f})
                    Surface({{7,3,7.8f*S,.1f,.1f},{10,3,7.7f*S,2.2f,1.2f},
                             {15,2,6.8f*S,4.4f,2.3f},{18,0,5*S,4,2}});
                if (Kind==EShape::Hair)
                    Surface({{13,8,2,.3f,.3f},{16,7,1,4,5},{19,6,-1,5,6},
                             {22,4,-2,4,5},{24,2,-2,.1f,.1f}});
            }
            Surface({{0,-7,0,.1f,.1f},{2,-7,0,3,6},{9,-5,0,6.3f,9.3f},{12,-3,0,9,9.6f},
                     {15,0,0,10.4f,9.6f},{17,0,0,10.4f,9.2f},{20,0,0,8.8f,7.7f},
                     {22,-.5f,0,6.6f,5.7f},{23.5f,-1,0,3.8f,3.5f},{24,-1,0,.1f,.1f}});
            break;
        case EShape::StepA:
        case EShape::StepB:
        case EShape::Legs:
        case EShape::Bent:
            for(float S:{-1.f,1.f})
            {
                const bool Sit=Kind==EShape::Bent;
                const float X=Sit?36.f:Kind==EShape::StepA?16*S:Kind==EShape::StepB?-16*S:0.f;
                const FVector3f Knee((Sit?X:X*.55f)+2,10*S,Sit?49.f:44.f);
                Limb({X,11*S,8},Knee,5.6f,7);
                Limb(Knee,{0,9*S,Sit?53.f:85.f},7.1f,9.6f);
                if (bCompact)
                {
                    Surface({{0,X+5,11*S,12,5.8f},{5,X+5,11*S,12,5.8f},{11,X,11*S,5,5}},
                            FVector3f::ZeroVector,FQuat4f::Identity,8);
                    continue;
                }
                Surface({{0,X+5,11*S,12,5.8f},{2,X+5,11*S,12.6f,6},{6,X+5,11*S,12,5.7f},
                         {10,X,11*S,6,5.5f},{12,X,11*S,.1f,.1f}}, FVector3f::ZeroVector,FQuat4f::Identity,10);
            }
            break;
        case EShape::Count: return nullptr;
        }
        auto* Model=NewObject<UStaticMesh>(GetTransientPackage());
        // Match the group to the component override even in cooked fast builds.
        auto* SurfaceMaterial=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
        FStaticMaterial Fabric(SurfaceMaterial,MaterialSlot);
        Fabric.UVChannelData.bInitialized=true;
        Fabric.UVChannelData.LocalUVDensities[0]=100.f;
        Model->GetStaticMaterials().Add(Fabric);
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bFastBuild=true;Params.bCommitMeshDescription=false;Params.bMarkPackageDirty=false;
        Params.bBuildSimpleCollision=Kind==EShape::Body || Kind==EShape::Seated;
        if(!Model->BuildFromMeshDescriptions({&Mesh},Params))return nullptr;
        Slot=Model;
        return Model;
    }

    void FSection::Add(FVector Center, double Yaw, double Height, double Width, double Lean,
                       double Look, float Pick, float Style, double Scale)
    {
        const FRotator Facing(0,Yaw,0);
        const double Waist=bSeated?53:91*Height;
        const FTransform Torso(Facing,Center+FVector(0,0,Waist*Scale),FVector(Width,Width,Height)*Scale);
        const FVector Head=Center+Facing.RotateVector(FVector(Lean*.7,0,Waist+47*Height+9)*Scale);
        const FTransform Profile(FRotator(0,Yaw+Look,0),Head,FVector(Scale));
        const bool AltSkin=!bCompact && FMath::Frac(Pick*13.f)>.62f;
        Parts[Pick<.18f?Rust:Pick<.38f?Jade:Pick<.56f?Sand:Navy].Add(Torso);
        Parts[AltSkin?FaceB:Face].Add(Profile);
        if (Style>.085f)
            Parts[bCompact?Short:Style>.77f?Long:Style>.61f?Bun:Short].Add(Profile);
        if (!bCompact) Parts[Features].Add(Profile);
        Parts[AltSkin?HandsB:Hands].Add(Torso);
        // Keep the full silhouette at arena scale, including the seated legs.
        Parts[Trousers].Emplace(Facing,Center,FVector(1,Width,bSeated?1:Height)*Scale);
    }

    bool FSection::Commit(USceneComponent* Root,TArray<TObjectPtr<UInstancedStaticMeshComponent>>& Components)
    {
        const EShape Jacket=bSeated?EShape::Seated:EShape::Body;
        const EShape Cuffs=bSeated?EShape::Lap:EShape::Hands;
        const EShape Shapes[Count]={Jacket,Jacket,Jacket,Jacket,bSeated?EShape::Bent:EShape::Legs,
            EShape::Face,EShape::Face,Cuffs,Cuffs,EShape::Hair,EShape::Long,EShape::Bun,EShape::Features};
        const FColor Colors[Count]={{44,62,86},{135,68,72},{51,100,95},{156,143,124},{28,33,44},
            {195,144,115},{132,84,63},{195,144,115},{132,84,63},{46,35,32},{77,50,37},{112,77,50},{45,30,27}};
        for(int32 I=0;I<Count;++I)
        {
            if (Parts[I].IsEmpty()) continue;
            auto* Model=Shape(Shapes[I],bCompact);
            if (!Model) return false;
            auto* Batch=NewObject<UInstancedStaticMeshComponent>(Root->GetOwner(),NAME_None,RF_Transient);
            Components.Add(Batch);
            Batch->SetupAttachment(Root);
            Batch->SetMobility(EComponentMobility::Movable);
            Batch->SetStaticMesh(Model);
            Batch->SetCollisionProfileName(TEXT("BlockAll"));
            Batch->SetCollisionEnabled(I<=Sand?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
            Batch->SetCanEverAffectNavigation(false);
            Batch->SetCastShadow(!bCompact && I<=FaceB);
            if (bCompact)
            {
                // Use the room's lighting without contributing tens of thousands
                // of small secondary surfaces to the indirect lighting cache.
                Batch->SetAffectDynamicIndirectLighting(false);
                Batch->SetAffectDistanceFieldLighting(false);
            }
            TSAVScenery::Tint(Batch,Colors[I],I<=Sand ? .42f : I>=Face && I<=HandsB ? .56f : .32f);
            Batch->RegisterComponent();
            Batch->AddInstances(Parts[I],false,false,false);
            Register65(Batch,I,bSeated,bCompact);
        }
        return true;
    }
}

namespace TSAVCrowd
{
    struct FRow65
    {
        TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
        int32 Id; bool Seated,Compact;
        TArray<FTransform> Rest;
    };
    struct FRoom65
    {
        TArray<FRow65> Batches;
        FString Pose=TEXT("Reset");
        FGuid Session;
        double Start=0, Last=-1, Until=0, Prev=-1;
        int32 Revision=-1;
        TArray<TPair<double,FString>> Cues;
        bool Dirty=false;
    };
    static TMap<TWeakObjectPtr<UWorld>,FRoom65> Rooms65;
    void Register65(UInstancedStaticMeshComponent* Batch,int32 Index,bool Seated,bool Compact)
    {
        auto& R=Rooms65.FindOrAdd(Batch->GetWorld());
        R.Batches.Add({Batch,Index,Seated,Compact,{}});
        R.Dirty=true;
    }
    void Pose65(UWorld* World,const FString& Pose)
    {
        auto& R=Rooms65.FindOrAdd(World);
        R.Pose=Pose; R.Start=World->GetTimeSeconds(); R.Dirty=true;
    }
    void Tick65(UWorld* World)
    {
        if(!FApp::CanEverRender())return;
        for(auto It=Rooms65.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
        auto* Room=Rooms65.Find(World);
        if(!Room)return;
        auto& R=*Room;
        const double Now=World->GetTimeSeconds();
        auto* Doc=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        if(!Doc)return;
        if(R.Session!=Doc->PlanSession)
        {
            R.Session=Doc->PlanSession;R.Revision=-1;R.Prev=-1;
            Pose65(World,TEXT("Reset"));
        }
        if(R.Revision!=Doc->PlanRevision)
        {
            R.Cues.Reset();R.Revision=Doc->PlanRevision;
            TSharedPtr<FJsonObject> Data;
            const TSharedPtr<FJsonObject>* Studio=nullptr;
            const TArray<TSharedPtr<FJsonValue>>* Cues=nullptr;
            if(Doc->PlanJson.Contains(TEXT("audienceCues")) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Doc->PlanJson),Data)
              && Data && Data->TryGetObjectField(TEXT("studio65"),Studio)&&(*Studio)->TryGetArrayField(TEXT("audienceCues"),Cues))
                for(const auto& Value:*Cues)if(Value->Type==EJson::Object)
                {
                    double At;FString Pose;
                    if(Value->AsObject()->TryGetNumberField(TEXT("at"),At)&&Value->AsObject()->TryGetStringField(TEXT("pose"),Pose))
                        R.Cues.Emplace(At,Pose);
                }
        }
        if(auto* Time=World->GetSubsystem<UTSAVTimeline>())
        {
            const double T=Time->Position();
            if(T!=R.Prev && (Time->Playing()||R.Prev>=0))
            {
                if(T<R.Prev){R.Prev=-1;Pose65(World,TEXT("Reset"));}
                for(auto& Cue:R.Cues)if(Cue.Key>R.Prev&&Cue.Key<=T)Pose65(World,Cue.Value);
            }
            R.Prev=T;
        }
        bool Enter=R.Pose==TEXT("Enter"), Exit=R.Pose==TEXT("Exit"), Clap=R.Pose==TEXT("Applaud");
        const double Age=FMath::Max(0.,Now-R.Start);
        if(!R.Dirty&&(!Clap&&!(Enter||Exit)))return;
        if(!R.Dirty&&Now-R.Last<.125)return;
        if(!R.Dirty&&!Clap&&R.Last-R.Start>=6.)return;
        R.Batches.RemoveAll([](const FRow65& B){return !B.Mesh.IsValid();});
        const bool Phase=(int(Age*7)%2)!=0;
        const bool Moving=(Enter||Exit)&&Age<6;
        const bool Reset=R.Pose==TEXT("Reset")||(Enter&&!Moving);
        for(auto& B:R.Batches)
        {
            auto* M=B.Mesh.Get();const int32 I=B.Id;
            M->SetVisibility(!Exit||Moving);
            if(Exit&&!Moving)continue;
            if(B.Rest.IsEmpty()&&!Reset)
                for(int32 J=0;J<M->GetInstanceCount();J++)
                {
                    FTransform T;
                    M->GetInstanceTransform(J,T);
                    B.Rest.Add(T);
                }
            const bool Seat=Reset?B.Seated:R.Pose==TEXT("Sit");
            if(I<=8)
            {
                EShape Style=I<=3?(Seat?EShape::Seated:Clap?(Phase?EShape::ClapIn:EShape::ClapOut):EShape::Body):
                    I==4?(Seat?EShape::Bent:Moving?(Phase?EShape::StepA:EShape::StepB):EShape::Legs):
                    I<=6?EShape::Face:Seat?EShape::Lap:Clap?(Phase?EShape::PalmIn:EShape::PalmOut):EShape::Hands;
                if(auto* Model=Shape(Style,B.Compact);Model&&M->GetStaticMesh()!=Model)M->SetStaticMesh(Model);
            }
            if((R.Dirty||Moving||Enter)&&!B.Rest.IsEmpty())
            {
                TArray<FTransform> Edits=B.Rest;
                for(auto& X:Edits)
                {
                    if(Seat!=B.Seated&&I!=4)X.AddToTranslation({0,0,(Seat?-38.:38.)*X.GetScale3D().Z});
                    if(Moving)
                    {
                        double Dist=FMath::Clamp(Age/6.,0.,1.);
                        X.AddToTranslation(FVector((Enter?1.-Dist:Dist)*480.,0,I==4?0.:1.6*FMath::Abs(FMath::Sin(Age*11))));
                        if(Exit)X.SetRotation(FQuat(FVector::UpVector,PI)*X.GetRotation());
                    }
                }
                M->BatchUpdateInstancesTransforms(0,Edits,false,true,true);
                if(Reset)B.Rest.Reset();
            }
        }
        R.Last=Now;R.Dirty=false;
    }
}
