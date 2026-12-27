// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class UTSAVPlanningSubsystem;
class UTSAVProjectSubsystem;
class UTSAVCommandSubsystem;
class FJsonObject;
namespace TSAVStudio65
{
    void Handle(UTSAVPlanningSubsystem* Planner,UWorld* World,UTSAVProjectSubsystem* Doc,UTSAVCommandSubsystem* Commands,
        bool Build,TSharedRef<FJsonObject> Request,TSharedRef<FJsonObject> Out);
}
