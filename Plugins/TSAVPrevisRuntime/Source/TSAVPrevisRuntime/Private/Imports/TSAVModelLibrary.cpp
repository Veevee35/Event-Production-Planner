// Copyright TSAV. All Rights Reserved.
#include "Imports/TSAVModel.h"

#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

FString FTSAVModelSpec::ModelFolder(bool bIsStage)
{
    return FPaths::ProjectSavedDir()/TEXT("ModelLibrary")/(bIsStage?TEXT("Stages"):TEXT("Venues"));
}

void FTSAVModelSpec::SavedModels(bool bIsStage,TArray<FString>& FileNames)
{
    FileNames.Reset();
    IFileManager::Get().FindFiles(FileNames,*(ModelFolder(bIsStage)/TEXT("*.tsavmodel")),true,false);
    FileNames.Sort([](const FString& A,const FString& B){return A>B;});
}

bool FTSAVModelSpec::SaveModel(FString& FileName,FString& Error) const
{
    FileName.Reset();
    Error.Reset();
    if (!Valid())
    {
        Error=TEXT("Choose a model and check its name, size and inventory details before saving.");
        return false;
    }
    FString Json;
    if (!FJsonObjectConverter::UStructToJsonObjectString(*this,Json))
    {
        Error=TEXT("Could not serialize this model.");
        return false;
    }
    IFileManager& Files=IFileManager::Get();
    const FString Dir=ModelFolder(bStage);
    Files.MakeDirectory(*Dir,true);
    // A short ID disambiguates saves made at the same time. The no-replace flag
    // also protects existing library entries if two app windows save at once.
    const FString Label=FPaths::MakeValidFileName(Name.Left(60),TEXT('_'));
    const FString Candidate=FDateTime::Now().ToString(TEXT("%Y-%m-%d %H-%M-%S"))+TEXT(" ")+
        FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8)+TEXT(" - ")+Label+TEXT(".tsavmodel");
    if (!FFileHelper::SaveStringToFile(Json,*(Dir/Candidate),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
        &Files,FILEWRITE_NoReplaceExisting))
    {
        Error=TEXT("Could not add a new library copy. Check free space and folder access.");
        return false;
    }
    FileName=Candidate;
    return true;
}

bool FTSAVModelSpec::ReadModel(const FString& FileName,bool bIsStage,FTSAVModelSpec& Result,FString& Error)
{
    Error=TEXT("This saved model is missing or invalid. Choose another copy or browse for the original.");
    if (!FileName.EndsWith(TEXT(".tsavmodel")) || FileName.Contains(TEXT("/")) || FileName.Contains(TEXT("\\")) ||
        FileName.Contains(TEXT(":")) || FileName.Len()>240) return false;
    const FString Path=ModelFolder(bIsStage)/FileName;
    const int64 Bytes=IFileManager::Get().FileSize(*Path);
    if (Bytes<=0 || Bytes>48*1024*1024) return false;
    FString Json;
    FTSAVModelSpec Value;
    if (!FFileHelper::LoadFileToString(Json,*Path) ||
        !FTSAVModelSpec::FromJson(Json,Value) ||
        Value.bStage!=bIsStage) return false;
    if (!Value.CookedPath.IsEmpty())
    {
        TArray<FString> Available;
        Meshes(Available);
        if (!Available.Contains(Value.CookedPath))
        {
            Error=TEXT("That Unreal mesh is missing from this build. Select another mesh.");
            return false;
        }
    }
    Result=MoveTemp(Value);
    Error.Reset();
    return true;
}
