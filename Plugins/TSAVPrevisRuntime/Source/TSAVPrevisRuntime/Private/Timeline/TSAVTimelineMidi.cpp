// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimelineMidi.h"

#if PLATFORM_WINDOWS
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"
#include "Windows/WindowsHWrapper.h"
THIRD_PARTY_INCLUDES_START
#include "Windows/AllowWindowsPlatformTypes.h"
#include <mmsystem.h>
#include "Windows/HideWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_END
#endif

namespace TSAVTimelineMidiPrivate
{
	static bool ShortMessage(uint8 Status,uint8 A,uint8 B)
	{
		if (Status==0xfa || Status==0xfb || Status==0xfc) return true;
		const uint8 Kind=Status&0xf0;
		return A<128 && (Kind==0xc0 || (B<128 && (Kind==0x80 || Kind==0x90 || Kind==0xb0)));
	}

	// MIDI Time Code runs at 24, 25, 29.97 drop or 30 frames per second.
	// Full-frame messages locate directly. A complete set of quarter frames
	// describes the position two frames before the end of that set.
	static double Seconds(int32 HourCode,int32 Minutes,int32 SecondsPart,int32 Frame,int32 Advance)
	{
		const int32 Hour=HourCode&31, Rate=(HourCode>>5)&3;
		const int32 Fps=Rate==0 ? 24 : Rate==1 ? 25 : 30;
		if (HourCode>127 || Hour>=24 || Minutes>=60 || SecondsPart>=60 || Frame>=Fps) return -1;
		const int32 TotalMinutes=Hour*60+Minutes;
		const int32 Frames=(TotalMinutes*60+SecondsPart)*Fps+Frame+Advance;
		if (Rate==2)
		{
			if (Minutes%10!=0 && SecondsPart==0 && Frame<2) return -1;
			const int32 Dropped=2*(TotalMinutes-TotalMinutes/10);
			constexpr int32 Day=24*60*60*30-2*(1440-144);
			return ((Frames-Dropped+Day)%Day)*(1001./30000.);
		}
		const int32 Day=24*60*60*Fps;
		return ((Frames+Day)%Day)/double(Fps);
	}

	struct FDecoder
	{
		uint8 Pieces[8]={};
		int32 Expected=INDEX_NONE, Direction=0;
		uint32 LastQuarterMs=0;

		bool Read(uint8 Status,uint8 A,uint8 B,FTSAVMidiMessage& Out,uint32 TimestampMs=0)
		{
			Out={Status,A,B,-1};
			if (Status!=0xf1)
			{
				if (!ShortMessage(Status,A,B)) return false;
				if ((Status&0xf0)==0x90 && !B) Out.Status=uint8(0x80|(Status&15));
				if ((Status&0xf0)==0xc0) Out.Data2=0;
				if (Status>=0xfa) { Out.Data1=Out.Data2=0; Expected=INDEX_NONE; }
				return true;
			}
			// A restarted transmitter must never complete a stale pre-stop timecode.
			if (TimestampMs-LastQuarterMs>350) Expected=INDEX_NONE;
			LastQuarterMs=TimestampMs;
			const int32 Piece=A>>4;
			if (Piece!=Expected)
			{
				Expected=INDEX_NONE;
				if (Piece!=0 && Piece!=7) return false;
				Direction=Piece==0 ? 1 : -1;
			}
			Pieces[Piece]=A&15;
			Expected=Piece+Direction;
			if (Expected>=0 && Expected<8) return false;
			Expected=INDEX_NONE;
			const auto Byte=[this](int32 I){ return Pieces[I]+(Pieces[I+1]<<4); };
			// Data1 retains the final piece, 7 for forward playback, 0 for reverse.
			Out.Timecode=Seconds(Byte(6),Byte(4),Byte(2),Byte(0),2*Direction);
			return Out.Timecode>=0;
		}

