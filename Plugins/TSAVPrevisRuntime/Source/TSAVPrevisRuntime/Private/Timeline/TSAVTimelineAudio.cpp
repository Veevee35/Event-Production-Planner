// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimelineAudio.h"

#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <xaudio2.h>
#include "Microsoft/COMPointer.h"
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

namespace TSAVFileAudio
{
	constexpr double UnitsPerSecond=10000000.;
	constexpr uint32 AudioStream=MF_SOURCE_READER_FIRST_AUDIO_STREAM;

	// Windows N installations can lack the Media Feature Pack. Resolve only from
	// the system directory so opening an event never loads DLLs beside its media.
	class FSystemLibrary
	{
		void* Handle=nullptr;
	public:
		explicit FSystemLibrary(const TCHAR* Name)
		{
			const FString System=FPlatformProcess::WindowsSystemDir();
			if (!System.IsEmpty()) Handle=FPlatformProcess::GetDllHandle(*(System/Name));
		}
		~FSystemLibrary() { if (Handle) FPlatformProcess::FreeDllHandle(Handle); }
		template<typename Fn> Fn Find(const TCHAR* Name) const
		{
			return Handle ? reinterpret_cast<Fn>(FPlatformProcess::GetDllExport(Handle,Name)) : nullptr;
		}
	};

	struct FMedia
	{
		FSystemLibrary Platform{TEXT("mfplat.dll")}, ReadWrite{TEXT("mfreadwrite.dll")};
		decltype(&::MFShutdown) Shutdown=nullptr;
		bool bCOM=false;
		bool Start()
		{
			const HRESULT Init=::CoInitializeEx(nullptr,COINIT_MULTITHREADED);
			bCOM=SUCCEEDED(Init);
			if (!bCOM && Init!=RPC_E_CHANGED_MODE) return false;
			const auto Startup=Platform.Find<decltype(&::MFStartup)>(TEXT("MFStartup"));
			const auto Finish=Platform.Find<decltype(&::MFShutdown)>(TEXT("MFShutdown"));
			if (!Startup || !Finish || FAILED(Startup(MF_VERSION,MFSTARTUP_FULL))) return false;
			Shutdown=Finish;
			return true;
		}
		~FMedia()
		{
			if (Shutdown) Shutdown();
			if (bCOM) ::CoUninitialize();
		}
	};

	// Clips can overlap. They share a single device, with separate source voices.
	struct FDevice
	{
		FSystemLibrary Mixer{TEXT("xaudio2_9.dll")};
		TComPtr<IXAudio2> Engine;
		IXAudio2MasteringVoice* Master=nullptr;
		~FDevice() { if (Master) Master->DestroyVoice(); }
		static TSharedPtr<FDevice> Acquire()
		{
			static TWeakPtr<FDevice> Existing;
			if (auto Device=Existing.Pin()) return Device;
			auto Device=MakeShared<FDevice>();
			using FCreate=HRESULT(WINAPI*)(IXAudio2**,uint32,XAUDIO2_PROCESSOR);
			const auto Create=Device->Mixer.Find<FCreate>(TEXT("XAudio2Create"));
			if (!Create || FAILED(Create(&Device->Engine,0,XAUDIO2_DEFAULT_PROCESSOR)) ||
				FAILED(Device->Engine->CreateMasteringVoice(&Device->Master))) return nullptr;
			Existing=Device;
			return Device;
		}
	};
}

struct FTSAVTimelineAudio::FImpl
{
	TSAVFileAudio::FMedia Media;
	TComPtr<IMFSourceReader> Reader;
	WAVEFORMATEX* Format=nullptr;
	double Duration=0;
	TSharedPtr<TSAVFileAudio::FDevice> Device;
	IXAudio2SourceVoice* Voice=nullptr;
	// XAudio2 borrows these buffers until playback reaches the next block.
	// Recycle only completed slots. Neither memory nor startup scale with file length.
	static constexpr uint32 Slots=32;
	TArray<uint8> Buffers[Slots];
	TArray<uint8> Pending;
	uint32 Next=0;
	uint64 Submitted=0;
	double StartAt=0;
	int64 PendingStart=0;
	bool bEnded=false;

	~FImpl()
	{
		Stop();
		if (Format) ::CoTaskMemFree(Format);
	}

