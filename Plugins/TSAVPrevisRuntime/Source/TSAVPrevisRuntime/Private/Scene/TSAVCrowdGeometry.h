// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class UInstancedStaticMeshComponent;
class USceneComponent;

class UWorld;
namespace TSAVCrowd
{
    void Register65(UInstancedStaticMeshComponent* Batch,int32 Index,bool Seated,bool Compact);
    void Pose65(UWorld* World,const FString& Pose);
    void Tick65(UWorld* World);
    // One transform per visible part. Guests share the same meshes in every section.
    class FSection
    {
        enum EBatch { Navy, Rust, Jade, Sand, Trousers, Face, FaceB, Hands, HandsB, Short, Long, Bun, Features, Count };
        TArray<FTransform> Parts[Count];
        bool bSeated, bCompact;
    public:
        FSection(bool Seated, bool Compact) : bSeated(Seated), bCompact(Compact) {}
        void Add(FVector Center, double Yaw, double Height, double Width, double Lean,
                 double Look, float Pick, float Style, double Scale=1.);
        bool Commit(USceneComponent* Root, TArray<TObjectPtr<UInstancedStaticMeshComponent>>& Components);
    };
}
