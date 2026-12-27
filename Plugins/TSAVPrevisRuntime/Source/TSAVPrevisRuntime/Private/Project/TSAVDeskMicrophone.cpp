// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVPlanningSubsystem.h"
#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Misc/MessageDialog.h"
#include "SWebBrowser.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
THIRD_PARTY_INCLUDES_START
#include "Windows/AllowWindowsPlatformTypes.h"
#include <mmsystem.h>
#include "Windows/HideWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_END
#endif

// Embedded browsers can deny getUserMedia without presenting a prompt.
// In that case ask in the native app. A requested input must match the
// current OS device list. All WinMM operations run on the game thread.
struct FTSAVDeskMicrophone
{
    FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    double Deadline = 0;
    int32 Press = 0;
#if PLATFORM_WINDOWS
    static constexpr int32 Count = 12;
    HWAVEIN Input = nullptr;
    WAVEHDR Buffers[Count]{};
    int16 Samples[Count][320]{};
    int32 Next = 0;
    ~FTSAVDeskMicrophone()
    {
        if(!Input)return;
        waveInReset(Input);
        for(auto& Buffer:Buffers)
            if(Buffer.dwFlags & WHDR_PREPARED)waveInUnprepareHeader(Input,&Buffer,sizeof(Buffer));
        waveInClose(Input);
    }
    bool Prepare(UINT DeviceIndex)
    {
        WAVEFORMATEX Format{WAVE_FORMAT_PCM,1,16000,32000,2,16,0};
        if(waveInOpen(&Input,DeviceIndex,&Format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR)return false;
        for(int32 I=0;I<Count;I++)
        {
            auto& Buffer=Buffers[I];
            Buffer.lpData=reinterpret_cast<LPSTR>(Samples[I]);
            Buffer.dwBufferLength=sizeof(Samples[I]);
            if(waveInPrepareHeader(Input,&Buffer,sizeof(Buffer))!=MMSYSERR_NOERROR)return false;
        }
        return true;
    }
    bool SetPress(int32 Value)
    {
        if(Press==Value)return true;
        if(waveInReset(Input)!=MMSYSERR_NOERROR)return false;
        Press=Value;
        Next=0;
        if(!Press)return true;
        for(auto& Buffer:Buffers)
            if(waveInAddBuffer(Input,&Buffer,sizeof(Buffer))!=MMSYSERR_NOERROR)return false;
        return waveInStart(Input)==MMSYSERR_NOERROR;
    }
    bool Pump(SWebBrowser& View)
    {
        if(!Press)return true;
        FString Payload;
        for(int32 N=0;N<Count;N++)
        {
            auto& Buffer=Buffers[Next];
            if(!(Buffer.dwFlags & WHDR_DONE))break;
            if(Buffer.dwBytesRecorded==Buffer.dwBufferLength)
            {
                Payload+=TEXT("'")+FBase64::Encode(reinterpret_cast<const uint8*>(Buffer.lpData),Buffer.dwBytesRecorded)+TEXT("',");
            }
            if(waveInAddBuffer(Input,&Buffer,sizeof(Buffer))!=MMSYSERR_NOERROR)return false;
            Next=(Next+1)%Count;
        }
        if(!Payload.IsEmpty())
            View.ExecuteJavascript(FString::Printf(TEXT("window.TSAVNativeMic?.receive('%s',%d,[%s])"),*Id,Press,*Payload));
        return true;
    }
#endif
};

bool UTSAVPlanningSubsystem::ControlDeskMicrophone(const TSharedPtr<FJsonObject>& Request,TSharedRef<FJsonObject> Out)
{
#if PLATFORM_WINDOWS
    FString Action, Id;
    const auto Window=ScheduleWindow.Pin();
    if(!Request || !Request->TryGetStringField(TEXT("action"),Action) || !Window || !ScheduleView.IsValid())return false;
    if(Action==TEXT("devices"))
    {
        if(!Window->IsVisible())return false;
        TArray<TSharedPtr<FJsonValue>> Devices;
        const UINT Count=waveInGetNumDevs();
        for(UINT Index=0;Index<Count;++Index)
        {
            WAVEINCAPSW Caps{};
            if(waveInGetDevCapsW(Index,&Caps,sizeof(Caps))!=MMSYSERR_NOERROR)continue;
            auto Item=MakeShared<FJsonObject>();
            Item->SetNumberField(TEXT("index"),Index);
            Item->SetStringField(TEXT("label"),FString(Caps.szPname));
            Devices.Add(MakeShared<FJsonValueObject>(Item));
        }
        Out->SetArrayField(TEXT("devices"),Devices);
        return true;
    }
    if(Action==TEXT("open"))
    {
        if(!Window->IsVisible() || FApp::IsUnattended() || DeskMicrophone)return false;
        UINT Index=WAVE_MAPPER;
        FString Label=TEXT("the default Windows microphone");
        if(Request->HasField(TEXT("index")))
        {
            int32 Choice;
            WAVEINCAPSW Caps{};
            if(!Request->TryGetNumberField(TEXT("index"),Choice) || Choice<0 || UINT(Choice)>=waveInGetNumDevs() ||
               waveInGetDevCapsW(UINT(Choice),&Caps,sizeof(Caps))!=MMSYSERR_NOERROR ||
               !Request->TryGetStringField(TEXT("label"),Label) || Label!=FString(Caps.szPname))return false;
            Index=UINT(Choice);
        }
        const FText Prompt=FText::Format(NSLOCTEXT("TSAV","AllowCrewMic",
            "Allow Crew channels to use {0}? Check who can hear you before speaking. Whisper mode sends your voice to one person. Group calls use your Talk selections. A live mic can stay on when you collapse the crew panel."),FText::FromString(Label));
        if(FMessageDialog::Open(EAppMsgType::YesNo,Prompt)!=EAppReturnType::Yes)return false;
        auto Device=MakeShared<FTSAVDeskMicrophone>();
        if(!Device->Prepare(Index))return false;
        DeskMicrophone=Device;
        Out->SetStringField(TEXT("id"),Device->Id);
    }
    else
    {
        if(!DeskMicrophone || !Request->TryGetStringField(TEXT("id"),Id) || Id!=DeskMicrophone->Id)return false;
        if(Action==TEXT("close")){DeskMicrophone.Reset();return true;}
        int32 Press=0;
        if(Action!=TEXT("state") || !Request->TryGetNumberField(TEXT("press"),Press) || Press<0)return false;
        if(!DeskMicrophone->SetPress(Press)){DeskMicrophone.Reset();return false;}
    }
    DeskMicrophone->Deadline=FPlatformTime::Seconds()+6;
    return true;
#else
    return false;
#endif
}

void UTSAVPlanningSubsystem::PumpDeskMicrophone()
{
#if PLATFORM_WINDOWS
    const auto View=ScheduleView.Pin();
    const auto Window=ScheduleWindow.Pin();
    if(!View || !Window || !Window->IsVisible() || FPlatformTime::Seconds()>DeskMicrophone->Deadline ||
        !DeskMicrophone->Pump(*View))DeskMicrophone.Reset();
#endif
}
