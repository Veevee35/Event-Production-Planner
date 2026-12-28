// Copyright TSAV. All Rights Reserved.
#include "TSAVCrewHost.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "IPAddress.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonSerializer.h"
#include "SocketSubsystem.h"

namespace TSAVCrewHost
{
    static bool Private(const FString& Value)
    {
        FIPv4Address IP;
        return FIPv4Address::Parse(Value,IP) && IP.ToString()==Value &&
            (IP.A==10 || (IP.A==172 && IP.B>=16 && IP.B<=31) || (IP.A==192 && IP.B==168));
    }

    static TArray<FString> Addresses()
    {
        TArray<FString> List{TEXT("127.0.0.1")};
        TArray<TSharedPtr<FInternetAddr>> Adapters;
        auto* Sockets=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
        if(Sockets && Sockets->GetLocalAdapterAddresses(Adapters))
        {
            for(const auto& Address:Adapters)
            {
                if(!Address)continue;
                const FString IP=Address->ToString(false);
                if(Private(IP))List.AddUnique(IP);
            }
        }
        return List;
    }

    static bool LocalOrigin(const FString& Value)
    {
        const FString Prefix=TEXT("http://127.0.0.1:");
        if(!Value.StartsWith(Prefix))return false;
        const FString Port=Value.Mid(Prefix.Len());
        if(Port.IsEmpty() || Port.Len()>5)return false;
        for(const TCHAR C:Port)if(C<'0' || C>'9')return false;
        const int32 N=FCString::Atoi(*Port);
        return N>0 && N<=65535;
    }
}

void FTSAVCrewHost::Clear()
{
    Origin.Reset();
    Key.Empty();
    Phone.Reset();
    Cert.Reset();
}

void FTSAVCrewHost::Start(const FString& Address)
{
#if PLATFORM_WINDOWS
    Error.Reset();
    bStopping=false;
    Bind=Address;
    const FString Tool=FPaths::ConvertRelativePathToFull(FPaths::RootDir()/TEXT("ShowServer/PlannerCrew.exe"));
    const FString Local=FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
    if(Local.IsEmpty() || !FPaths::FileExists(Tool))
    {
        Error=TEXT("The local Crew helper is missing. Repair the Windows package.");
        return;
    }
    const FString Folder=Local/TEXT("TenthSon/Crew");
    if(!IFileManager::Get().MakeDirectory(*Folder,true))
    {
        Error=TEXT("Unable to create a local Crew session.");
        return;
    }
    const FString Ticket=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    Base=Folder/Ticket;
    const FTCHARToUTF8 Bytes(*Booking);
    const auto Room=FMD5::HashBytes(reinterpret_cast<const uint8*>(Bytes.Get()),Bytes.Length());
    const FString Args=FString::Printf(TEXT("--parent %u --bind %s --ticket %s --room %s"),
        FPlatformProcess::GetCurrentProcessId(),*Bind,*Ticket,*Room);
    Process=FPlatformProcess::CreateProc(*Tool,*Args,false,true,true,nullptr,0,*FPaths::GetPath(Tool),nullptr);
    Started=FPlatformTime::Seconds();
    if(!Process.IsValid())Error=TEXT("Unable to start the local Crew helper.");
#else
    Error=TEXT("Start the Crew helper from Windows.");
#endif
}

