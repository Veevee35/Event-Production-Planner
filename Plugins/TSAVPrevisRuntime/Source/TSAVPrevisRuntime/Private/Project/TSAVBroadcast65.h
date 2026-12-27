// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace TSAVBroadcast65
{
    bool Handle(UWorld* World,const FString& Body,const TSharedRef<FJsonObject>& Out,int32& Code);
}