		bool Locate(const uint8* Bytes,uint32 Length,FTSAVMidiMessage& Out)
		{
			if (Length!=10 || Bytes[0]!=0xf0 || Bytes[1]!=0x7f || Bytes[2]>127 ||
				Bytes[3]!=1 || Bytes[4]!=1 || Bytes[5]>127 || Bytes[9]!=0xf7) return false;
			Expected=INDEX_NONE;
			Out={0xf0,0,0,Seconds(Bytes[5],Bytes[6],Bytes[7],Bytes[8],0)};
			return Out.Timecode>=0;
		}
	};

#if PLATFORM_WINDOWS
	struct FPort
	{
		FString Name;
		uint32 Id;
	};
	static TArray<FPort> Ports(bool bInput)
	{
		TArray<FPort> Result;
		const uint32 Count=bInput ? midiInGetNumDevs() : midiOutGetNumDevs();
		for (uint32 Id=0; Id<Count; ++Id)
		{
			MIDIINCAPSW InCaps={};
			MIDIOUTCAPSW OutCaps={};
			const auto Status=bInput ? midiInGetDevCapsW(Id,&InCaps,sizeof(InCaps)) : midiOutGetDevCapsW(Id,&OutCaps,sizeof(OutCaps));
			if (Status!=MMSYSERR_NOERROR) continue;
			const FString Base=bInput ? InCaps.szPname : OutCaps.szPname;
			FString Label=Base;
			int32 N=2;
			while (Result.ContainsByPredicate([&](const auto& P){return P.Name==Label;}))
				Label=FString::Printf(TEXT("%s [%d]"),*Base,N++);
			Result.Add(FPort{Label,Id});
		}
		return Result;
	}

	static FString Describe(MMRESULT Code,bool bInput)
	{
		WCHAR Reason[MAXERRORLENGTH]={};
		if (bInput) midiInGetErrorTextW(Code,Reason,MAXERRORLENGTH);
		else midiOutGetErrorTextW(Code,Reason,MAXERRORLENGTH);
		return FString::Printf(TEXT("MIDI %s (%u) %s"),bInput ? TEXT("input") : TEXT("output"),uint32(Code),Reason);
	}

	// Deregister under the same lock as Receive, before calling the driver to
	// stop it. A late callback cannot touch a freed (or reopened) input.
	struct FInput;
	static FCriticalSection CallbackMutex;
	static TMap<DWORD_PTR,FInput*> RegisteredInputs;
	static DWORD_PTR NextInputToken=0;

	struct FInput
	{
		HMIDIIN Handle=nullptr;
		FString Name;
		DWORD_PTR Token=0;
		FDecoder Decoder;
		MIDIHDR Headers[8]={};
		char Storage[8][256]={};
		uint32 Completed=0;
		FTSAVMidiMessage Events[1024];
		int32 Count=0;
		bool bOverflow=false, bClosed=false;

		// WinMM can invoke this from a driver thread. Never call back into the
		// driver, allocate, or touch a UObject here. Drain recycles SysEx buffers.
		static void CALLBACK Receive(HMIDIIN,uint32 Kind,DWORD_PTR Context,DWORD_PTR First,DWORD_PTR Timestamp)
		{
			FScopeLock Lock(&CallbackMutex);
			FInput* Target=RegisteredInputs.FindRef(Context);
			if (!Target) return;
			auto& Self=*Target;
			FTSAVMidiMessage Event;
			if (Kind==MIM_DATA || Kind==MIM_MOREDATA)
			{
				if (!Self.Decoder.Read(uint8(First),uint8(First>>8),uint8(First>>16),Event,uint32(Timestamp))) return;
			}
			else if (Kind==MIM_LONGDATA || Kind==MIM_LONGERROR)
			{
				const MIDIHDR* Header=reinterpret_cast<const MIDIHDR*>(First);
				if (!Header || Header->dwUser>=UE_ARRAY_COUNT(Self.Headers)) return;
				Self.Completed|=1u<<Header->dwUser;
				if (Kind==MIM_LONGERROR || !Self.Decoder.Locate(reinterpret_cast<const uint8*>(Header->lpData),Header->dwBytesRecorded,Event)) return;
			}
			else
			{
				if (Kind==MIM_CLOSE) Self.bClosed=true;
				if (Kind==MIM_ERROR) Self.Decoder.Expected=INDEX_NONE;
				return;
			}
			if (Self.Count<int32(UE_ARRAY_COUNT(Self.Events))) Self.Events[Self.Count++]=Event;
			else Self.bOverflow=true;
		}