	bool Open(const FString& Path,FString& Error)
	{
		using namespace TSAVFileAudio;
		FString File=Path;
		FPaths::MakePlatformFilename(File);
		if (File.Len()<4 || !FChar::IsAlpha(File[0]) || File[1]!=TEXT(':') || File[2]!=TEXT('\\') ||
			File.Mid(2).Contains(TEXT(":")) || !FPaths::FileExists(File))
		{
			Error=TEXT("Choose an existing audio or movie file on a local drive.");
			return false;
		}
		const auto CreateReader=Media.ReadWrite.Find<decltype(&::MFCreateSourceReaderFromURL)>(TEXT("MFCreateSourceReaderFromURL"));
		const auto CreateType=Media.Platform.Find<decltype(&::MFCreateMediaType)>(TEXT("MFCreateMediaType"));
		const auto WaveFormat=Media.Platform.Find<decltype(&::MFCreateWaveFormatExFromMFMediaType)>(TEXT("MFCreateWaveFormatExFromMFMediaType"));
		if (!CreateReader || !CreateType || !WaveFormat || !Media.Start())
		{
			Error=TEXT("Windows Media Foundation is unavailable. Check the Windows Media Feature Pack.");
			return false;
		}
		TComPtr<IMFMediaType> Desired,Actual;
		UINT32 FormatBytes=0;
		if (FAILED(CreateReader(*File,nullptr,&Reader)) ||
			FAILED(Reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,0)) ||
			FAILED(Reader->SetStreamSelection(AudioStream,1)) || FAILED(CreateType(&Desired)) ||
			FAILED(Desired->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio)) ||
			FAILED(Desired->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM)) ||
			FAILED(Reader->SetCurrentMediaType(AudioStream,nullptr,Desired.Get())) ||
			FAILED(Reader->GetCurrentMediaType(AudioStream,&Actual)) ||
			FAILED(WaveFormat(Actual.Get(),&Format,&FormatBytes,MFWaveFormatExConvertFlag_Normal)) ||
			!Format || FormatBytes<sizeof(WAVEFORMATEX) || !Format->nBlockAlign ||
			Format->nSamplesPerSec<XAUDIO2_MIN_SAMPLE_RATE || Format->nSamplesPerSec>XAUDIO2_MAX_SAMPLE_RATE)
		{
			Error=TEXT("Windows could not decode an audio track. Check the codec or try a PCM WAV.");
			return false;
		}
		PROPVARIANT Length{};
		if (SUCCEEDED(Reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,MF_PD_DURATION,&Length)))
		{
			if (Length.vt==VT_UI8) Duration=static_cast<double>(Length.uhVal.QuadPart)/UnitsPerSecond;
			if (Length.vt==VT_I8) Duration=static_cast<double>(Length.hVal.QuadPart)/UnitsPerSecond;
		}
		::PropVariantClear(&Length);
		if (Duration<=0 || Duration>86400.*365.)
		{
			Error=TEXT("The file has no usable media duration. Choose a finite, seekable recording.");
			return false;
		}
		return true;
	}

	void Stop()
	{
		if (Voice)
		{
			Voice->Stop();
			Voice->DestroyVoice();
			Voice=nullptr;
		}
		Next=0;
		Submitted=0;
		Pending.Reset();
		bEnded=false;
	}

	bool Seek(double OffsetSeconds,FString& Error)
	{
		Stop();
		if (!FMath::IsFinite(OffsetSeconds) || OffsetSeconds<0 || OffsetSeconds>=Duration)
		{
			Error=TEXT("The playhead is outside the audio clip.");
			return false;
		}
		PROPVARIANT Target{};
		Target.vt=VT_I8;
		Target.hVal.QuadPart=FMath::RoundToInt64(OffsetSeconds*TSAVFileAudio::UnitsPerSecond);
		const GUID TimeFormat{};
		if (FAILED(Reader->SetCurrentPosition(TimeFormat,Target)))
		{
			Error=TEXT("The selected audio stream cannot seek to that time.");
			return false;
		}
		StartAt=OffsetSeconds;
		return true;
	}

	bool Read()
	{
		// A seek can return a packet from before the target. Trim decoded
		// pre-roll to a complete PCM frame, including after compressed seeks.
		for (int32 Attempt=0; Attempt<1024 && !bEnded; ++Attempt)
		{
			TComPtr<IMFSample> Sample;
			LONGLONG Timestamp=0;
			unsigned long Flags=0;
			if (FAILED(Reader->ReadSample(TSAVFileAudio::AudioStream,0,nullptr,&Flags,&Timestamp,&Sample)) ||
				(Flags&(MF_SOURCE_READERF_ERROR|MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))) return false;
			bEnded=(Flags&MF_SOURCE_READERF_ENDOFSTREAM)!=0;
			if (!Sample.IsValid()) continue;
			TComPtr<IMFMediaBuffer> Buffer;
			if (FAILED(Sample->ConvertToContiguousBuffer(&Buffer))) return false;
			uint8* Bytes=nullptr;
			unsigned long Size=0;
			if (FAILED(Buffer->Lock(&Bytes,nullptr,&Size))) return false;
			const int32 Align=Format->nBlockAlign;
			const bool Valid=Size<=16u*1024u*1024u && Size%Align==0;
			if (Valid && Size)
			{
				const double Time=static_cast<double>(Timestamp)/TSAVFileAudio::UnitsPerSecond;
				PendingStart=FMath::RoundToInt64((Time-StartAt)*Format->nSamplesPerSec);
				const int64 Frames=Size/Align;
				const int64 Overlap=static_cast<int64>(Submitted)-PendingStart;
				const int64 Trim=Submitted && Overlap<Format->nSamplesPerSec/100 ? 0 : FMath::Clamp<int64>(Overlap,0,Frames);
				const int32 Skip=static_cast<int32>(Trim)*Align;
				Pending.Append(Bytes+Skip,static_cast<int32>(Size)-Skip);
				PendingStart+=Trim;
			}
			Buffer->Unlock();
			if (!Valid) return false;
			if (!Pending.IsEmpty()) return true;
		}
		return bEnded;
	}

	bool Queue()
	{
		XAUDIO2_VOICE_STATE Current{};
		Voice->GetState(&Current);
		const uint32 Rate=Format->nSamplesPerSec;
		const uint32 Align=Format->nBlockAlign;
		for (uint32 Count=Current.BuffersQueued; Count<Slots && Submitted<Current.SamplesPlayed+Rate; ++Count)
		{
			if (Pending.IsEmpty())
			{
				if (bEnded) break;
				if (!Read()) return false;
				if (Pending.IsEmpty()) break;
			}
			auto& Block=Buffers[Next];
			const int64 Gap=PendingStart-static_cast<int64>(Submitted);
			if (Gap>Rate/100)
			{
				// A delayed movie audio track must keep its place on the movie clock.
				const uint32 Silence=static_cast<uint32>(FMath::Min<int64>(Gap,Rate/4))*Align;
				Block.Reset();
				Block.AddZeroed(static_cast<int32>(Silence));
			}
			else Swap(Block,Pending);
			if (Gap<=Rate/100) Pending.Reset();
			XAUDIO2_BUFFER Data{};
			Data.AudioBytes=static_cast<uint32>(Block.Num());
			Data.pAudioData=Block.GetData();
			if (FAILED(Voice->SubmitSourceBuffer(&Data))) return false;
			Submitted+=Data.AudioBytes/Align;
			Next=(Next+1)%Slots;
		}
		return true;
	}

	bool Start(double OffsetSeconds,float Volume,FString& Error)
	{
		if (!Seek(OffsetSeconds,Error)) return false;
		if (!Device) Device=TSAVFileAudio::FDevice::Acquire();
		if (!Device || FAILED(Device->Engine->CreateSourceVoice(&Voice,Format)) ||
			FAILED(Voice->SetVolume(Volume)) || !Queue() || !Submitted || FAILED(Voice->Start()))
		{
			Stop();
			Error=TEXT("Could not play this audio track. Check the Windows output device and file encoding.");
			return false;
		}
		return true;
	}
};

