// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class UWorld;
struct FTSAVTimelineData;
struct FTSAVEventOptions;

namespace TSAVOpening66
{
    bool CanBuild(UWorld* World,FString& Message);
    void Defaults(FTSAVEventOptions& Options);
    bool BuildGuided(UWorld* World,const FTSAVEventOptions& Options,FString& Message);
    bool IsOpening(UWorld* World);
    bool Recall(UWorld* World,double Seconds,bool bPlay,FString& Message);
    double Position(UWorld* World);
    bool Playing(UWorld* World);
    bool Check(UWorld* World,FString& Message);
    void View(UWorld* World,int32 Index);
    bool SetPalette(UWorld* World,int32 Index,FString& Message);
    void Relink(FTSAVTimelineData& Data);
}