		MMRESULT Start(uint32 Id)
		{
			{
				FScopeLock Lock(&CallbackMutex);
				Token=++NextInputToken;
				RegisteredInputs.Add(Token,this);
			}
			MMRESULT Result=midiInOpen(&Handle,Id,reinterpret_cast<DWORD_PTR>(&Receive),Token,CALLBACK_FUNCTION);
			if (Result!=MMSYSERR_NOERROR) { Handle=nullptr; return Result; }
			for (uint32 I=0; I<UE_ARRAY_COUNT(Headers); ++I)
			{
				auto& Header=Headers[I];
				Header.lpData=Storage[I]; Header.dwBufferLength=sizeof(Storage[I]); Header.dwUser=I;
				Result=midiInPrepareHeader(Handle,&Header,sizeof(Header));
				if (!Result) Result=midiInAddBuffer(Handle,&Header,sizeof(Header));
				if (Result) return Result;
			}
			return midiInStart(Handle);
		}
	};
#endif
}

struct FTSAVTimelineMidi::FImpl
{
#if PLATFORM_WINDOWS
	TUniquePtr<TSAVTimelineMidiPrivate::FInput> Input;
	HMIDIOUT Output=nullptr;
	FString OutputName;
	double NextCheck=0;
	bool Notes[16][128]={};
#endif
};

FTSAVTimelineMidi::FTSAVTimelineMidi() : Impl(MakeUnique<FImpl>()) {}
FTSAVTimelineMidi::~FTSAVTimelineMidi() { CloseInput(); CloseOutput(); }

TArray<FString> FTSAVTimelineMidi::Inputs()
{
	TArray<FString> Names;
#if PLATFORM_WINDOWS
	for (const auto& Port : TSAVTimelineMidiPrivate::Ports(true)) Names.Add(Port.Name);
#endif
	return Names;
}

TArray<FString> FTSAVTimelineMidi::Outputs()
{
	TArray<FString> Names;
#if PLATFORM_WINDOWS
	for (const auto& Port : TSAVTimelineMidiPrivate::Ports(false)) Names.Add(Port.Name);
#endif
	return Names;
}

bool FTSAVTimelineMidi::OpenInput(const FString& Name,FString& Error)
{
	CloseInput();
	Error.Reset(); Issue.Reset();
#if PLATFORM_WINDOWS
	for (const auto& Port : TSAVTimelineMidiPrivate::Ports(true))
	{
		if (Port.Name!=Name) continue;
		Impl->Input=MakeUnique<TSAVTimelineMidiPrivate::FInput>();
		Impl->Input->Name=Name;
		const MMRESULT Result=Impl->Input->Start(Port.Id);
		if (!Result) return true;
		CloseInput();
		Error=Issue=TSAVTimelineMidiPrivate::Describe(Result,true);
		return false;
	}
	Error=Issue=TEXT("MIDI input unavailable. Refresh the device list.");
#else
	Error=Issue=TEXT("MIDI input requires Windows.");
#endif
	return false;
}

bool FTSAVTimelineMidi::OpenOutput(const FString& Name,FString& Error)
{
	CloseOutput();
	Error.Reset(); Issue.Reset();
#if PLATFORM_WINDOWS
	for (const auto& Port : TSAVTimelineMidiPrivate::Ports(false))
	{
		if (Port.Name!=Name) continue;
		const MMRESULT Result=midiOutOpen(&Impl->Output,Port.Id,0,0,CALLBACK_NULL);
		if (!Result) { Impl->OutputName=Name; return true; }
		Impl->Output=nullptr;
		Error=Issue=TSAVTimelineMidiPrivate::Describe(Result,false);
		return false;
	}
	Error=Issue=TEXT("MIDI output unavailable. Refresh the device list.");
#else
	Error=Issue=TEXT("MIDI output requires Windows.");
#endif
	return false;
}

bool FTSAVTimelineMidi::IsInputOpen() const
{
#if PLATFORM_WINDOWS
	return Impl->Input.IsValid();
#else
	return false;
#endif
}