void FTSAVCrewHost::Stop()
{
    Clear();
    if(!Process.IsValid() || bStopping)return;
    bStopping=true;
    if(!Base.IsEmpty() && FPlatformProcess::IsProcRunning(Process))
    {
        if(!FFileHelper::SaveStringToFile(TEXT("stop"),*(Base+TEXT(".stop")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
        {
            Error=TEXT("Could not signal Crew to stop. Close this application to end the session.");
            bStopping=false;
        }
    }
}

FTSAVCrewHost::~FTSAVCrewHost()
{
    Stop();
    if(Process.IsValid())FPlatformProcess::CloseProc(Process);
    if(!Base.IsEmpty())IFileManager::Get().Delete(*(Base+TEXT(".json")),false);
}

void FTSAVCrewHost::Poll()
{
    if(!Process.IsValid())return;
    const FString Reply=Base+TEXT(".json");
    const bool Running=FPlatformProcess::IsProcRunning(Process);
    if(!bStopping && Key.IsEmpty() && Error.IsEmpty() && FPaths::FileExists(Reply))
    {
        FString Body;
        TSharedPtr<FJsonObject> Data;
        if(IFileManager::Get().FileSize(*Reply)<=32768 && FFileHelper::LoadFileToString(Body,*Reply) &&
           FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body),Data) && Data)
        {
            Data->TryGetStringField(TEXT("error"),Error);
            Data->TryGetStringField(TEXT("origin"),Origin);
            Data->TryGetStringField(TEXT("phone"),Phone);
            Data->TryGetStringField(TEXT("key"),Key);
            Data->TryGetStringField(TEXT("cert"),Cert);
            const FString Expected=Bind==TEXT("127.0.0.1")?TEXT("http://127.0.0.1:8793"):
                FString::Printf(TEXT("https://%s:8793"),*Bind);
            if(Error.IsEmpty() && (!TSAVCrewHost::LocalOrigin(Origin) || Phone!=Expected || Key.IsEmpty()))
                Error=TEXT("The Crew helper returned unexpected connection details.");
        }
        else Error=TEXT("The Crew helper returned an unreadable response.");
        if(!IFileManager::Get().Delete(*Reply,false))
            Error=TEXT("Could not clear the Crew startup ticket.");
        if(!Error.IsEmpty())Stop();
    }
    if(!Running)
    {
        if(!bStopping && Error.IsEmpty())Error=TEXT("The Crew helper exited. Check the network and start it again.");
        FPlatformProcess::CloseProc(Process);
        Process=FProcHandle();
        IFileManager::Get().Delete(*Reply,false);
        IFileManager::Get().Delete(*(Base+TEXT(".stop")),false);
        Base.Reset();
        Clear();
        bStopping=false;
    }
    else if(!bStopping && Key.IsEmpty() && FPlatformTime::Seconds()-Started>90.)
    {
        Error=TEXT("Crew startup timed out. Check the selected network interface.");
        Stop();
    }
}

bool FTSAVCrewHost::Handle(TSharedPtr<FTSAVCrewHost>& Slot,const TSharedPtr<FJsonObject>& Request,
                           const TSharedRef<FJsonObject>& Out,int32& Code)
{
    FString Op,Address,BookingId;
    if(!Request || !Request->TryGetStringField(TEXT("op"),Op) ||
       (Op!=TEXT("start") && Op!=TEXT("status") && Op!=TEXT("stop"))){Code=400;return false;}
    const auto List=TSAVCrewHost::Addresses();
    TArray<TSharedPtr<FJsonValue>> Rows;
    for(const FString& IP:List)Rows.Add(MakeShared<FJsonValueString>(IP));
    Out->SetArrayField(TEXT("addresses"),Rows);
    if(Slot)Slot->Poll();
    if(Op==TEXT("stop") && Slot)
    {
        Slot->Error.Reset();
        Slot->Stop();
    }
    if(Op==TEXT("start"))
    {
        if(!Request->TryGetStringField(TEXT("booking"),BookingId) || BookingId.TrimStartAndEnd().IsEmpty() ||
            BookingId.Len()>512 || FCString::Strlen(*BookingId)!=BookingId.Len()){Code=400;return false;}
        if(!Request->TryGetStringField(TEXT("bind"),Address) || !List.Contains(Address))
        {
            Out->SetStringField(TEXT("state"),TEXT("error"));
            Out->SetStringField(TEXT("error"),TEXT("Select a local address from the current list."));
            return true;
        }
        if(!Slot || !Slot->Process.IsValid())
        {
            Slot=MakeShared<FTSAVCrewHost>();
            Slot->Booking=BookingId;
            Slot->Start(Address);
        }
        else if(Slot->Bind!=Address || Slot->Booking!=BookingId || Slot->bStopping)
        {
            Out->SetStringField(TEXT("state"),TEXT("error"));
            Out->SetStringField(TEXT("error"),TEXT("Wait for the previous Crew host to exit before starting another."));
            return true;
        }
    }
    if(Slot)Out->SetStringField(TEXT("bind"),Slot->Bind);
    if(Slot)Out->SetStringField(TEXT("booking"),Slot->Booking);
    if(Slot && !Slot->Error.IsEmpty())
    {
        Out->SetStringField(TEXT("state"),TEXT("error"));
        Out->SetStringField(TEXT("error"),Slot->Error);
    }
    else if(!Slot || Slot->bStopping || !Slot->Process.IsValid())
        Out->SetStringField(TEXT("state"),TEXT("stopped"));
    else if(Slot->Key.IsEmpty())
        Out->SetStringField(TEXT("state"),TEXT("starting"));
    else
    {
        Out->SetStringField(TEXT("state"),TEXT("running"));
        Out->SetStringField(TEXT("origin"),Slot->Origin);
        Out->SetStringField(TEXT("key"),Slot->Key);
        Out->SetStringField(TEXT("phone"),Slot->Phone);
        Out->SetStringField(TEXT("cert"),Slot->Cert);
    }
    return true;
}
