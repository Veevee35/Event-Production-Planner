// Copyright TSAV. All Rights Reserved.
#pragma once

#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"

// Positions are centimetres and rotations use Unreal's pitch/yaw/roll order.
// Never accept a network actor path, asset, class, scale or executable command.
namespace TSAVSharedLayout
{
    inline TArray<double> Pose(const AActor* Actor)
    {
        const FVector P=Actor->GetActorLocation();
        const FRotator R=Actor->GetActorRotation();
        return {P.X,P.Y,P.Z,R.Pitch,R.Yaw,R.Roll};
    }

    inline bool Read(const TSharedPtr<FJsonObject>& Row,const TCHAR* Field,TArray<double>& Result)
    {
        const TArray<TSharedPtr<FJsonValue>>* Data=nullptr;
        if(!Row->TryGetArrayField(Field,Data)||Data->Num()!=6)return false;
        for(const auto& V:*Data)
        {
            if(!V || V->Type!=EJson::Number || !FMath::IsFinite(V->AsNumber()) ||
                FMath::Abs(V->AsNumber())>(Result.Num()<3?1000000.:360.))return false;
            Result.Add(V->AsNumber());
        }
        return true;
    }

    inline void Exchange(UWorld* World,UTSAVCommandSubsystem* Commands,
                         const TSharedPtr<FJsonObject>& Request,const TSharedRef<FJsonObject>& Reply)
    {
        using FValue=TSharedPtr<FJsonValue>;
        const TArray<FValue>* Updates=nullptr;
        if(!World || !Commands || !Request->TryGetArrayField(TEXT("edits"),Updates)|| Updates->Num()>32)return;
        if(Commands->EditingTransform()){Reply->SetBoolField(TEXT("busy"),true);return;}
        TMap<FString,AActor*> Actors;
        for(TActorIterator<AActor> It(World);It;++It)
        {
            const auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(Meta && Meta->ObjectId.IsValid() && !It->GetAttachParentActor() && It->GetRootComponent() &&
               It->GetRootComponent()->Mobility==EComponentMobility::Movable)
                Actors.Add(Meta->ObjectId.ToString(),*It);
        }
        TArray<FValue> Applied;
        for(const auto& Entry:*Updates)
        {
            if(!Entry || Entry->Type!=EJson::Object)continue;
            const auto Row=Entry->AsObject();
            FString Key;
            TArray<double> Before,After;
            if(!Row || !Row->TryGetStringField(TEXT("id"),Key) ||
               !Read(Row,TEXT("before"),Before)||!Read(Row,TEXT("pose"),After))continue;
            AActor* A=Actors.FindRef(Key);
            if(!IsValid(A))continue;
            const auto* Meta=A->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(!Meta || Meta->bLocked)continue;
            auto ToTransform=[A](const TArray<double>& V)
            {
                return FTransform(FRotator(V[3],V[4],V[5]),FVector(V[0],V[1],V[2]),A->GetActorScale3D());
            };
            if(!A->GetActorTransform().Equals(ToTransform(Before),0.0001))continue;
            const FTransform Desired=ToTransform(After);
            if(!A->GetActorTransform().Equals(Desired))
                Commands->SetActorTransform(A,Desired,FText::FromString(TEXT("Shared layout move")));
            if(A->GetActorTransform().Equals(Desired,0.0001))
                Applied.Add(MakeShared<FJsonValueString>(Key));
        }
        const TSharedPtr<FJsonObject>* Markers=nullptr;
        Request->TryGetObjectField(TEXT("markers"),Markers);
        TArray<FValue> Results;
        for(const auto& Pair:Actors)
        {
            auto* A=Pair.Value;
            if(!IsValid(A))continue;
            const auto* Meta=A->FindComponentByClass<UTSAVSceneObjectComponent>();
            if(!Meta)continue;
            auto Item=MakeShared<FJsonObject>();
            Item->SetStringField(TEXT("id"),Pair.Key);
            Item->SetStringField(TEXT("name"),Meta->DisplayName.ToString().Left(100));
            Item->SetBoolField(TEXT("locked"),Meta->bLocked);
            Item->SetBoolField(TEXT("selected"),Meta->IsSelected());
            TArray<FValue> Values;
            for(double V:Pose(A))Values.Add(MakeShared<FJsonValueNumber>(V));
            Item->SetArrayField(TEXT("pose"),Values);
            Results.Add(MakeShared<FJsonValueObject>(Item));
            FString Color;
            if(Markers && (*Markers)->TryGetStringField(Pair.Key,Color)&&Color.Len()==7)
            {
                FVector Center,Extent;
                A->GetActorBounds(false,Center,Extent);
                DrawDebugBox(World,Center,Extent+FVector(4.),FColor::FromHex(Color),false,1.1f,0,2.f);
            }
        }
        Reply->SetArrayField(TEXT("items"),Results);
        Reply->SetArrayField(TEXT("applied"),Applied);
    }
}
