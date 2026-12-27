// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class UTSAVPlanningSubsystem;
class UTSAVProjectSubsystem;
class FJsonObject;

namespace TSAVVariants
{
    FString Run(UTSAVPlanningSubsystem& Planner, UTSAVProjectSubsystem& Doc,
        const TSharedPtr<FJsonObject>& Request,const FString& Session,const TSharedRef<FJsonObject>& Out);
}
