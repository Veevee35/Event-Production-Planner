// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class SWindow;
class FJsonObject;
namespace TSAVTeam
{
    bool Handle(const TSharedPtr<SWindow>& Window,const FString& Body,const TSharedRef<FJsonObject>& Out,int32& Code,bool Reviewing);
}
