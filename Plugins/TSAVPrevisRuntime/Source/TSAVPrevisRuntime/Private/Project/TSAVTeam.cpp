// Copyright TSAV. All Rights Reserved.
#include "TSAVTeam.h"
#include "Async/Async.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonSerializer.h"
#include "Widgets/SWindow.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace TSAVTeam
{
#if PLATFORM_WINDOWS
    using FDoc=TSharedPtr<FJsonObject>;
    struct FResult
    {
        int32 Status=503;
        FDoc Data;
    };
    static FDoc Parse(const FString& Text)
    {
        FDoc Doc;
        return FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Doc)?Doc:nullptr;
    }
    static FString Field(const FDoc& Doc,const TCHAR* Key)
    {
        FString Text;
        if(Doc)Doc->TryGetStringField(Key,Text);
        return Text;
    }
    // The helper is not a server. Its only input is a private inherited pipe.
    // No mail credentials on disk, in the command line or in a team file.
    static FResult Send(const FString& Body)
    {
        if(Body.Len()>1000000)return {422,nullptr};
        void *Read=nullptr,*Write=nullptr;
        if(!FPlatformProcess::CreatePipe(Read,Write,true))return {};
        ON_SCOPE_EXIT { FPlatformProcess::ClosePipe(Read,Write); };
        const FString Tool=FPaths::ConvertRelativePathToFull(FPaths::RootDir()/TEXT("ShowPlanner/PlannerMail.exe"));
        FProcHandle Process=FPlatformProcess::CreateProc(*Tool,TEXT(""),false,true,true,nullptr,0,nullptr,nullptr,Read);
        if(!Process.IsValid())return {502,nullptr};
        ON_SCOPE_EXIT { FPlatformProcess::CloseProc(Process); };
        FPlatformProcess::ClosePipe(Read,nullptr);Read=nullptr;
        FTCHARToUTF8 Bytes(*Body);
        int32 Written=0;
        const bool Ok=FPlatformProcess::WritePipe(Write,(const uint8*)Bytes.Get(),Bytes.Length(),&Written);
        FPlatformProcess::ClosePipe(nullptr,Write);Write=nullptr;
        const double Until=FPlatformTime::Seconds()+60;
        while(FPlatformProcess::IsProcRunning(Process))
        {
            if(FPlatformTime::Seconds()>Until){FPlatformProcess::TerminateProc(Process);return {504,nullptr};}
            FPlatformProcess::Sleep(0.05f);
        }
        int32 Status=1;
        if(!Ok||Written!=Bytes.Length()||!FPlatformProcess::GetProcReturnCode(Process,&Status))return {502,nullptr};
        auto Result=MakeShared<FJsonObject>();
        Result->SetNumberField(TEXT("mailStatus"),Status);
        return {200,Result};
    }
    // A file server with SMB sharing semantics provides the cross-PC lock.
    // Keep the lock file in place. Closing the handle releases the lock even
    // after an application crash. Never replace data on an unexpected tag.
    static FResult Operation(const FString& File,const FString& Body)
    {
        auto Input=Parse(Body);
        const bool Draft=Field(Input,TEXT("action"))==TEXT("draft");
        const FString Action=Field(Input,Draft?TEXT("op"):TEXT("action"));
        if(!Draft&&Action==TEXT("mail"))return Send(Body);
        if(File.IsEmpty())return {400,nullptr};
        const bool Create=Action==TEXT("create"), Save=Action==TEXT("save");
        const bool Clear=Draft&&Action==TEXT("clear");
        if(!Create&&!Save&&!Clear&&Action!=TEXT("load")&&Action!=TEXT("poll"))return {400,nullptr};
        HANDLE Lock=INVALID_HANDLE_VALUE;
        for(int32 Retry=0;Retry<60;++Retry)
        {
            Lock=::CreateFileW(*(File+TEXT(".lock")),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(Lock!=INVALID_HANDLE_VALUE)break;
            if(::GetLastError()!=ERROR_SHARING_VIOLATION)return {};
            FPlatformProcess::Sleep(0.05f);
        }
        if(Lock==INVALID_HANDLE_VALUE)return {};
        ON_SCOPE_EXIT { ::CloseHandle(Lock); };
        auto Result=MakeShared<FJsonObject>();
        FString Tag;
        const int32 Limit=Draft?90000000:40000000;
        if(!Create)
        {
            HANDLE Source=::CreateFileW(*File,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(Source==INVALID_HANDLE_VALUE)
            {
                if(Draft&&Action==TEXT("load")&&::GetLastError()==ERROR_FILE_NOT_FOUND)return {200,Result};
                return {};
            }
            ON_SCOPE_EXIT { ::CloseHandle(Source); };
            LARGE_INTEGER Length{};
            if(!::GetFileSizeEx(Source,&Length)||Length.QuadPart<43||Length.QuadPart>Limit)return {422,nullptr};
            // A 32-character tag is always at the start of the envelope.
            const DWORD Size=(Clear||Save||Action==TEXT("poll"))?42u:DWORD(Length.QuadPart);
            TArray<ANSICHAR> Buffer;Buffer.SetNumUninitialized(Size+1);
            DWORD Count=0;
            if(!::ReadFile(Source,Buffer.GetData(),Size,&Count,nullptr)||Count!=Size)return {};
            Buffer[Size]=0;
            const FString Raw=UTF8_TO_TCHAR(Buffer.GetData());
            Tag=Raw.Mid(8,32);
            FGuid Guid;
            if(!Raw.StartsWith(TEXT("{\"tag\":\""))||!FGuid::ParseExact(Tag,EGuidFormats::Digits,Guid)||Raw.Mid(40,2)!=TEXT("\","))return {422,nullptr};
            if(Action==TEXT("load"))
            {
                const auto Old=Parse(Raw);
                const FDoc* Db=nullptr;
                if(!Old||!Old->TryGetObjectField(TEXT("db"),Db)||Field(Old,TEXT("format"))!=TEXT("epp-team-1"))return {422,nullptr};
                Result->SetObjectField(TEXT("db"),*Db);
            }
        }
        if(Clear)
        {
            if(Tag!=Field(Input,TEXT("tag")))return {409,nullptr};
            if(!::DeleteFileW(*File))return {};
            return {200,Result};
        }
        if(Create||Save)
        {
            if(Save&&Tag!=Field(Input,TEXT("tag")))return {409,nullptr};
            const FDoc* Db=nullptr;
            if(!Input->TryGetObjectField(TEXT("db"),Db))return {422,nullptr};
            if(Draft)
            {
                if((*Db)->Values.Num()!=2||Field(*Db,TEXT("iv")).Len()!=16||
                   Field(*Db,TEXT("encrypted")).Len()<24)return {422,nullptr};
            }
            else if(!(*Db)->HasTypedField<EJson::Array>(TEXT("stock"))||!(*Db)->HasTypedField<EJson::Array>(TEXT("shows")))return {422,nullptr};
            Tag=FGuid::NewGuid().ToString(EGuidFormats::Digits);
            FString Data;
            if(!FJsonSerializer::Serialize((*Db).ToSharedRef(),TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Data)))return {422,nullptr};
            Data=TEXT("{\"tag\":\"")+Tag+TEXT("\",\"format\":\"epp-team-1\",\"db\":")+Data+TEXT("}");
            FTCHARToUTF8 Bytes(*Data);
            if(Bytes.Length()>Limit)return {422,nullptr};
            const FString Temp=File+TEXT(".")+Tag+TEXT(".tmp");
            HANDLE Dest=::CreateFileW(*Temp,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(Dest==INVALID_HANDLE_VALUE)return {};
            DWORD Count=0;
            const bool Ok=::WriteFile(Dest,Bytes.Get(),Bytes.Length(),&Count,nullptr)&&Count==DWORD(Bytes.Length())&&::FlushFileBuffers(Dest);
            ::CloseHandle(Dest);
            ON_SCOPE_EXIT { ::DeleteFileW(*Temp); };
            if(!Ok)return {};
            if(Save&&!Draft&&!::CopyFileW(*File,*(File+TEXT(".bak")),false))return {};
            if(!::MoveFileExW(*Temp,*File,MOVEFILE_WRITE_THROUGH|(Save?MOVEFILE_REPLACE_EXISTING:0)))return {Create?409:503,nullptr};
        }
        Result->SetStringField(TEXT("tag"),Tag);
        return {200,Result};
    }
#endif
    bool Handle(const TSharedPtr<SWindow>& Window,const FString& Body,const TSharedRef<FJsonObject>& Out,int32& Code,bool Reviewing)
    {
        Code=400;
#if PLATFORM_WINDOWS
        // Selection and job IDs are private to this local, authenticated view.
        static TMap<FString,FString> Files;
        static TMap<FString,TFuture<FResult>> Jobs;
        const auto Input=Parse(Body);
        const FString Action=Field(Input,TEXT("action")),Id=Field(Input,TEXT("id"));
        if(!Input)return false;
        if(Action==TEXT("result"))
        {
            auto* Job=Jobs.Find(Id);
            if(!Job)return false;
            if(!Job->IsReady()){Out->SetBoolField(TEXT("pending"),true);return true;}
            const auto Result=Job->Get();
            Jobs.Remove(Id);
            if(Result.Status!=200){Code=Result.Status;return false;}
            Out->SetObjectField(TEXT("value"),Result.Data);
            return true;
        }
        const FString Key=FGuid::NewGuid().ToString(EGuidFormats::Digits);
        if(Action==TEXT("choose")||Action==TEXT("new"))
        {
            FString Selected;
            if(Reviewing)
            {
                Selected=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ScheduleQA/Team.planner-team"));
                FPaths::MakePlatformFilename(Selected);
            }
            else
            {
                if(!Window||!Window->GetNativeWindow())return false;
                WCHAR Name[4096]={};
                OPENFILENAMEW Pick={};
                Pick.lStructSize=sizeof(Pick);
                Pick.hwndOwner=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
                Pick.lpstrFile=Name;Pick.nMaxFile=UE_ARRAY_COUNT(Name);
                Pick.lpstrFilter=L"Planner team workspace\0*.planner-team\0";
                Pick.lpstrDefExt=L"planner-team";
                Pick.lpstrTitle=Action==TEXT("new")?L"Create a new team workspace on a shared drive":L"Join a team workspace";
                Pick.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
                if(Action==TEXT("new")){if(!::GetSaveFileNameW(&Pick))return true;}
                else {Pick.Flags|=OFN_FILEMUSTEXIST;if(!::GetOpenFileNameW(&Pick))return true;}
                Selected=Name;
            }
            if(!Selected.EndsWith(TEXT(".planner-team"))||Selected.Mid(2).Contains(TEXT(":")))return false;
            Files.Add(Key,Selected);
            Out->SetStringField(TEXT("id"),Key);
            Out->SetStringField(TEXT("path"),Selected);
            return true;
        }
        if(Action==TEXT("close")){Files.Remove(Id);return true;}
        // The authenticated desk submits encrypted offline snapshots only.
        // A fixed path and an opaque slot keep these separate from team files.
        const bool Draft=Action==TEXT("draft");
        FString DraftPath;
        if(Draft)
        {
            FGuid Slot;
            if(!FGuid::ParseExact(Id,EGuidFormats::Digits,Slot))return false;
            const FString Folder=FPaths::Combine(FPlatformProcess::UserSettingsDir(),TEXT("EventProductionPlanner"),TEXT("Offline"));
            if(!IFileManager::Get().MakeDirectory(*Folder,true))return false;
            DraftPath=Folder/(Slot.ToString(EGuidFormats::Digits)+TEXT(".draft"));
            FPaths::MakePlatformFilename(DraftPath);
        }
        if(!Draft&&Action!=TEXT("mail")&&!Files.Contains(Id))return false;
        if(Jobs.Num()>=24)
        {
            for(auto It=Jobs.CreateIterator();It;++It)if(It.Value().IsReady())It.RemoveCurrent();
            if(Jobs.Num()>=24){Code=503;return false;}
        }
        const FString File=Draft?DraftPath:Files.FindRef(Id);
        Jobs.Add(Key,Async(EAsyncExecution::ThreadPool,[File,Body](){return Operation(File,Body);}));
        Out->SetStringField(TEXT("job"),Key);
        return true;
#else
        return false;
#endif
    }
}
