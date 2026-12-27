// Copyright TSAV. All Rights Reserved.
#include "TSAVHistory.h"
#include "HAL/FileManager.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace TSAVHistory
{
    using FDoc=TSharedPtr<FJsonObject>;
    using FRows=TArray<TSharedPtr<FJsonValue>>;
    static FDoc Read(const FString& Text)
    {
        FDoc Doc;
        return !Text.IsEmpty() && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Doc)?Doc:nullptr;
    }
    static FDoc Child(const FDoc& Doc,const TCHAR* Key)
    {
        const FDoc* Item=nullptr;
        return Doc && Doc->TryGetObjectField(Key,Item)?*Item:nullptr;
    }
    static FString Field(const FDoc& Doc,const TCHAR* Key)
    {
        FString Text;
        if (Doc) Doc->TryGetStringField(Key,Text);
        return Text;
    }
    static FString Id(const FDoc& Doc,const TCHAR* Key) {return Field(Doc,Key).Replace(TEXT("-"),TEXT("")).ToUpper();}
    static int32 Number(const FDoc& Doc,const TCHAR* Key)
    {
        int32 N=0;
        if (Doc) Doc->TryGetNumberField(Key,N);
        return N;
    }
    static TArray<FDoc> Members(const FDoc& Doc,const TCHAR* Key)
    {
        TArray<FDoc> Result;
        const FRows* Rows=nullptr;
        if (Doc && Doc->TryGetArrayField(Key,Rows))
            for (const auto& Row : *Rows) if(Row && Row->Type==EJson::Object) Result.Add(Row->AsObject());
        return Result;
    }
    static FString Folder(const FString& Path)
    {
        return FPaths::GetPath(Path)/TEXT("Revisions")/FPaths::GetCleanFilename(Path);
    }
    static TArray<FString> Archived(const FString& Path)
    {
        TArray<FString> Names;
        IFileManager::Get().FindFiles(Names,*(Folder(Path)/TEXT("*.rev")),true,false);
        Names.RemoveAll([](const FString& Name)
        {
            // Only prune files written by Archive. Never touch user-added files.
            FGuid Guid;
            return Name.Len()!=56 || !Name.Left(19).IsNumeric() || Name[19]!='-' ||
                !FGuid::ParseExact(Name.Mid(20,32),EGuidFormats::Digits,Guid);
        });
        Names.Sort([](const FString& A,const FString& B){return A>B;});
        return Names;
    }
    bool Archive(const FString& Path)
    {
        auto& Files=IFileManager::Get();
        const FString Dir=Folder(Path);
        if (!Files.DirectoryExists(*Dir) && !Files.MakeDirectory(*Dir,true))return false;
        const FString Name=FString::Printf(TEXT("%019lld-%s.rev"),static_cast<long long>(FDateTime::UtcNow().GetTicks()),*FGuid::NewGuid().ToString(EGuidFormats::Digits));
        const FString Dest=Dir/Name;
        return Files.Copy(*Dest,*Path,false,false)==COPY_OK;
    }
    void Prune(const FString& Path)
    {
        const auto Names=Archived(Path);
        for(int32 I=20;I<Names.Num();++I) IFileManager::Get().Delete(*(Folder(Path)/Names[I]));
    }
    static FString Signature(const FDoc& Doc)
    {
        if(!Doc)return FString();
        FString Text;
        FJsonSerializer::Serialize(Doc.ToSharedRef(),TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
        return LexToString(FCrc::StrCrc32(*Text));
    }
    static void Describe(const FDoc& Doc,const TSharedRef<FJsonObject>& Out)
    {
        FRows Items;
        for(const auto& Obj:Members(Doc,TEXT("objects")))
        {
            auto Row=MakeShared<FJsonObject>();
            Row->SetStringField(TEXT("id"),Field(Obj,TEXT("id")));
            Row->SetStringField(TEXT("name"),Field(Child(Obj,TEXT("properties")),TEXT("displayName")));
            Row->SetStringField(TEXT("kind"),FPaths::GetExtension(Field(Obj,TEXT("class"))));
            Row->SetStringField(TEXT("move"),Signature(Child(Obj,TEXT("transform"))));
            Row->SetStringField(TEXT("settings"),Signature(Child(Obj,TEXT("properties")))+TEXT("-")+LexToString(FCrc::StrCrc32(*Field(Obj,TEXT("customState")))));
            Items.Add(MakeShared<FJsonValueObject>(Row));
        }
        Out->SetArrayField(TEXT("objects"),Items);
        Out->SetStringField(TEXT("title"),Field(Child(Doc,TEXT("project")),TEXT("name")));
        auto Sections=MakeShared<FJsonObject>();
        for(const TCHAR* Key:{TEXT("settings"),TEXT("timeline"),TEXT("lighting"),TEXT("houseLights")})
            Sections->SetStringField(Key,Signature(Child(Doc,Key)));
        Sections->SetStringField(TEXT("builder"),LexToString(FCrc::StrCrc32(*Field(Doc,TEXT("eventSetup")))));
        const auto Plan=Child(Read(Field(Doc,TEXT("showPlan"))),TEXT("state"));
        for(const TCHAR* Key:{TEXT("cable"),TEXT("truck"),TEXT("inventory"),TEXT("power"),TEXT("crew"),TEXT("floor"),TEXT("rigging"),TEXT("engineering"),TEXT("coverage"),TEXT("pa"),TEXT("analysis")})
            Sections->SetStringField(Key,Signature(Child(Plan,Key)));
        Out->SetObjectField(TEXT("sections"),Sections);
        Out->SetNumberField(TEXT("cues"),Members(Child(Doc,TEXT("timeline")),TEXT("cues")).Num());
    }
    bool Request(const FString& Dir,const FDoc& Input,const TSharedRef<FJsonObject>& Out,int32& Code)
    {
        Code=400;
        auto& Files=IFileManager::Get();
        const FString Action=Field(Input,TEXT("action")),Name=Field(Input,TEXT("name"));
        TArray<FString> Names,Dirs;
        Files.FindFiles(Names,*(Dir/TEXT("*.tsav")),true,false);
        Files.FindFiles(Dirs,*(Dir/TEXT("Revisions/*.tsav")),false,true);
        for(const auto& D:Dirs) Names.AddUnique(D);
        Names.Sort();
        if(Action==TEXT("projects"))
        {
            FRows Results;
            for(const auto& N:Names) Results.Add(MakeShared<FJsonValueString>(N));
            Out->SetArrayField(TEXT("names"),Results);
            return true;
        }
        if (Name.IsEmpty() || FPaths::GetCleanFilename(Name)!=Name || !Names.Contains(Name))return false;
        const FString Path=Dir/Name, IdValue=Field(Input,TEXT("id"));
        FRows Results;
        FString Selected;
        auto Add=[&](const FString& Key,const FString& File)
        {
            if(!Files.FileExists(*File))return;
            auto V=MakeShared<FJsonObject>();
            V->SetStringField(TEXT("id"),Key);
            V->SetStringField(TEXT("saved"),Files.GetTimeStamp(*File).ToIso8601());
            V->SetNumberField(TEXT("bytes"),Files.FileSize(*File));
            Results.Add(MakeShared<FJsonValueObject>(V));
            if(Key==IdValue)Selected=File;
        };
        Add(TEXT("current"),Path);
        const auto NamesInFolder=Archived(Path);
        for(const auto& Key:NamesInFolder)Add(Key,Folder(Path)/Key);
        if(NamesInFolder.IsEmpty())Add(TEXT("backup"),Path+TEXT(".bak"));
        if(Action==TEXT("list")){Out->SetArrayField(TEXT("versions"),Results);return true;}
        if(Selected.IsEmpty())return false;
        Code=422;
        if(Action==TEXT("restore"))
        {
            // Never overwrite the project open in another window. The existing
            // project loader applies all normal validation when opening a copy.
            const FString Copy=FPaths::GetBaseFilename(Name).Left(64)+TEXT(" - restored ")+FGuid::NewGuid().ToString().Left(8)+TEXT(".tsav");
            Code=500;
            if(Files.Copy(*(Dir/Copy),*Selected,false,false)!=COPY_OK)return false;
            Out->SetStringField(TEXT("file"),Copy);
            return true;
        }
        if(Action!=TEXT("read") || Files.FileSize(*Selected)>256*1024*1024)return false;
        FString Text;
        if(!FFileHelper::LoadFileToString(Text,*Selected))return false;
        const auto Doc=Read(Text);
        if(!Child(Doc,TEXT("project")) || !Doc->HasTypedField<EJson::Array>(TEXT("objects")))return false;
        Describe(Doc,Out);
        return true;
    }

    // Read references from the selected save only. Never open a stream or
    // arm outputs while reviewing a design. Current file checks are local.
    void Preflight(const FDoc& Root,const TSharedRef<FJsonObject>& Out)
    {
        auto Checks=MakeShared<FJsonObject>();
        // Compact revision signatures let linked bookings invalidate work
        // without storing the show file or path to imported media in Operations.
        auto Revisions=MakeShared<FJsonObject>();
        for (const TCHAR* Key:{TEXT("settings"),TEXT("timeline"),TEXT("lighting"),TEXT("houseLights")})
            Revisions->SetStringField(Key,Signature(Child(Root,Key)));
        Revisions->SetStringField(TEXT("builder"),LexToString(FCrc::StrCrc32(*Field(Root,TEXT("eventSetup")))));
        Out->SetObjectField(TEXT("revisions"),Revisions);
        FRows Patch,Media,Verify;
        auto Warn=[](FRows& Rows,const FString& Message){if(Rows.Num()<300)Rows.Add(MakeShared<FJsonValueString>(Message));};
        TSet<int64> Used;
        TSet<FString> Cameras,Inputs,Switchers;
        TArray<FDoc> Sources,Displays;
        int32 LightCount=0;
        for(const auto& Obj:Members(Root,TEXT("objects")))
        {
            const FString Kind=FPaths::GetExtension(Field(Obj,TEXT("class"))), Title=Field(Child(Obj,TEXT("properties")),TEXT("displayName"));
            if(Kind==TEXT("TSAVDMXFixture"))
            {
                ++LightCount;
                const auto Fixture=Read(Field(Obj,TEXT("customState")));
                const int32 U=Number(Fixture,TEXT("universe")), A=Number(Fixture,TEXT("address"));
                const int32 Size=Number(Read(Field(Fixture,TEXT("mode"))),TEXT("channelSpan"));
                if(U<1||A<1||Size<1||Size>512||A>513-Size) Warn(Patch,Title+TEXT(" needs a valid universe, address and mode."));
                else
                {
                    bool Clash=false;
                    for(int32 N=A;N<A+Size;++N)
                    {
                        const int64 Slot=int64(U)*512+N;
                        Clash|=Used.Contains(Slot);
                        Used.Add(Slot);
                    }
                    if(Clash) Warn(Patch,FString::Printf(TEXT("%s overlaps another DMX patch in universe %d."),*Title,U));
                }
            }
            else if(Kind==TEXT("TSAVCameraActor"))Cameras.Add(Id(Read(Field(Obj,TEXT("customState"))),TEXT("cameraId")));
            else if(Kind==TEXT("TSAVVideoSwitcher"))
            {
                const auto Switcher=Read(Field(Obj,TEXT("customState")));
                const FString Sid=Id(Switcher,TEXT("switcherId"));
                Switchers.Add(Sid);
                for(const auto& Entry:Members(Switcher,TEXT("inputs")))
                {
                    Inputs.Add(Sid+TEXT("/")+Id(Entry,TEXT("id")));
                    Sources.Add(Entry);
                }
            }
            else if(Kind==TEXT("TSAVLEDWall") || Kind==TEXT("TSAVProjectionScreen"))
                Displays.Add(Read(Field(Read(Field(Obj,TEXT("customState"))),TEXT("surface"))));
        }
        for(const auto& Source:Sources)
        {
            const auto Label=Field(Source,TEXT("label"));
            const int32 Kind=Number(Source,TEXT("kind"));
            if(Kind==2)
            {
                if(!Cameras.Contains(Id(Source,TEXT("providerId"))))Warn(Media,Label+TEXT(" has no linked camera."));
            }
            else if(Kind==1)
            {
                if(Field(Source,TEXT("streamUrl")).IsEmpty())Warn(Media,Label+TEXT(" has no stream address."));
                else Warn(Verify,TEXT("Confirm live signal for ")+Label);
            }
            else if(Field(Source,TEXT("mediaSource")).IsEmpty() && Field(Source,TEXT("streamUrl")).IsEmpty())Warn(Media,Label+TEXT(" has no assigned source."));
        }
        for(const auto& Display:Displays)
        {
            bool Routed=false;
            if(Display && Display->TryGetBoolField(TEXT("useSwitcher"),Routed) && Routed && !Switchers.Contains(Id(Display,TEXT("switcherId"))))
                Warn(Media,TEXT("A display references a missing switcher."));
        }
        const auto Timeline=Child(Root,TEXT("timeline"));
        for(const auto& Cue:Members(Timeline,TEXT("cues")))
        {
            const FString Type=Field(Cue,TEXT("type")), Label=Field(Cue,TEXT("name"));
            if(Type==TEXT("Audio"))
            {
                const FString File=Field(Cue,TEXT("path"));
                if(File.StartsWith(TEXT("//"))||File.StartsWith(TEXT("\\\\"))) Warn(Verify,TEXT("Check network audio for ")+Label);
                else if(File.IsEmpty() || !IFileManager::Get().FileExists(*File))Warn(Media,TEXT("Audio file missing for ")+Label);
            }
            if(Type==TEXT("Video") && !Inputs.Contains(Id(Cue,TEXT("switcherId"))+TEXT("/")+Id(Cue,TEXT("inputId"))))
                Warn(Media,TEXT("Switcher input missing for ")+Label);
        }
        for(const auto& Track:Members(Timeline,TEXT("cameraTracks")))
            if(!Cameras.Contains(Id(Track,TEXT("iD"))))Warn(Media,TEXT("Camera missing for ")+Field(Track,TEXT("name")));
        Checks->SetArrayField(TEXT("patch"),Patch);
        Checks->SetArrayField(TEXT("media"),Media);
        Checks->SetArrayField(TEXT("verify"),Verify);
        Checks->SetNumberField(TEXT("lights"),LightCount);
        Checks->SetNumberField(TEXT("inputs"),Sources.Num());
        Out->SetObjectField(TEXT("checks"),Checks);
    }
}
