// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace TSAVHistory
{
    bool Archive(const FString& Path);
    void Prune(const FString& Path);
    bool Request(const FString& Dir,const TSharedPtr<FJsonObject>& Input,const TSharedRef<FJsonObject>& Out,int32& Code);
    void Preflight(const TSharedPtr<FJsonObject>& Root,const TSharedRef<FJsonObject>& Out);
}