bool FTSAVTimelineMidi::IsOutputOpen() const
{
#if PLATFORM_WINDOWS
	return Impl->Output!=nullptr;
#else
	return false;
#endif
}

void FTSAVTimelineMidi::CloseInput()
{
#if PLATFORM_WINDOWS
	auto Input=MoveTemp(Impl->Input);
	if (!Input) return;
	{
		FScopeLock Lock(&TSAVTimelineMidiPrivate::CallbackMutex);
		TSAVTimelineMidiPrivate::RegisteredInputs.Remove(Input->Token);
	}
	if (!Input->Handle) return;
	midiInStop(Input->Handle);
	midiInReset(Input->Handle);
	for (auto& Header : Input->Headers)
		if (Header.dwFlags&MHDR_PREPARED) midiInUnprepareHeader(Input->Handle,&Header,sizeof(Header));
	const auto Result=midiInClose(Input->Handle);
	if (Result!=MMSYSERR_NOERROR && Result!=MMSYSERR_INVALHANDLE)
	{
		// A failed driver close can still own the SysEx buffer addresses.
		// Do not hand that memory back to the allocator.
		Issue=TSAVTimelineMidiPrivate::Describe(Result,true);
		(void)Input.Release();
	}
#endif
}

void FTSAVTimelineMidi::ReleaseNotes()
{
#if PLATFORM_WINDOWS
	if (!Impl->Output) return;
	MMRESULT Failure=MMSYSERR_NOERROR;
	for (int32 Channel=0; Channel<16; ++Channel) for (int32 Note=0; Note<128; ++Note)
	{
		if (!Impl->Notes[Channel][Note]) continue;
		const MMRESULT Result=midiOutShortMsg(Impl->Output,0x80|Channel|(Note<<8));
		if (Result && !Failure) Failure=Result;
		Impl->Notes[Channel][Note]=false;
	}
	if (Failure) Issue=TSAVTimelineMidiPrivate::Describe(Failure,false);
#endif
}

void FTSAVTimelineMidi::CloseOutput()
{
#if PLATFORM_WINDOWS
	if (!Impl->Output) return;
	ReleaseNotes();
	const MMRESULT Result=midiOutClose(Impl->Output);
	if (Result) Issue=TSAVTimelineMidiPrivate::Describe(Result,false);
	Impl->Output=nullptr;
	Impl->OutputName.Reset();
#endif
}

bool FTSAVTimelineMidi::Send(uint8 Status,uint8 Data1,uint8 Data2,FString& Error)
{
	Error.Reset();
	if (!IsOutputOpen()) { Error=Issue=TEXT("Arm a MIDI output before sending."); return false; }
	if (!TSAVTimelineMidiPrivate::ShortMessage(Status,Data1,Data2)) { Error=Issue=TEXT("Invalid MIDI message."); return false; }
#if PLATFORM_WINDOWS
	const uint8 Kind=Status&0xf0;
	if (Kind==0xc0) Data2=0;
	if (Kind==0xf0) Data1=Data2=0;
	const auto Result=midiOutShortMsg(Impl->Output,Status|(Data1<<8)|(Data2<<16));
	if (Result)
	{
		CloseOutput();
		Error=Issue=TSAVTimelineMidiPrivate::Describe(Result,false);
		return false;
	}
	if (Kind==0x80 || Kind==0x90) Impl->Notes[Status&15][Data1]=(Kind==0x90 && Data2!=0);
	Issue.Reset();
	return true;
#else
	return false;
#endif
}

