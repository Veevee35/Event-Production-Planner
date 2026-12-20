// Copyright TSAV. All Rights Reserved.
#include "TSAVCrowdGeometry.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace TSAVCrowd
{
    struct FRing { float Z, X, Y, RadiusX, RadiusY; };

    // Build a few shared meshes, never a unique body per guest. A loop of eight
    // vertices is enough for a rounded profile when normals follow the taper.
    UStaticMesh* Shape(EShape Kind)
    {
        static TWeakObjectPtr<UStaticMesh> Cached[4];
        auto& Slot=Cached[int32(Kind)];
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
        auto Surface=[&](const TArray<FRing>& Rings)
        {
            constexpr int32 Sides=8;
            FVertexInstanceID V[2][Sides];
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
                    Positions[Id]=At(R);
                    const FVertexInstanceID Vertex=Mesh.CreateVertexInstance(Id);
                    V[I%2][J]=Vertex;
                    const FVector3f Around=FVector3f(-R.RadiusX*S,R.RadiusY*C,0).GetSafeNormal();
                    Normals[Vertex]=FVector3f::CrossProduct(Around,At(Next)-At(Prev)).GetSafeNormal();
                    Tangents[Vertex]=Around;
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
        switch(Kind)
        {
        case EShape::Body:
            Surface({{-8,0,0,.1f,.1f},{-7,0,0,12,17},{19,0,0,12,16},{35,0,0,13,19},{45,0,0,10,21},{52,0,0,8,9},{53,0,0,.1f,.1f}});
            for(float Side:{-1.f,1.f})
                Surface({{-10,5,22*Side,.1f,.1f},{-8,5,22*Side,4,4},{18,-1,22*Side,5,5},{40,0,19*Side,6,6},{47,0,17*Side,.1f,.1f}});
            break;
        case EShape::Face:
            Surface({{-13,0,0,6,6},{-6,0,0,6,6},{-4,4,0,7,7},{6,1,0,10,9},{14,0,0,10,9},{20,0,0,7,6},{22,0,0,.1f,.1f}});
            break;
        case EShape::Hair:
            Surface({{-3,-7,0,.1f,.1f},{-1,-7,0,3,7},{9,-2,0,10,10},{17,0,0,10,10},{23,0,0,6,6},{24,0,0,.1f,.1f}});
            break;
        case EShape::Legs:
            for(float Side:{-1.f,1.f})
                Surface({{0,4,11*Side,12,6},{7,3,11*Side,12,7},{12,-1,11*Side,6,6},{42,3,10*Side,7,7},{85,0,9*Side,10,9},{90,0,9*Side,.1f,.1f}});
            break;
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
        Params.bBuildSimpleCollision=Kind==EShape::Body;
        if(!Model->BuildFromMeshDescriptions({&Mesh},Params))return nullptr;
        Slot=Model;
        return Model;
    }
}
