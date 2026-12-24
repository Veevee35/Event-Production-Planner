// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TSAVTimeline.generated.h"

UENUM()
enum class ETSAVCueType : uint8 { Audio, Lighting, Video, Midi };

USTRUCT()
struct FTSAVTimelineCue
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id=FGuid::NewGuid();
	UPROPERTY() ETSAVCueType Type=ETSAVCueType::Audio;
	UPROPERTY() FString Name;
	UPROPERTY() double Seconds=0;
	UPROPERTY() FString Path;
	UPROPERTY() double Duration=0;
	UPROPERTY() float Volume=1;
	UPROPERTY() FGuid StackId;
	UPROPERTY() FGuid SceneId;
	UPROPERTY() FGuid SwitcherId;
	UPROPERTY() FGuid InputId;
	UPROPERTY() FString Action;
	UPROPERTY() int32 Channel=1;
	UPROPERTY() int32 Data1=60;
	UPROPERTY() int32 Data2=127;
	UPROPERTY() double Gate=.15;
};

USTRUCT()
struct FTSAVTimelineBinding
{
	GENERATED_BODY()
	UPROPERTY() FString Action;
	UPROPERTY() FGuid Id;
	UPROPERTY() int32 Status=0;
	UPROPERTY() int32 Key=0;
};

USTRUCT()
struct FTSAVTimelineData
{
	GENERATED_BODY()
	UPROPERTY() TArray<FTSAVTimelineCue> Cues;
	UPROPERTY() TArray<FTSAVTimelineBinding> Bindings;
	UPROPERTY() int32 FrameRate=30;
	UPROPERTY() FString Input;
	UPROPERTY() FString Output;
	bool Validate() const;
};

/** One transport per event, independent of any open or detached desks. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVTimeline final : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	void Tick(float DeltaSeconds) override;
	TStatId GetStatId() const override;
	const FTSAVTimelineData& GetData() const {return Data;}
	void Restore(FTSAVTimelineData Next);
	const TArray<FTSAVTimelineCue>& GetCues() const {return Data.Cues;}
	const FTSAVTimelineCue* FindCue(FGuid Id) const;
	bool SaveCue(FTSAVTimelineCue Cue);
	bool RemoveCue(FGuid Id);
	bool ImportAudio(FTSAVTimelineCue& Cue);
	TArray<FTSAVTimelineCue> LightingChoices() const;
	TArray<FTSAVTimelineCue> VideoChoices() const;
	double Position() const {return Cursor;}
	double Length() const;
	bool Playing() const {return bPlaying;}
	void Play();
	void Pause();
	void Stop();
	void Seek(double Seconds);
	void Next();
	void Fire(FGuid Id);
	int32 Rate() const {return Data.FrameRate;}
	void SetRate(int32 Value);
	FString Format(double Seconds) const;
	bool Parse(const FString& Text,double& Out) const;
	int32 Revision() const {return Generation;}
	FString Status() const {return Note;}

	TArray<FString> MidiPorts(bool bInput) const;
	FString Port(bool bInput) const {return bInput?Data.Input:Data.Output;}
	void SelectPort(bool bInput,const FString& Name);
	bool Armed(bool bInput) const;
	void Arm(bool bInput,bool bEnable);
	bool Chase() const {return bChase;}
	void SetChase(bool bEnable);
	void Learn(const FString& Action,FGuid Id={});
	FString Binding(const FString& Action,FGuid Id={}) const;
	void Forget(const FString& Action,FGuid Id={});
#if !UE_BUILD_SHIPPING
	bool VerifyTimeline(FString& Error);
#endif
private:
	struct FRun;
	TSharedPtr<FRun> Run;
	UPROPERTY() FTSAVTimelineData Data;
	double Cursor=0;
	int32 Generation=0;
	bool bPlaying=false, bChase=false, bLocated=true;
	FString Note;
	void Changed();
	void Trigger(const FTSAVTimelineCue& Cue,double Late);
	void AdvanceTo(double Seconds);
	void StartAt(double Seconds,bool bLocate);
	void Release(bool bStop);
	void ResumeAudio();
	void QueueAudio();
	void ProcessMidi(const struct FTSAVMidiMessage& Message,double Now);
	void DispatchMidi(const FTSAVTimelineCue& Cue);
	void ReleaseNotes();
	void LocateTargets(double Seconds);
};