void FTSAVTimelineMidi::Drain(TArray<FTSAVMidiMessage>& Messages)
{
	Messages.Reset();
#if PLATFORM_WINDOWS
	using namespace TSAVTimelineMidiPrivate;
	const double Now=FPlatformTime::Seconds();
	if (Now>=Impl->NextCheck && (IsInputOpen() || IsOutputOpen()))
	{
		Impl->NextCheck=Now+.5;
		// Refuse to silently migrate to a different controller after a hotplug.
		uint32 Id=0;
		if (Impl->Output && (midiOutGetID(Impl->Output,&Id) ||
			!Ports(false).ContainsByPredicate([&](const FPort& P){return P.Id==Id && P.Name==Impl->OutputName;})))
		{
			CloseOutput();
			Issue=TEXT("MIDI output disconnected. Refresh and arm it again.");
		}
		if (Impl->Input && (midiInGetID(Impl->Input->Handle,&Id) ||
			!Ports(true).ContainsByPredicate([&](const FPort& P){return P.Id==Id && P.Name==Impl->Input->Name;})))
		{
			CloseInput();
			Issue=TEXT("MIDI input disconnected. Refresh and arm it again.");
		}
	}
	if (!Impl->Input) return;
	auto& Input=*Impl->Input;
	uint32 Returned=0;
	bool bOverflow=false, bClosed=false;
	{
		FScopeLock Lock(&CallbackMutex);
		Returned=Input.Completed; Input.Completed=0;
		bOverflow=Input.bOverflow; bClosed=Input.bClosed;
		if (!bOverflow && !bClosed) Messages.Append(Input.Events,Input.Count);
		Input.Count=0;
	}
	if (bOverflow || bClosed)
	{
		CloseInput();
		Issue=bOverflow ? TEXT("Too many MIDI events. Input disarmed. Check for a MIDI feedback loop.") :
			TEXT("MIDI input closed. Refresh and arm it again.");
		return;
	}
	for (uint32 I=0; I<UE_ARRAY_COUNT(Input.Headers); ++I)
	{
		if (!(Returned&(1u<<I))) continue;
		auto& Header=Input.Headers[I];
		Header.dwBytesRecorded=0;
		const auto Result=midiInAddBuffer(Input.Handle,&Header,sizeof(Header));
		if (Result)
		{
			Messages.Reset();
			CloseInput();
			Issue=Describe(Result,true);
			return;
		}
	}
#endif
}

#if !UE_BUILD_SHIPPING
bool FTSAVTimelineMidi::VerifyDecoder()
{
	using namespace TSAVTimelineMidiPrivate;
	FDecoder Decoder;
	FTSAVMidiMessage M;
	if (!Decoder.Read(0x95,60,0,M) || M.Status!=0x85 || !Decoder.Read(0x9f,60,127,M) || M.Data2!=127 ||
		!Decoder.Read(0xb0,42,77,M) || M.Data1!=42 || !Decoder.Read(0xc2,11,99,M) || M.Data2!=0 ||
		Decoder.Read(0x90,128,12,M) || Decoder.Read(0xf8,0,0,M)) return false;
	for (int32 Command : {0xfa,0xfb,0xfc}) if (!Decoder.Read(uint8(Command),0,0,M) || M.Status!=Command) return false;
	// Forward and reverse 01:02:03:04 at 25 fps. An incomplete set must not trigger.
	const uint8 Quarters[]={0x04,0x10,0x23,0x30,0x42,0x50,0x61,0x72};
	for (int32 Direction : {1,-1})
	{
		for (int32 I=0; I<8; ++I)
			if (Decoder.Read(0xf1,Quarters[Direction>0 ? I : 7-I],0,M)!=(I==7)) return false;
		if ((M.Data1>>4)!=(Direction>0 ? 7 : 0) ||
			!FMath::IsNearlyEqual(M.Timecode,3723.+(4+Direction*2)/25.,1.e-6)) return false;
	}
	for (int32 I=0; I<8; ++I) if (I!=4 && Decoder.Read(0xf1,Quarters[I],0,M)) return false;
	for (int32 I=0; I<8; ++I) if (Decoder.Read(0xf1,Quarters[I],0,M,I<4 ? 0u : 500u)) return false;
	uint8 Locate[]={0xf0,0x7f,0x7f,1,1,0x40,1,0,2,0xf7};
	if (!Decoder.Locate(Locate,10,M) || !FMath::IsNearlyEqual(M.Timecode,60.06,1.e-6)) return false;
	Locate[8]=1;
	if (Decoder.Locate(Locate,10,M) || Decoder.Locate(Locate,9,M)) return false;
	return Seconds(0x60,0,0,15,0)==.5 && Seconds(0,0,0,12,0)==.5 && Seconds(0,0,0,24,0)<0;
}
#endif