#else
struct FTSAVTimelineAudio::FImpl {};
#endif

FTSAVTimelineAudio::FTSAVTimelineAudio()=default;
FTSAVTimelineAudio::~FTSAVTimelineAudio()=default;

bool FTSAVTimelineAudio::Open(const FString& Path,FString& Error)
{
	State.Reset();
	Error.Reset();
#if PLATFORM_WINDOWS
	auto Clip=MakeUnique<FImpl>();
	if (!Clip->Open(Path,Error)) return false;
	State=MoveTemp(Clip);
	return true;
#else
	Error=TEXT("Timeline audio playback requires Windows.");
	return false;
#endif
}

bool FTSAVTimelineAudio::Probe(const FString& Path,double& Duration,FString& Error)
{
	Duration=0;
	FTSAVTimelineAudio Clip;
	if (!Clip.Open(Path,Error)) return false;
#if PLATFORM_WINDOWS
	if (!Clip.State->Seek(0,Error)) return false;
	if (!Clip.State->Read() || Clip.State->Pending.IsEmpty())
	{
		Error=TEXT("No playable audio samples were found in the file.");
		return false;
	}
	Duration=Clip.State->Duration;
	return true;
#else
	return false;
#endif
}

bool FTSAVTimelineAudio::Play(double OffsetSeconds,float Volume,FString& Error)
{
	Error.Reset();
#if PLATFORM_WINDOWS
	if (FApp::IsUnattended() || FParse::Param(FCommandLine::Get(),TEXT("NoSound")))
	{
		Error=TEXT("Audio output is disabled for this session.");
		return false;
	}
	if (State && FMath::IsFinite(Volume)) return State->Start(OffsetSeconds,FMath::Clamp(Volume,0.f,1.f),Error);
#endif
	Error=TEXT("Open a playable audio file first.");
	return false;
}

