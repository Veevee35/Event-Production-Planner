// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class UTSAVPlanningSubsystem;
class FJsonObject;

struct FTSAVCrewVideo
{
    static bool Handle(UTSAVPlanningSubsystem* Owner, const TSharedPtr<FJsonObject>& Request,
                       const TSharedRef<FJsonObject>& Out, int32& Code);
    static void Tick(UTSAVPlanningSubsystem* Owner);
#if !UE_BUILD_SHIPPING
    static bool Review(UTSAVPlanningSubsystem* Owner, int32 Step);
#endif
};
