// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TSAVTimeline.generated.h"

class ATSAVCameraActor;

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
	UPROPERTY() bool bHoldBefore=false;
	UPROPERTY() bool bFixedTime=false;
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

/** World-space foot position in cm. A cut starts a separate take after a hold. */
USTRUCT()
struct FTSAVBlockingKey
{
	GENERATED_BODY()
	UPROPERTY() double Seconds=0;
	UPROPERTY() FVector Feet=FVector::ZeroVector;
	UPROPERTY() double Yaw=0;
	UPROPERTY() double Stride=0;
	UPROPERTY() double Weight=0;
	UPROPERTY() bool bCut=false;
};

USTRUCT()
struct FTSAVBlockingTake
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() TArray<FTSAVBlockingKey> Keys;
};

USTRUCT()
struct FTSAVPerformerTrack
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id=FGuid::NewGuid();
	UPROPERTY() FString Name;
	UPROPERTY() FVector Home=FVector::ZeroVector;
	UPROPERTY() double Yaw=180;
	UPROPERTY() int32 ColorIndex=0;
	/** A wing entrance is visible from the first mark. Manual rehearsal always shows the actor. */
	UPROPERTY() bool bOffstageBeforeFirst=false;
	UPROPERTY() TArray<FTSAVBlockingKey> Keys;
	UPROPERTY() FString ActiveTake=TEXT("Take 1");
	UPROPERTY() TArray<FTSAVBlockingTake> Alternates;
};

/** A virtual camera pose. Focal length is in mm and focus distance is in cm. */
USTRUCT()
struct FTSAVCameraKey
{
	GENERATED_BODY()
	UPROPERTY() double Seconds=0;
	UPROPERTY() bool bCut=false;
	UPROPERTY() double Pan=0;
	UPROPERTY() double Tilt=0;
	UPROPERTY() double Focal=35;
	UPROPERTY() double Zoom=0;
	UPROPERTY() double Aperture=2.8;
	UPROPERTY() double Focus=1000;
};

USTRUCT()
struct FTSAVCameraTake
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() TArray<FTSAVCameraKey> Keys;
};

USTRUCT()
struct FTSAVCameraTrack
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id;
	UPROPERTY() FString Name;
	UPROPERTY() TArray<FTSAVCameraKey> Keys;
	UPROPERTY() FString ActiveTake=TEXT("Take 1");
	UPROPERTY() TArray<FTSAVCameraTake> Alternates;
};

USTRUCT()
struct FTSAVPropKey
{
	GENERATED_BODY()
	UPROPERTY() double Seconds=0.;
	UPROPERTY() FGuid Holder;
	UPROPERTY() bool bSetPiece=false;
	UPROPERTY() FString Label;
	UPROPERTY() FVector Position=FVector::ZeroVector;
};

USTRUCT()
struct FTSAVProp
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id=FGuid::NewGuid();
	UPROPERTY() FString Name;
	UPROPERTY() TArray<FTSAVPropKey> Keys;
};

USTRUCT()
struct FTSAVTimelineData
{
	GENERATED_BODY()
	UPROPERTY() TArray<FTSAVTimelineCue> Cues;
	UPROPERTY() TArray<FTSAVTimelineBinding> Bindings;
	UPROPERTY() TArray<FTSAVPerformerTrack> Performers;
	UPROPERTY() TArray<FTSAVCameraTrack> CameraTracks;
	UPROPERTY() TArray<FTSAVProp> Props;
	UPROPERTY() int32 FrameRate=30;
	UPROPERTY() FString Input;
	UPROPERTY() FString Output;
	bool Validate() const;
	bool ValidateTakes() const;
	bool ValidateBlocking() const;
	bool ValidateCameraMoves() const;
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
	bool Holding() const;
	FGuid GiveProp(FGuid PropId,FGuid Holder,const FString& Label,bool bSetPiece=false);
	void RemovePropKey(FGuid PropId,double At);
	void RemoveProp(FGuid PropId);
	TArray<TPair<FGuid,FString>> PropTargets() const;
	FVector PropPosition(FGuid Id) const;
	void ExportSyncReport();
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

	FGuid AddPerformer();
	bool RenamePerformer(FGuid Id,const FString& Name);
	bool SetPerformerHome(FGuid Id,FVector Feet,double Yaw);
	bool RemovePerformer(FGuid Id);
	bool ClearMovement(FGuid Id);
	bool SelectTake(FGuid Id,int32 Index);
	bool NameTake(FGuid Id,const FString& Name);
	bool DeleteTake(FGuid Id,int32 Index);
	bool ShiftMovement(FGuid Id,double NewStart);
	bool ControlPerformer(FGuid Id);
	void LeavePerformer();
	FGuid ControlledId() const;
	FGuid LastPerformer() const;
	bool RecordingMovement() const;
	bool BeginMovement();
	void EndMovement(bool bKeep=true);
	void MovePerformer(FVector WorldDelta,double NewYaw);
	FTransform PerformerPose() const;
	bool BlockingPosition(FGuid Id,FVector& Feet) const;
	FString PerformerName() const;
	double TakeStart() const;

	bool BeginCameraMove(ATSAVCameraActor* Camera);
	bool BeginCameraPair(ATSAVCameraActor* First,ATSAVCameraActor* Second);
	void EndCameraMove(bool bKeep=true);
	bool RecordingCamera() const { return CameraRecording.IsValid(); }
	FGuid RecordingCameraId() const;
	bool ClearCameraMoves(FGuid Id);
	bool ShiftCameraMoves(FGuid Id,double NewStart);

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
	bool VerifyBlocking(FString& Error);
	bool VerifyCameraMoves(FString& Error);
#endif
private:
	FString SyncReport() const;
	struct FRun;
	TSharedPtr<FRun> Run;
	struct FCameraRun;
	TSharedPtr<FCameraRun> CameraRecording;
	bool ArchiveCameraTake(FTSAVCameraTrack& Row);
	bool ArchiveMovementTake(FTSAVPerformerTrack& Row);
	void EvaluateCameraMoves();
	bool CaptureCameraMove(bool bForce);
	struct FBlockingRun;
	TSharedPtr<FBlockingRun> CastState;
	void ResetBlocking();
	void EvaluateBlocking(bool bLocate=false);
	void CaptureMovement(bool bForce);
	bool CanEditCast() const;
	FTSAVPerformerTrack* FindPerformer(FGuid Id);
	UPROPERTY() FTSAVTimelineData Data;
	double Cursor=0;
	int32 Generation=0;
	bool bPlaying=false, bChase=false, bLocated=true;
	FString Note;
	void Changed();
	bool Trigger(const FTSAVTimelineCue& Cue,double Late);
	void AdvanceTo(double Seconds);
	void EvaluateProps();
	void ScheduledCue(const FTSAVTimelineCue& Cue,double Seconds,double FrameStart);
	void FixedCues(double Through);
	void ResumeHold();
	void StartAt(double Seconds,bool bLocate);
	void Release(bool bStop);
	void ResumeAudio();
	void QueueAudio();
	void ProcessMidi(const struct FTSAVMidiMessage& Message,double Now);
	bool DispatchMidi(const FTSAVTimelineCue& Cue);
	void ReleaseNotes();
	void LocateTargets(double Seconds);
};
