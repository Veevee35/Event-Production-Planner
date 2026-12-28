// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Lighting/TSAVBeat.h"
#include "Lighting/TSAVFader.h"
class ATSAVLightingShow;
class ATSAVDMXFixture;
class SVerticalBox;
class UWorld;
class SScrollBox;
class SEditableTextBox;
struct FTSAVLightingCue;

/** The same native show console in Unreal Editor and the packaged application. */
class TSAVPREVISRUNTIME_API STSAVLightingShowPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STSAVLightingShowPanel) {}
		SLATE_ARGUMENT(UWorld*, World)
		SLATE_EVENT(FSimpleDelegate, OnClose)
		SLATE_EVENT(FSimpleDelegate, GuideBack)
		SLATE_EVENT(FSimpleDelegate, GuideNext)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	virtual ~STSAVLightingShowPanel() override;
#if !UE_BUILD_SHIPPING
	bool PrepareStackPreview(int32 Step);
	bool CheckLightingGuide(int32 Step);
#endif
	void SelectFixtures(const TArray<ATSAVDMXFixture*>& Fixtures);
	virtual void Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime) override;
private:
	ATSAVLightingShow* Show(bool bCreate = true) const;
	TArray<ATSAVDMXFixture*> Selection() const;
	void RefreshFixtures();
	void RefreshSlots();
	void RebuildRawFaders();
	void RefreshReadout(FName BeginDrag=NAME_None);
	void MoveFader(FName Attribute,float Position);
	void EndFader(FName Attribute);
	void SelectUplights();
	TSharedRef<SWidget> ShowHeader(FSimpleDelegate Close);
	TSharedRef<SWidget> SceneStack();
	TSharedRef<SWidget> SceneRecorder();
	TSharedRef<SWidget> GuideHeader();
	TSharedRef<SWidget> WalkOnEditor();
	TSharedRef<SWidget> GuideTarget(int32 Step, TSharedRef<SWidget> Control);
	void EnterGuideStep(int32 Step);
	void AcceptGuideStep(int32 Step);
	void FinishGuide(bool bForward);
	void LoadWalkOn();
	void WriteWalkOn();
	bool IsWalkOnDraft() const;
	FSimpleDelegate GuideBack,GuideNext,GuideClose;
	int32 GuideStep=INDEX_NONE;
	bool bGuideDone=false, bWarmChase=false, bSweep=true;
	float WalkBPM=120.f;
	TSharedPtr<SScrollBox> DraftScroll;
	TSharedPtr<class SCheckBox> EditModeBox;
	TWeakPtr<class SButton> ChaseChoice, ChaseSave, WalkEdit;
	TMap<int32,TWeakPtr<class SButton>> GuideSceneButtons;
	TArray<FGuid> ChaseStrip;
	TSharedRef<SWidget> StackBar();
	void RebuildStackTabs();
	void SwitchStack(int32 Index);
	void OpenStackEditor(bool bNew);
	void CloseStackEditor();
	void SaveStackEditor();
	void DeleteEditedStack();
	TSharedPtr<SScrollBox> StackTabs;
	TSharedPtr<SVerticalBox> StackEditor;
	TSharedPtr<SEditableTextBox> StackNameBox;
	TSet<FGuid> StackFixtureIds;
	bool bStackAll = false, bCreatingStack = false, bStackDeleteArmed = false;
	int32 StackEditIndex = INDEX_NONE;
	void RebuildStack();
	bool CanEdit() const;
	void SetEdit(bool bEdit);
	void SetDraft(int32 Number);
	void CaptureDraft(bool bReplace);
	void CopyScene(int32 Number);
	void ChangeDraft(int32 Direction);
	void DeleteDraft();
	void PlayScene(int32 Number);
	void StepScene(bool bNext);
	const FTSAVLightingCue* Cue(int32 Number) const;
	FText NowPlaying() const;
	FText PlayTiming() const;
	TSharedPtr<SVerticalBox> StackRows;
	TSharedPtr<SScrollBox> StackList;
	TSharedPtr<SEditableTextBox> SceneNameBox;
	int32 DraftNumber = INDEX_NONE;
	FString SceneName;
	float SceneFade = 1.f, SceneHold = 2.f, SceneDelay = 0.f;
	bool bAutoFollow = false, bAdvanced = false, bDeleteArmed = false;
	bool bCaptureHouseLights = false;
	bool bWasEditing = false, bWasBlind = false;
	int32 ShownCue = INDEX_NONE;
	TMap<int32,TWeakPtr<SWidget>> SceneLinks;
	TSharedRef<SWidget> Fader(FName Attribute);
	TSharedRef<SWidget> SlotSection(FName Kind, const FString& Title);
	TSharedRef<SWidget> TransportSection();
	TSharedRef<SWidget> ExecutorSection();
	void Store(FName Kind);
	void Recall(FName Kind);
	void Delete(FName Kind);
	void PatchSelection();
	void Remember(ATSAVLightingShow* Target, const FString& Before, bool bSuccess);
	void UndoShow(bool bRedo);
	void Status(const FString& Message, bool bSuccess = true);
	TWeakObjectPtr<UWorld> World;
	TSet<FGuid> Selected;
	TMap<FName, float> FaderValues;
	TMap<FName,FName> FaderKeys;
	TSet<FName> MixedFaders;
	TArray<TWeakObjectPtr<ATSAVDMXFixture>> DragFixtures;
	FName DragAttribute;
	FTSAVFader Drag;
	TMap<FName, int32> SlotNumbers;
	TMap<FName, TSharedPtr<SVerticalBox>> SlotLists;
	TSharedPtr<SVerticalBox> FixtureRows, RawFaders;
	FString FixtureSignature, RawSignature, SlotName, FilePath;
	FString StatusMessage;
	bool bStatusOK = true;
	int32 LastRevision = -1;
	TWeakObjectPtr<ATSAVLightingShow> LastShow;
	int32 Universe = 1, Address = 1;
	float Fade = 1.0f, Delay = 0.0f, Follow = -1.0f, SeekSeconds = 0.0f;
	bool bTrack = true;
	FString EffectAttribute = TEXT("Dimmer");
	int32 Wave = 0;
	int32 ChaseDirection = 0;
	FTSAVTapTempo EffectTap;
	TSharedRef<SWidget> EffectTempoControls();
	float Period = 2.0f, Minimum = 0.0f, Maximum = 1.0f, Spread = 1.0f;
	float RefreshTime = 0.0f;
	float TransportSeconds = 0.0f;
	int32 RecordRate = 30;
	TSharedPtr<SVerticalBox> TimelineRows;
	TArray<FString> UndoStates, RedoStates;
	FString ExecutorCues=TEXT("1"), RecordingBeforeState;
	bool bExecutorLoop=false;
	uint8 StoreScope=0;
	FString PixelMapPath;
	int32 PixelMapColumns=1;
	float TimecodeOffset=0;
};
