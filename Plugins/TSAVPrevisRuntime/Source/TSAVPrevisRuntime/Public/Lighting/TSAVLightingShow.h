// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVDMXFixture.h"
#include "Lighting/TSAVHouseLights.h"
#include "TSAVLightingShow.generated.h"

class ATSAVDMXFixture;
struct FTSAVFader;

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVFixtureLook
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FGuid FixtureId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, float> Attributes;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingGroup
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Number = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FGuid> Fixtures;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingPreset
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Number = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FTSAVFixtureLook> Values;
};

UENUM(BlueprintType)
enum class ETSAVLightingWave : uint8 { Sine, Triangle, Square, Saw };
UENUM(BlueprintType)
enum class ETSAVLightingStoreScope : uint8 { All, Programmer, Dimmer, Color, Position, Beam };

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingEffect
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Number = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FGuid> Fixtures;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Attribute = TEXT("Dimmer");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ETSAVLightingWave Wave = ETSAVLightingWave::Sine;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PeriodSeconds = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Minimum = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Maximum = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SpreadCycles = 1.0f;
	UPROPERTY() int32 ChaseDirection = 0;
};

USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVSceneFixture
{
	GENERATED_BODY()
	UPROPERTY() FGuid FixtureId;
	UPROPERTY() FVector Location = FVector::ZeroVector;
	UPROPERTY() FRotator Rotation = FRotator::ZeroRotator;
	UPROPERTY() TArray<FTSAVLightMotion> Motion;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingCue
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Number = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FTSAVFixtureLook> Values;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FadeSeconds = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DelaySeconds = 0.0f;
	/** Negative means manual GO. Otherwise follow after the fade plus this hold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FollowSeconds = -1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bTrack = true;
	/** A scene is a self-contained cue. Older partial/tracking cues leave these fields empty. */
	UPROPERTY() bool bScene = false;
	UPROPERTY() TArray<FTSAVSceneFixture> Placements;
	UPROPERTY() TArray<FTSAVLightingEffect> SceneEffects;
	/** Unset on older scenes and fixture-only captures. A disabled grid is an explicit stored state. */
	UPROPERTY() TOptional<FTSAVHouseSettings> HouseLights;
	/** Stable through slot moves, replacements and show undo. */
	UPROPERTY() FGuid SceneId = FGuid::NewGuid();
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingFrame
{
	GENERATED_BODY()
	UPROPERTY() float Seconds = 0;
	UPROPERTY() TArray<FTSAVFixtureLook> Values;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingRecording
{
	GENERATED_BODY()
	UPROPERTY() int32 Number = 1;
	UPROPERTY() FString Name;
	UPROPERTY() TArray<FTSAVLightingFrame> Frames;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingTimecodeEvent
{
	GENERATED_BODY()
	UPROPERTY() float Seconds = 0;
	UPROPERTY() int32 CueNumber = 1;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingExecutor
{
	GENERATED_BODY()
	UPROPERTY() int32 Number=1;
	UPROPERTY() FString Name;
	UPROPERTY() TArray<int32> Cues;
	UPROPERTY() bool bLoop=false;
};

USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingStack
{
	GENERATED_BODY()
	UPROPERTY() FString StackName = TEXT("Main");
	/** An empty list intentionally includes every light, including new additions. */
	UPROPERTY() TArray<FGuid> StackFixtures;
	UPROPERTY() bool bLoop = false;
	UPROPERTY() bool bFollowEngineTimecode=false;
	UPROPERTY() double TimecodeOffsetSeconds=0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FTSAVLightingCue> Cues;
	UPROPERTY() TArray<FTSAVLightingTimecodeEvent> Timecode;
	UPROPERTY() TArray<FTSAVLightingExecutor> Executors;
	UPROPERTY() FGuid StackId = FGuid::NewGuid();
};

/** An optional object-local offset follows the target, never the fixtures. */
USTRUCT()
struct FTSAVFocusMark
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id;
	UPROPERTY() FString Name;
	UPROPERTY() TArray<int32> Groups;
	UPROPERTY() FVector LastPosition=FVector::ZeroVector;
	UPROPERTY() FGuid Anchor;
	UPROPERTY() FVector LocalOffset=FVector::ZeroVector;
};

/** Keep the selected stack at the document root for compatibility with original single-stack shows. */
USTRUCT(BlueprintType)
struct TSAVPREVISRUNTIME_API FTSAVLightingShowData : public FTSAVLightingStack
{
	GENERATED_BODY()
	UPROPERTY() int32 Version = 1;
	UPROPERTY() TArray<FTSAVFocusMark> FocusMarks;
	UPROPERTY() int32 SelectedStack = 0;
	UPROPERTY() TArray<FTSAVLightingStack> OtherStacks;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FTSAVLightingGroup> Groups;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FTSAVLightingPreset> Presets;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FTSAVLightingEffect> Effects;
	UPROPERTY() TArray<FTSAVLightingRecording> Recordings;
};

/** Original, runtime-safe TSAV show engine. Scene metadata supplies durable fixture IDs. */
UCLASS(BlueprintType)
class TSAVPREVISRUNTIME_API ATSAVLightingShow final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()
public:
	ATSAVLightingShow();
	static ATSAVLightingShow* Find(UWorld* World, bool bCreate = false);
	static FGuid FixtureId(ATSAVDMXFixture* Fixture, bool bCreate = true);
	static FName CanonicalAttribute(FName Name);
	static bool Validate(const FTSAVLightingShowData& Candidate, FString& Error);
	ATSAVDMXFixture* ResolveFixture(FGuid Id) const;
	TArray<FTSAVFixtureLook> Capture(const TArray<ATSAVDMXFixture*>& Fixtures) const;
	void SetProgrammer(const TArray<ATSAVDMXFixture*>& Fixtures, const TMap<FName, float>& Attributes);
	void SetProgrammerFader(FName Attribute,const TArray<TWeakObjectPtr<ATSAVDMXFixture>>& Fixtures,const FTSAVFader& Gesture);
	bool ApplyPixelMap(const TArray<ATSAVDMXFixture*>& Fixtures,int32 Columns,const FString& ImagePath,FString& Error);
	void ClearProgrammer();
	bool StoreGroup(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures);
	bool StoreFocusMark(const FTSAVFocusMark& Mark);
	bool RemoveFocusMark(FGuid Id);
	bool StoreLightGroup(int32 Number, const FString& Name, const TArray<AActor*>& Lights);
	bool StorePreset(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures, ETSAVLightingStoreScope Scope=ETSAVLightingStoreScope::All);
	bool RecallPreset(int32 Number);
	bool StoreCue(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures, float Fade, float Delay = 0.0f, float Follow = -1.0f, bool bTrack = true, ETSAVLightingStoreScope Scope=ETSAVLightingStoreScope::All);
	/** Live adjustments never write into a scene. Editing is transient and defaults to protected on load. */
	bool IsSceneEditMode() const { return bSceneEditMode; }
	void SetSceneEditMode(bool bValue) { bSceneEditMode=bValue; }
	/** Blind is shared by all console views. Only stored scene changes survive preview. */
	bool IsBlind() const { return Blind.IsValid(); }
	void SetBlind(bool bValue);
	int32 GetLiveCue() const;
	bool GetBlindLiveValues(ATSAVDMXFixture* Fixture, TMap<FName,float>& Out) const;
	void SetSceneLoop(bool bValue);
	static FGuid SceneLightId(AActor* Actor);
	int32 GetStackCount() const { return Data.OtherStacks.Num()+1; }
	int32 GetStackIndex() const { return Data.SelectedStack; }
	FString GetStackName(int32 Index) const;
	TArray<FGuid> GetStackFixtures(int32 Index) const;
	int32 GetStackCue(int32 Index) const;
	bool IsStackPaused(int32 Index) const;
	bool SelectStack(int32 Index);
	bool CreateStack(const FString& Name,const TArray<FGuid>& Fixtures);
	bool EditStack(const FString& Name,const TArray<FGuid>& Fixtures);
	bool DeleteStack();
	void StopAllStacks();
	int32 NextSceneNumber() const;
	float GetFollowRemaining() const;
	bool CaptureScene(int32 Number, const FString& Name, float Fade=1, float Follow=-1, float Delay=0, bool bCaptureHouseLights=false);
	int32 CopyScene(int32 Number);
	bool EditScene(int32 Number, const FString& Name, float Fade, float Follow, float Delay=0);
	bool MoveScene(int32 Number, int32 Direction);
	bool StoreEffect(const FTSAVLightingEffect& Effect);
	/** Replace waves without sampling live output or changing the scene or timeline identity. */
	bool SetSceneWaves(FGuid SceneId, const TArray<FTSAVLightingEffect>& Waves);
	const FTSAVFixtureLook* OutputLook(FGuid Fixture) const {return LastOutput.Find(Fixture);}
	bool DeleteSlot(FName Kind, int32 Number);
	bool Go(int32 Number);
	bool Next();
	bool Previous();
	void Stop();
	void SetPaused(bool bValue) { Player().bPaused = bValue; }
	void SetMaster(float Value);
	void SetBlackout(bool bValue);
	bool StartEffect(int32 Number);
	void StopEffects();
	void Seek(float Seconds);
	void Advance(float DeltaSeconds);
	/** The show timeline owns only stacks it has explicitly triggered. */
	bool TimelineGo(FGuid StackId,FGuid SceneId,float Elapsed,bool bFixed=false);
	void TimelineAdvance(float Seconds,bool bOnlyFixed=false);
	void TimelineRelease();
	void Flush();
	bool BeginRecording(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures, int32 SamplesPerSecond = 30);
	void EndRecording();
	bool PlayRecording(int32 Number);
	void StopRecordingPlayback();
	void SeekRecording(float Seconds);
	bool StoreTimecodeEvent(float Seconds, int32 CueNumber);
	bool DeleteTimecodeEvent(float Seconds);
	bool StoreExecutor(const FTSAVLightingExecutor& Executor);
	bool GoExecutor(int32 Number);
	void StopExecutor(int32 Number);
	void SetExecutorLevel(int32 Number,float Level);
	float GetExecutorLevel(int32 Number) const;
	int32 GetExecutorCue(int32 Number) const;
	void StartTimeline();
	void SetExternalTimecode(bool bEnabled,double OffsetSeconds);
	void FollowExternalTimecode(double Seconds);
	bool IsExternalTimecodeReady() const;
	void StopTimeline() { Player().bTimeline = false; Player().bPaused = true; }
	void SeekTimeline(float Seconds);
	bool IsRecording() const { return bRecording; }
	bool IsPlayingRecording() const { return Player().bRecordingPlayback; }
	bool IsTimelineRunning() const { return Player().bTimeline; }
	float GetRecordingTime() const { return bRecording ? RecordingTime : Player().RecordingPlaybackTime; }
	float GetTimelineTime() const { return Player().TimelineTime; }
	/** Number of scalar attribute samples still available before automatic recording stop. */
	int32 GetRecordingCapacity() const { return FMath::Max(0, 2000000 - RecordedValues); }
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;
	bool SaveShow(const FString& Path) const;
	bool LoadShow(const FString& Path);
	const FTSAVLightingShowData& GetData() const { return Data; }
	int32 GetCurrentCue() const { return Player().CurrentCue; }
	float GetCueTime() const { return Player().CueTime; }
	bool IsPaused() const { return Player().bPaused; }
	float GetMaster() const { return Master; }
	bool IsBlackout() const { return bBlackout; }
	int32 GetRevision() const { return Revision; }
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event Production Planner|Lighting") bool bNetworkOutput = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event Production Planner|Lighting") bool bLoop = false;
protected:
	virtual void PostLoad() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
#if WITH_EDITOR
	virtual void PostEditUndo() override;
#endif
private:
	// Temporary volumetric gain for the tutorial's backlights. Never sent to DMX.
	TMap<TWeakObjectPtr<class USpotLightComponent>,float> WalkOnScattering;
	void ClearWalkOnAir();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	struct FBlindSession;
	TSharedPtr<FBlindSession> Blind;
	void SendBlindNetwork() const;
	static void SendNetwork(ATSAVDMXFixture* Fixture,const TMap<FName,float>& Values);
	void Changed();
	void Touch(ATSAVDMXFixture* Fixture);
	void EvaluateCue();
	bool DispatchCue(int32 Number);
	bool StartScene(const FTSAVLightingCue& Cue);
	// The house is shared by all stacks. Only the most recent explicit recall owns the fade.
	struct FHouseTransition
	{
		int32 StackIndex=INDEX_NONE, Executor=INDEX_NONE;
		FTSAVHouseSettings From, Last;
	};
	TOptional<FHouseTransition> HouseTransition;
	void StartHouseTransition(const FTSAVLightingCue& Cue, int32 Executor=INDEX_NONE);
	void EvaluateHouse(const FTSAVLightingCue& Cue, float Alpha, int32 Executor=INDEX_NONE);
	void RecallPlacements(const FTSAVLightingCue& Cue);
	void KeepLiveEdits();
	TMap<FName,float> LiveValues(AActor* Actor, FGuid Id) const;
	bool bSceneEditMode=false;
	TMap<FGuid,FTSAVFixtureLook> SceneSent;
	TMap<FGuid,TWeakObjectPtr<AActor>> SceneLights;
	void CaptureRecordingFrame();
	void EvaluateRecording();
	void AdvanceTimeline(float DeltaSeconds);
	void AdvanceExecutors(float DeltaSeconds);
	void EvaluateExecutor(int32 Number);
	void OverlayExecutors(FGuid Fixture,TMap<FName,float>& Values) const;
	TMap<FName, float> CurrentBase(ATSAVDMXFixture* Fixture) const;
	TArray<FTSAVFixtureLook> CaptureForStore(const TArray<ATSAVDMXFixture*>& Fixtures,ETSAVLightingStoreScope Scope) const;
	UPROPERTY() FTSAVLightingShowData Data;
	TMap<FGuid, FTSAVFixtureLook> Baseline, Programmer, LastOutput;
	FTSAVLightingRecording RecordingBuffer;
	TArray<FGuid> RecordingFixtures;
	int32 RecordingRate = 30, RecordedValues = 0;
	float RecordingTime = 0;
	bool bRecording = false;
	int32 Revision = 0;
	float Master = 1.0f;
	bool bBlackout = false;
	struct FExecutorPlayback {
		int32 Index=INDEX_NONE;
		float Time=0,Level=1;
		uint64 Serial=0;
		TMap<FGuid,FTSAVFixtureLook> From,To,Values;
	};
	struct FStackPlayer
	{
		int32 CurrentCue = INDEX_NONE, PlayingRecording = INDEX_NONE;
		float CueTime = 0, TimelineTime = 0, RecordingPlaybackTime = 0;
		bool bPaused = false, bTimeline = false, bRecordingPlayback = false, bShowClock = false, bFixedClock = false;
		bool bSceneActive = false, bScenePlaced = false, bSceneAtTarget = false;
		TMap<FGuid, FTSAVFixtureLook> Playback, FadeFrom, FadeTo, RecordedPlayback;
		TArray<FTSAVLightingEffect> RunningSceneEffects;
		TArray<int32> ActiveEffects;
		TMap<int32,double> EffectStarts;
		double EffectTime = 0;
		TMap<int32,FExecutorPlayback> ExecutorPlayback;
		uint64 ExecutorSerial=0;
		bool IsRunning() const { return CurrentCue!=INDEX_NONE || bTimeline || bRecordingPlayback || !ActiveEffects.IsEmpty() || !ExecutorPlayback.IsEmpty(); }
	};
	TArray<FStackPlayer> Players;
	// A fixture has a single output owner. A new GO claims just its fixtures.
	TMap<FGuid,int32> Owners;
	int32 EvaluatingStack = INDEX_NONE;
	int32 PlayerIndex() const { return EvaluatingStack==INDEX_NONE ? Data.SelectedStack : EvaluatingStack; }
	FStackPlayer& Player() { return Players[PlayerIndex()]; }
	const FStackPlayer& Player() const { return Players[PlayerIndex()]; }
	const FStackPlayer* OwnerOf(FGuid Id) const;
	const FTSAVLightingStack& StackAt(int32 Index) const;
	const FTSAVLightingStack& Stack() const { return StackAt(PlayerIndex()); }
	bool Looping() const { return PlayerIndex()==Data.SelectedStack ? bLoop : Stack().bLoop; }
	bool Includes(FGuid Id) const;
	bool StackOptions(FString& Name,const TArray<FGuid>& Ids,int32 Except) const;
	bool AdvanceStack(float DeltaSeconds);
	void AdvancePlayers(float DeltaSeconds,bool bEngineTick);
	void ReleaseStack();
	void ResetPlayers();
};
