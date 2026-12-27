// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Lighting/TSAVRigExchange.h"
#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace TSAVStudyIO
{
    // The browser receives patch information only, never the original archive or a disk path.
    inline bool ReadRig(const FString& Filename,const FString& Ext,TSharedRef<FJsonObject> Out)
    {
        FString Error;
        FTSAVRigDocument Rig;
        if(Ext==TEXT("mvr"))
        {
            if(!TSAVRigExchange::ReadMVR(Filename,Rig,Error))
            {
                Out->SetStringField(TEXT("issue"),Error);
                return true;
            }
        }
        else
        {
            FTSAVGDTFProfile Profile;
            if(!TSAVRigExchange::LoadGDTF(Filename,Profile,Error))
            {
                Out->SetStringField(TEXT("issue"),Error);
                return true;
            }
            Rig.Profiles.Add(FPaths::GetCleanFilename(Filename),MoveTemp(Profile));
        }
        TArray<TSharedPtr<FJsonValue>> Fixtures,Profiles,Warnings;
        for(const auto& Item : Rig.Fixtures)
        {
            const auto Row=MakeShared<FJsonObject>();
            Row->SetStringField(TEXT("id"),Item.Id.ToString(EGuidFormats::Digits));
            Row->SetStringField(TEXT("name"),Item.Name);
            Row->SetStringField(TEXT("profile"),Item.Profile);
            Row->SetStringField(TEXT("mode"),Item.Mode);
            Row->SetNumberField(TEXT("universe"),Item.Universe);
            Row->SetNumberField(TEXT("address"),Item.Address);
            Fixtures.Add(MakeShared<FJsonValueObject>(Row));
        }
        int32 Count=0;
        for(const auto& Pair : Rig.Profiles)
        {
            for(const auto& Mode : Pair.Value.Modes)
            {
                if((Count+=Mode.DMX.Functions.Num())>80000)
                {
                    Out->SetStringField(TEXT("issue"),TEXT("Split the comparison into smaller groups of fixtures."));
                    return true;
                }
                const auto Row=MakeShared<FJsonObject>();
                Row->SetStringField(TEXT("profile"),Pair.Key);
                Row->SetStringField(TEXT("name"),Pair.Value.Name);
                Row->SetStringField(TEXT("mode"),Mode.DMX.ModeName);
                Row->SetNumberField(TEXT("span"),Mode.DMX.ChannelSpan);
                TArray<TSharedPtr<FJsonValue>> Functions;
                for(const FDMXFixtureFunction& Fn : Mode.DMX.Functions)
                {
                    const auto Record=MakeShared<FJsonObject>();
                    Record->SetStringField(TEXT("attribute"),Fn.Attribute.Name.ToString());
                    Record->SetNumberField(TEXT("offset"),Fn.Channel);
                    Record->SetNumberField(TEXT("bytes"),Fn.GetNumChannels());
                    Record->SetBoolField(TEXT("lsb"),Fn.bUseLSBMode);
                    Functions.Add(MakeShared<FJsonValueObject>(Record));
                }
                Row->SetArrayField(TEXT("functions"),Functions);
                Profiles.Add(MakeShared<FJsonValueObject>(Row));
            }
            for(const FString& Warning : Pair.Value.Warnings)Rig.Warnings.AddUnique(Warning);
        }
        for(const FString& Warning : Rig.Warnings)Warnings.Add(MakeShared<FJsonValueString>(Warning));
        const auto Data=MakeShared<FJsonObject>();
        Data->SetArrayField(TEXT("profiles"),Profiles);
        Data->SetArrayField(TEXT("fixtures"),Fixtures);
        Data->SetArrayField(TEXT("warnings"),Warnings);
        FString Text;
        const auto Writer=TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
        if(FJsonSerializer::Serialize(Data,Writer))Out->SetStringField(TEXT("text"),Text);
        else Out->SetStringField(TEXT("issue"),TEXT("Could not read this rig."));
        return true;
    }

    inline bool SavePattern(const FString& Content,const FString& Target,IFileManager& Files)
    {
        static const uint8 Signature[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
        TArray<uint8> Data;
        return Content.Len()<24000000 && FBase64::Decode(Content,Data) && Data.Num()>33 &&
            FMemory::Memcmp(Data.GetData(),Signature,sizeof(Signature))==0 &&
            FFileHelper::SaveArrayToFile(Data,*Target,&Files,FILEWRITE_NoReplaceExisting);
    }
}
