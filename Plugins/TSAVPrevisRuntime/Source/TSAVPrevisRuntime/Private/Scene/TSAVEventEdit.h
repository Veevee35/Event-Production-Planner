// Copyright TSAV. All Rights Reserved.
#pragma once
#include "Scene/TSAVEventBuilder.h"
#include "TSAVEventEdit.generated.h"

// Retain the generated name and pose separately from user changes to each scene object.
// Imported payloads remain on their actors so large venues are only saved once.
USTRUCT()
struct FTSAVEventMember
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id;
	UPROPERTY() FString Name;
	UPROPERTY() FVector Location=FVector::ZeroVector;
	UPROPERTY() FRotator Rotation=FRotator::ZeroRotator;
	UPROPERTY() int32 Universe=0;
	UPROPERTY() int32 Address=0;
};

USTRUCT()
struct FTSAVEventRecipe
{
	GENERATED_BODY()
	UPROPERTY() int32 Version=1;
	UPROPERTY() FTSAVEventOptions Options;
	UPROPERTY() TMap<FString,FTSAVEventMember> Members;
	UPROPERTY() TArray<FName> LightModels;
};

struct FTSAVEventEdit
{
	FTSAVEventRecipe Previous;
	TMap<FString,AActor*> Live;
	bool bInferred=false;
	static bool DecodeRecipe(const FString& Source, FTSAVEventRecipe& Result);
	bool Read(UWorld* World);
	bool Prepare(const FTSAVEventOptions& Options,const TArray<AActor*>& Staged,FString& Setup,FString& Error);
private:
	void Infer();
	void ReadLiveSettings();
};
