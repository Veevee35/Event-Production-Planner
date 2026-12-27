// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"

// Only a foreground OS picker may supply a source. Network metadata never
// determines a filesystem path outside the project's isolated media cache.
namespace TSAVAssetCache
{
    constexpr int32 Chunk=1024*1024;
    struct FSource { FString Token, Path; };
    inline FSource& Source(){static FSource File;return File;}

    inline bool Supported(const FString& Name)
    {
        static const TSet<FString> Types={TEXT("mp4"),TEXT("mov"),TEXT("webm"),TEXT("mp3"),TEXT("wav"),
            TEXT("flac"),TEXT("png"),TEXT("jpg"),TEXT("jpeg"),TEXT("gdtf"),TEXT("ies"),TEXT("mvr"),
            TEXT("obj"),TEXT("stl"),TEXT("glb"),TEXT("tsavmodel"),TEXT("tsavshow"),TEXT("csv"),TEXT("json")};
        return Types.Contains(FPaths::GetExtension(Name).ToLower());
    }

    inline bool Select(const FString& Selected,const TSharedRef<FJsonObject>& Out)
    {
        const int64 Size=IFileManager::Get().FileSize(*Selected);
        if(!Supported(Selected)||Size<=0||Size>2147483648LL)
        {
            Out->SetStringField(TEXT("issue"),TEXT("Choose supported media, fixture or model data up to 2 GiB."));
            return true;
        }
        auto& Pick=Source();
        Pick.Path=Selected;Pick.Token=FGuid::NewGuid().ToString();
        Out->SetStringField(TEXT("token"),Pick.Token);
        Out->SetStringField(TEXT("name"),FPaths::GetCleanFilename(Selected));
        Out->SetNumberField(TEXT("size"),double(Size));
        return true;
    }

    inline bool Handle(const TSharedPtr<FJsonObject>& Req,const FString& Project,const TSharedRef<FJsonObject>& Out)
    {
        FString Op,Id,Name,Token;
        if(!Req || !Req->TryGetStringField(TEXT("op"),Op))return false;
        auto& Files=IFileManager::Get();
        const auto Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SharedAssets")/Project);
        if(Op==TEXT("folder"))
        {
            if(!Files.MakeDirectory(*Root,true))return false;
            FPlatformProcess::ExploreFolder(*Root);
            return true;
        }
        FString File;
        if(Op==TEXT("source"))
        {
            if(!Req->TryGetStringField(TEXT("token"),Token)||Token.IsEmpty()||Token!=Source().Token)return false;
            File=Source().Path;
        }
        else
        {
            if(!Req->TryGetStringField(TEXT("id"),Id)||Id.Len()!=64||
               !Req->TryGetStringField(TEXT("name"),Name)||Name.IsEmpty()||Name.Len()>100||!Supported(Name))return false;
            for(TCHAR C:Id)if(!FChar::IsHexDigit(C))return false;
            for(TCHAR C:Name)if(!FChar::IsAlnum(C)&&C!='-'&&C!='_'&&C!='.'&&C!=' ')return false;
            const FString Dir=Root/Id;
            if(!Files.MakeDirectory(*Dir,true))return false;
            File=Dir/(TEXT("Media-")+Name);
            if(Op==TEXT("stat")){Out->SetNumberField(TEXT("size"),double(Files.FileSize(*File)));return true;}
            if(Op==TEXT("finish"))
            {
                const auto Part=File+TEXT(".part");
                return Files.FileSize(*Part)>0 && Files.Move(*File,*Part,true);
            }
        }
        int32 Index=0;
        if(!Req->TryGetNumberField(TEXT("index"),Index)||Index<0||Index>=2048)return false;
        int64 Offset=int64(Index)*Chunk;
        TArray<uint8> Data;
        if(Op==TEXT("write"))
        {
            FString Encoded;File+=TEXT(".part");
            if(!Req->TryGetStringField(TEXT("data"),Encoded)||Encoded.Len()>1400000||
               !FBase64::Decode(Encoded,Data)||Data.Num()>Chunk||Data.IsEmpty()||
               (Index>0 && Files.FileSize(*File)!=Offset))return false;
            TUniquePtr<FArchive> Stream(Files.CreateFileWriter(*File,Index?FILEWRITE_Append:0));
            if(!Stream)return false;
            Stream->Serialize(Data.GetData(),Data.Num());
            return Stream->Close()&&!Stream->IsError();
        }
        if(Op!=TEXT("read") && Op!=TEXT("source"))return false;
        TUniquePtr<FArchive> Stream(Files.CreateFileReader(*File));
        if(!Stream || Offset>=Stream->TotalSize())return false;
        Stream->Seek(Offset);
        Data.SetNumUninitialized(int32(FMath::Min<int64>(Chunk,Stream->TotalSize()-Offset)));
        Stream->Serialize(Data.GetData(),Data.Num());
        if(Stream->IsError())return false;
        Out->SetStringField(TEXT("data"),FBase64::Encode(Data));
        return true;
    }
}