void FTSAVTimelineAudio::Stop()
{
#if PLATFORM_WINDOWS
	if (State) State->Stop();
#endif
}

void FTSAVTimelineAudio::Tick()
{
#if PLATFORM_WINDOWS
	if (!State || !State->Voice) return;
	if (!State->Queue()) { Stop(); return; }
	if (State->bEnded && State->Pending.IsEmpty() && Position()<0.) Stop();
#endif
}

void FTSAVTimelineAudio::SetVolume(float Volume)
{
#if PLATFORM_WINDOWS
	if (State && State->Voice && FMath::IsFinite(Volume)) State->Voice->SetVolume(FMath::Clamp(Volume,0.f,1.f));
#endif
}

double FTSAVTimelineAudio::Position() const
{
#if PLATFORM_WINDOWS
	if (State && State->Voice)
	{
		XAUDIO2_VOICE_STATE Current{};
		State->Voice->GetState(&Current);
		if (Current.BuffersQueued)
			return State->StartAt+static_cast<double>(Current.SamplesPlayed)/State->Format->nSamplesPerSec;
	}
#endif
	return -1;
}

#if !UE_BUILD_SHIPPING
bool FTSAVTimelineAudio::VerifySilentPlayback(const FString& Path,FString& Error)
{
#if PLATFORM_WINDOWS
	FTSAVTimelineAudio Clip;
	if (!Clip.Open(Path,Error)) return false;
	auto& Stream=*Clip.State;
	for (double Fraction : {.5,.1})
	{
		const double Target=Fraction*Stream.Duration;
		if (!Stream.Seek(Target,Error) || !Stream.Read() || Stream.Pending.IsEmpty() ||
			Stream.Pending.ContainsByPredicate([](uint8 Byte){return Byte!=0;}))
		{
			Error=TEXT("Expected a seekable silent 16-bit PCM test file.");
			return false;
		}
		if (!Stream.Device) Stream.Device=TSAVFileAudio::FDevice::Acquire();
		if (!Stream.Device)
		{
			UE_LOG(LogTemp,Display,TEXT("TSAV_TIMELINE_AUDIO_HEADLESS decoder only"));
			continue;
		}
		if (!Stream.Start(Target,0.f,Error)) return false;
		const double Deadline=FPlatformTime::Seconds()+.3;
		while (Clip.Position()==Target && FPlatformTime::Seconds()<Deadline) FPlatformProcess::Sleep(.005f);
		Clip.Tick();
		const double PositionNow=Clip.Position();
		if (PositionNow<=Target || PositionNow>Stream.Duration) { Error=TEXT("Voice clock did not advance."); return false; }
		UE_LOG(LogTemp,Display,TEXT("TSAV_TIMELINE_AUDIO_CLOCK %.3f to %.3f"),Target,PositionNow);
		Clip.Stop();
		if (Clip.Position()>=0.) { Error=TEXT("The audio source did not stop."); return false; }
	}
	return true;
#else
	return false;
#endif
}
#endif
