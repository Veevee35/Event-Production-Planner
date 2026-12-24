// Copyright TSAV. All Rights Reserved.
#include "TSAVPrevisRuntime.h"
#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVPlayerController.h"
#include "Lighting/TSAVLightingShow.h"
#include "Lighting/TSAVBasicLights.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVEventBuilder.h"

namespace TSAVSceneStackReview
{
	static bool Fail(const TCHAR* Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_SCENES_FAIL %s"),Detail);
		return false;
	}

	static bool VerifyBlind(ATSAVLightingShow* Show, ATSAVDMXFixture* Head, ATSAVDMXFixture* Partner)
	{
		if (!Head || !Partner || Show->IsBlind() || Show->bNetworkOutput) return Fail(TEXT("Blind initial state"));
		const FName Dimmer(TEXT("Dimmer"));
		auto Set=[&](ATSAVDMXFixture* Light,float Value) { Show->SetProgrammer({Light},{{Dimmer,Value}}); };
		auto At=[&](ATSAVDMXFixture* Light,float Value) { return FMath::IsNearlyEqual(Light->GetPreviewChannel(Dimmer),Value,.0002f); };
		auto LiveAt=[&](float Value)
		{
			TMap<FName,float> Live;
			return Show->GetBlindLiveValues(Head,Live) && FMath::IsNearlyEqual(Live.FindRef(Dimmer),Value,.0002f);
		};
		// The other stack also runs cue 1. Its manual override must survive a retrigger on this stack.
		if (!Show->CreateStack(TEXT("Blind partner"),{Show->FixtureId(Partner)})) return Fail(TEXT("Blind partner stack"));
		Set(Partner,.7f);
		if (!Show->CaptureScene(1,TEXT("Partner"),0) || !Show->Go(1)) return Fail(TEXT("Blind partner scene"));
		Set(Partner,.46f);
		if (!Show->CreateStack(TEXT("Blind test"),{Show->FixtureId(Head)})) return Fail(TEXT("Blind stack"));
		Set(Head,.1f);
		if (!Show->CaptureScene(1,TEXT("On air"),0) || !Show->Go(1)) return Fail(TEXT("Blind live scene"));
		Set(Head,.3f);
		Show->Advance(3);
		Show->SetBlind(true);
		if (!Show->IsBlind() || !Show->IsSceneEditMode() || Show->GetLiveCue()!=1 || !LiveAt(.3f))
			return Fail(TEXT("Blind snapshot including programmer"));
		Set(Head,.8f);
		if (!At(Head,.8f) || !LiveAt(.3f) || !Show->CaptureScene(2,TEXT("Later"),0) || !Show->Go(2) ||
			Show->GetCurrentCue()!=2 || Show->GetLiveCue()!=1 || !LiveAt(.3f)) return Fail(TEXT("Blind record and preview"));
		const FVector LivePosition=Head->GetActorLocation();
		Head->SetActorLocation(LivePosition+FVector(0,100,0));
		Set(Head,.4f);
		Show->SetBlind(false);
		if (Show->IsBlind() || Show->IsSceneEditMode() || Show->GetCurrentCue()!=1 || Show->GetCueTime()<3.f ||
			!At(Head,.3f) || !Head->GetActorLocation().Equals(LivePosition) || !Show->Go(2) || !At(Head,.8f))
			return Fail(TEXT("Blind inactive scene saved without taking preview live"));

		if (!Show->Go(1)) return Fail(TEXT("Blind replay live"));
		Set(Head,.3f);
		Show->SetBlind(true);
		Set(Head,.9f);
		if (!Show->CaptureScene(1,TEXT("Revised"),2,-1,.5f) || !Show->Go(2) || !At(Head,.8f) ||
			Show->GetLiveCue()!=1 || !LiveAt(.3f)) return Fail(TEXT("Blind update live and preview another scene"));
		Show->SetBlind(false);
		if (Show->GetCurrentCue()!=1 || !FMath::IsNearlyZero(Show->GetCueTime()) || !At(Head,.3f))
			return Fail(TEXT("Blind retrigger starts at actual output"));
		Show->Advance(.25f);
		if (!At(Head,.3f)) return Fail(TEXT("Blind retrigger pre-wait"));
		Show->Advance(1.25f);
		if (!At(Head,.6f) || !At(Partner,.46f)) return Fail(TEXT("Blind retrigger midpoint and stack isolation"));
		Show->Advance(1);
		if (!At(Head,.9f) || !At(Partner,.46f)) return Fail(TEXT("Blind retrigger saved target"));

		Show->Stop();
		Show->SetSceneEditMode(true);
		Show->SetBlind(true);
		if (Show->GetLiveCue()!=INDEX_NONE || !Show->Go(2) || !At(Head,.8f)) return Fail(TEXT("Blind preview without live cue"));
		Show->SetBlind(false);
		if (!Show->IsSceneEditMode() || Show->GetCurrentCue()!=INDEX_NONE || !At(Head,.9f))
			return Fail(TEXT("Blind restore stopped look and edit preference"));
		// Abandon a saved change through Show Undo while a fade is still running.
		Set(Head,.1f);
		if (!Show->Go(1)) return Fail(TEXT("Blind mid-fade setup"));
		Show->Advance(1.5f);
		const FString Before=Show->CaptureTSAVState();
		Show->SetBlind(true);
		if (!Show->MoveScene(1,1) || !Show->EditStack(TEXT("Renamed in Blind"),Show->GetStackFixtures(Show->GetStackIndex())) ||
			Show->GetLiveCue()!=2 || !Show->RestoreTSAVState(Before) || Show->GetLiveCue()!=1)
			return Fail(TEXT("Blind undo reorder and rename"));
		Set(Head,.85f);
		if (!Show->CaptureScene(1,TEXT("Undo me"),0) || !Show->RestoreTSAVState(Before) ||
			!Show->IsBlind() || !LiveAt(.5f)) return Fail(TEXT("Blind undo isolation"));
		Show->SetBlind(false);
		if (!At(Head,.5f) || !FMath::IsNearlyEqual(Show->GetCueTime(),1.5f)) return Fail(TEXT("Blind undo resumes fade"));
		Show->Advance(1.f);
		if (!At(Head,.9f)) return Fail(TEXT("Blind resumed fade completed"));
		// Include a house transition and exit from a different editing tab.
		auto* House=Show->GetWorld()->GetSubsystem<UTSAVHouseLights>();
		if (!House) return Fail(TEXT("Blind house service"));
		const auto Original=House->GetSettings();
		auto Levels=Original;
		Levels.bEnabled=true; Levels.bBlackout=false; Levels.Master=.2f;
		House->Restore(Levels);
		const int32 LiveStack=Show->GetStackIndex();
		Show->SetBlind(true);
		Levels.Master=.8f; House->Restore(Levels);
		if (!Show->CaptureScene(1,TEXT("House update"),2,-1,0,true) || !Show->SelectStack(LiveStack-1))
			return Fail(TEXT("Blind cross-stack update"));
		Show->SetBlind(false);
		if (Show->GetStackIndex()!=LiveStack-1 || !FMath::IsNearlyEqual(House->GetSettings().Master,.2f))
			return Fail(TEXT("Blind restore actual house levels"));
		Show->Advance(1.f);
		if (!FMath::IsNearlyEqual(House->GetSettings().Master,.5f) || !At(Partner,.46f))
			return Fail(TEXT("Blind house fade across stacks"));
		House->Restore(Original);
		Show->StopAllStacks();
		Show->SelectStack(LiveStack);
		Set(Head,.4f);
		FTSAVLightingExecutor List;
		List.Cues={3,2};
		if (!Show->CaptureScene(3,TEXT("Executor"),0) || !Show->StoreExecutor(List)) return Fail(TEXT("Blind executor setup"));
		Show->ClearProgrammer();
		if (!Show->GoExecutor(1) || !At(Head,.4f)) return Fail(TEXT("Blind executor GO"));
		Show->SetBlind(true);
		Set(Head,.8f);
		if (!Show->CaptureScene(3,TEXT("Executor change"),2)) return Fail(TEXT("Blind executor update"));
		Show->SetBlind(false);
		Show->Advance(1);
		if (Show->GetExecutorCue(1)!=3 || !At(Head,.6f)) return Fail(TEXT("Blind executor replay"));
		Show->StopAllStacks();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SCENE_BLIND_PASS snapshot=1 preview=1 record=1 retrigger=1 delay=1 fade=1 stacks=1 stopped=1 undo=1 reorder=1 house=1 executor=1"));
		return true;
	}

	static bool VerifyStack(UWorld* World)
	{
		FTSAVEventOptions Options;
		Options.bAudio=false; Options.bVideo=false;
		FTSAVEventLayout Layout; FString Message;
		if (!FTSAVEventBuilder::Build(World,Options,Layout,Message)) return Fail(TEXT("Event"));
		auto* Show=ATSAVLightingShow::Find(World,true);
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		TActorIterator<ATSAVDMXFixture> It(World);
		if (!Show || !It || !History || !Project) return Fail(TEXT("Lighting environment"));
		auto* Head=*It;
		const FGuid HeadId=ATSAVLightingShow::FixtureId(Head);
		auto* Spot=Cast<ATSAVBasicSpot>(History->SpawnActorClass(World,ATSAVBasicSpot::StaticClass(),FTransform(FVector(-310,0,280)),
			FText::FromString(TEXT("Stage left special")),ETSAVObjectType::Fixture));
		if (!Spot) return Fail(TEXT("Basic light"));
		const FGuid OriginalSpotId=ATSAVLightingShow::SceneLightId(Spot);
		const FVector Home=Head->GetActorLocation();
		const FRotator Pose(-40.,24.,0.);
		auto Set=[&](FName Key,float Level)
		{
			FDMXNormalizedAttributeValueMap Input;
			Input.Map.Add(FDMXAttributeName(Key),Level); Head->ApplyAttributeValues(Input,true);
		};
		auto At=[&](FName Key,float Level){ return FMath::IsNearlyEqual(Head->GetPreviewChannel(Key),Level,.0002f); };
		Set(TEXT("Dimmer"),.8f); Set(TEXT("Pan"),.22f); Set(TEXT("Tilt"),.63f);
		Set(TEXT("Gobo"),.44f); Set(TEXT("Focus"),.5f); Set(TEXT("Zoom"),.42f);
		Spot->SetActorRotation(Pose); Spot->Set(TEXT("Dimmer"),.7f);
		Head->PreviewEffects.SetNum(6);
		Head->PreviewEffects[4].Wave=TSAVColorWave::DoubleFlick;
		Head->PreviewEffects[4].Depth=.6f;
		Head->PreviewEffects[4].Width=.32f;
		Head->PreviewEffects[4].Accent=FLinearColor(1.f,.15f,.7f);
		if (Show->IsSceneEditMode() || !Show->CaptureScene(1,TEXT("Open"),1,.25f,.5f)) return Fail(TEXT("Add scene"));
		if (Show->NextSceneNumber()!=2 || Show->CaptureScene(1,TEXT("Overwrite"),0) || Show->DeleteSlot(TEXT("Cue"),1)
			|| Show->EditScene(1,TEXT("Rename"),0,-1) || Show->StoreCue(1,TEXT("Partial"),{Head},0)) return Fail(TEXT("Protect existing scene"));
		const float OriginalWarm=Head->GetPreviewChannel(TEXT("ColorAdd_WW"));
		Set(TEXT("ColorAdd_WW"),.55f);
		Head->SetActorLocation(Home+FVector(100,0,0));
		Set(TEXT("Pan"),.67f); Set(TEXT("Dimmer"),.2f); Set(TEXT("Zoom"),.77f);
		Head->PreviewEffects.Reset();
		Spot->Set(TEXT("Dimmer"),.3f); Spot->SetActorRotation(FRotator::ZeroRotator);
		if (!Show->CaptureScene(2,TEXT("Verse"),0.f) || Show->MoveScene(2,-1) || !Show->Next()) return Fail(TEXT("Add and GO"));
		if (!FMath::IsNearlyEqual(Show->GetFollowRemaining(),1.75f)) return Fail(TEXT("Follow timer"));
		Show->Advance(.25f);
		if (!At(TEXT("Dimmer"),.2f) || Head->GetActorLocation().Equals(Home)) return Fail(TEXT("Pre-wait"));
		Show->Advance(.75f);
		if (!At(TEXT("Dimmer"),.5f) || !FMath::IsNearlyEqual(Spot->Read(TEXT("Dimmer")),.5f) ||
			!Spot->GetActorRotation().Equals(Pose,.01) || !Head->GetActorLocation().Equals(Home)) return Fail(TEXT("Transition and mount"));
		Set(TEXT("Focus"),.95f); Show->Advance(.55f);
		if (!At(TEXT("Focus"),.95f) || !At(TEXT("ColorAdd_WW"),OriginalWarm) || !At(TEXT("Dimmer"),.8f) || !At(TEXT("Pan"),.22f) || !At(TEXT("Tilt"),.63f) ||
			Head->PreviewEffects.Num()!=6 || Head->PreviewEffects[4].Wave!=TSAVColorWave::DoubleFlick || Show->GetCurrentCue()!=1) return Fail(TEXT("Manual channel during fade"));
		Show->SetPaused(true); Show->Advance(5.f);
		if (Show->GetCurrentCue()!=1) return Fail(TEXT("Pause"));
		Show->SetPaused(false); Show->Advance(.3f);
		if (Show->GetCurrentCue()!=2 || !At(TEXT("ColorAdd_WW"),.55f) || !At(TEXT("Dimmer"),.2f) || !At(TEXT("Pan"),.67f) || !Head->PreviewEffects.IsEmpty() ||
			!FMath::IsNearlyEqual(Show->GetCueTime(),.1f,.0001f)) return Fail(TEXT("Follow after fade and hold"));
		Set(TEXT("Pan"),.31f); Spot->Set(TEXT("Dimmer"),.91f);
		Head->SetActorLocation(Home+FVector(200,0,0)); Show->Advance(3);
		if (!At(TEXT("Pan"),.31f) || !FMath::IsNearlyEqual(Spot->Read(TEXT("Dimmer")),.91f) ||
			!Head->GetActorLocation().Equals(Home+FVector(200,0,0))) return Fail(TEXT("Manual override during hold"));
		Show->SetBlackout(true); Show->SetBlackout(false);
		if (!At(TEXT("Pan"),.31f) || !FMath::IsNearlyEqual(Spot->Read(TEXT("Dimmer")),.91f)) return Fail(TEXT("Live changes with blackout"));
		if (!Show->Go(2) || !At(TEXT("Pan"),.67f) || !Head->GetActorLocation().Equals(Home+FVector(100,0,0))) return Fail(TEXT("Replay original"));
		Show->SetSceneEditMode(true);
		Set(TEXT("Pan"),.45f);
		if (!Show->CaptureScene(2,TEXT("New verse"),0) || !Show->EditScene(1,TEXT("Entrance"),.25f,-1) ||
			!Show->StoreTimecodeEvent(3,1) || !Show->MoveScene(1,1) || Show->GetData().Timecode[0].CueNumber!=2 ||
			!Show->MoveScene(2,-1) || Show->GetData().Timecode[0].CueNumber!=1) return Fail(TEXT("Edit, reorder, timecode"));
		if (!Show->Go(2) || !At(TEXT("Pan"),.45f) || !Show->Previous()) return Fail(TEXT("Updated value or back"));
		Show->Advance(1);
		if (!At(TEXT("Pan"),.22f) || !At(TEXT("Zoom"),.42f) || !At(TEXT("Gobo"),.44f) || !At(TEXT("Focus"),.5f))
			return Fail(TEXT("Beam and position recall"));
		Show->SetSceneLoop(true);
		Show->Stop();
		if (Show->GetCurrentCue()!=INDEX_NONE || !At(TEXT("Pan"),.22f)) return Fail(TEXT("Stop holds look"));
		const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SceneStackQA.tsav"));
		if (!Project->SaveProject(Path) || !Project->LoadProject(Path)) return Fail(TEXT("Save and reopen"));
		Show=ATSAVLightingShow::Find(World,false);
		if (!Show || Show->IsSceneEditMode() || Show->GetData().Cues.Num()!=2 || !Show->bLoop || Show->bNetworkOutput ||
			Show->GetCurrentCue()!=INDEX_NONE || !Show->Go(2)) return Fail(TEXT("Restore protected stack"));
		Head=Show->ResolveFixture(HeadId);
		if (!Head || !At(TEXT("Pan"),.45f) || !Show->Next()) return Fail(TEXT("Reload look and loop"));
		Show->Advance(.5f);
		if (!At(TEXT("Pan"),.22f) || Head->PreviewEffects.Num()!=6 || !FMath::IsNearlyEqual(Head->PreviewEffects[4].Depth,.6f) ||
			Head->PreviewEffects[4].Wave!=TSAVColorWave::DoubleFlick || !FMath::IsNearlyEqual(Head->PreviewEffects[4].Width,.32f) ||
			!Head->PreviewEffects[4].Accent.Equals(FLinearColor(1.f,.15f,.7f)))
			return Fail(TEXT("Reload effects"));
		Show->SetSceneEditMode(true);
		if (!Show->DeleteSlot(TEXT("Cue"),1) || !Show->GetData().Timecode.IsEmpty()) return Fail(TEXT("Remove scene"));
		Show->SetSceneEditMode(false);
		if (!Show->StoreCue(3,TEXT("Tracked"),{Head},0) || !Show->Go(3) || !At(TEXT("Pan"),.22f)) return Fail(TEXT("Tracked legacy cue"));
		Spot=nullptr;
		for (TActorIterator<ATSAVBasicSpot> Sp(World); Sp; ++Sp)
			if (ATSAVLightingShow::SceneLightId(*Sp)==OriginalSpotId) Spot=*Sp;
		if (!Spot) return Fail(TEXT("Reopen basic light"));
		// Two independently timed stacks, each using slots 1 and 2. Keep the legacy Main stack intact.
		Show->Stop();
		const FGuid SpotId=ATSAVLightingShow::SceneLightId(Spot);
		if (Show->GetStackCount()!=1 || Show->GetStackName(0)!=TEXT("Main") || !SpotId.IsValid()
			|| Show->CreateStack(TEXT("main"),{HeadId}) || Show->CreateStack(TEXT("Bad"),{HeadId,HeadId})
			|| !Show->CreateStack(TEXT("Movers"),{HeadId}) || Show->GetStackIndex()!=1 || Show->bLoop
			|| Show->DeleteStack() || Show->EditStack(TEXT("Renamed"),{})) return Fail(TEXT("Create protected stack"));
		Set(TEXT("Dimmer"),.1f);
		if (!Show->CaptureScene(1,TEXT("Fade down"),1,.25f) || Show->GetData().Cues[0].Values.Num()!=1
			|| Show->GetData().Cues[0].Values[0].FixtureId!=HeadId) return Fail(TEXT("Scope movers"));
		Set(TEXT("Dimmer"),.9f);
		if (!Show->CaptureScene(2,TEXT("Up"),0) || !Show->StoreTimecodeEvent(5,2)
			|| !Show->Go(1) || !Show->CreateStack(TEXT("Specials"),{SpotId})) return Fail(TEXT("Start movers"));
		Spot->Set(TEXT("Dimmer"),.2f);
		if (!Show->CaptureScene(1,TEXT("Low"),.5f,.25f) || Show->GetData().Cues[0].Placements.Num()!=1
			|| Show->GetData().Cues[0].Placements[0].FixtureId!=SpotId || !Show->GetData().Timecode.IsEmpty())
			return Fail(TEXT("Scope specials"));
		Spot->Set(TEXT("Dimmer"),.8f);
		if (!Show->CaptureScene(2,TEXT("High"),0) || !Show->Go(1)) return Fail(TEXT("Start specials"));
		Show->Advance(.25f);
		if (!At(TEXT("Dimmer"),.7f) || !FMath::IsNearlyEqual(Spot->Read(TEXT("Dimmer")),.5f,.0002f))
			return Fail(TEXT("Both stacks fade"));
		if (!Show->SelectStack(1)) return Fail(TEXT("Select movers"));
		Show->SetPaused(true);
		Set(TEXT("Zoom"),.18f);
		Show->Advance(.6f);
		if (!Show->IsStackPaused(1) || Show->GetStackCue(1)!=1 || Show->GetStackCue(2)!=2 ||
			!At(TEXT("Dimmer"),.7f) || !At(TEXT("Zoom"),.18f) || !FMath::IsNearlyEqual(Spot->Read(TEXT("Dimmer")),.8f,.0002f))
			return Fail(TEXT("Independent pause, manual control and auto-follow"));
		Show->SetPaused(false);
		Show->SelectStack(2);
		Show->Stop();
		Show->Advance(1.1f);
		if (Show->GetStackCue(1)!=2 || Show->GetStackCue(2)!=INDEX_NONE || !At(TEXT("Dimmer"),.9f))
			return Fail(TEXT("Stop only one stack"));
		Show->SetSceneEditMode(true);
		if (!Show->EditStack(TEXT("Solo"),{SpotId}) || !Show->SelectStack(1) || Show->IsSceneEditMode()
			|| !Project->SaveProject(Path) || !Project->LoadProject(Path)) return Fail(TEXT("Save stacked project"));
		Show=ATSAVLightingShow::Find(World,false);
		if (!Show || Show->GetStackCount()!=3 || Show->GetStackIndex()!=1 || Show->GetStackName(2)!=TEXT("Solo")
			|| Show->GetStackCue(1)!=INDEX_NONE || Show->GetData().Timecode.Num()!=1
			|| Show->GetStackFixtures(2)!=TArray<FGuid>{SpotId} || Show->GetData().Cues.Num()!=2)
			return Fail(TEXT("Reopen independent stacks"));
		Head=Show->ResolveFixture(HeadId);
		if (!Head || !Show->Go(2) || !Show->SelectStack(0) || !Show->bLoop || !Show->Go(2)
			|| !At(TEXT("Dimmer"),.2f) || !Show->SelectStack(1) || !Show->Go(2))
			return Fail(TEXT("Latest GO owns shared lights"));
		Show->Advance(.2f);
		if (!At(TEXT("Dimmer"),.9f)) return Fail(TEXT("Prior stack cannot reclaim without GO"));
		const FString BeforeDelete=Show->CaptureTSAVState();
		Show->SetSceneEditMode(true);
		if (!Show->DeleteStack() || Show->GetStackCount()!=2 || Show->GetStackName(1)!=TEXT("Solo")
			|| !Show->RestoreTSAVState(BeforeDelete) || Show->GetStackCount()!=3 || Show->IsSceneEditMode() ||
			!Show->Go(1) || !Show->SelectStack(2) || !Show->Go(1)) return Fail(TEXT("Delete and undo"));
		Show->StopAllStacks();
		if (Show->GetStackCue(1)!=INDEX_NONE || Show->GetStackCue(2)!=INDEX_NONE) return Fail(TEXT("Stop all stacks"));
		// The advanced console and the scene recorder use the same one-step-per-beat chase.
		ATSAVDMXFixture* Partner=nullptr;
		for (TActorIterator<ATSAVDMXFixture> Other(World); Other; ++Other)
			if (*Other!=Head && !Other->IsShowAccessory()) {Partner=*Other; break;}
		if (!Partner) return Fail(TEXT("Chase partner"));
		const FGuid PartnerId=ATSAVLightingShow::FixtureId(Partner);
		if (!Show->CreateStack(TEXT("Chase"),{HeadId,PartnerId})) return Fail(TEXT("Chase stack"));
		FTSAVLightingEffect Fx;
		Fx.Fixtures={HeadId,PartnerId}; Fx.ChaseDirection=1; Fx.PeriodSeconds=60.f/2500.f;
		const auto ChaseAt=[&](float First,float Second)
		{
			return At(TEXT("Dimmer"),First) && FMath::IsNearlyEqual(Partner->GetPreviewChannel(TEXT("Dimmer")),Second,.0002f);
		};
		Show->ClearProgrammer();
		if (!Show->StoreEffect(Fx) || !Show->StartEffect(1)) return Fail(TEXT("Start chase"));
		Show->Advance(.012f);
		if (!ChaseAt(1,0)) return Fail(TEXT("First chase beat"));
		Show->Advance(.024f);
		if (!ChaseAt(0,1)) return Fail(TEXT("Second chase beat at 2500 BPM"));
		Fx.ChaseDirection=-1;
		if (!Show->StoreEffect(Fx) || !Show->StartEffect(1)) return Fail(TEXT("Reverse chase"));
		Show->Advance(.012f);
		if (!ChaseAt(0,1) || !Show->CaptureScene(1,TEXT("Reverse at 2500"),0))
			return Fail(TEXT("Reverse and capture chase"));
		const FString SavedFx=Show->CaptureTSAVState();
		if (!Show->RestoreTSAVState(SavedFx) || !Show->Go(1)) return Fail(TEXT("Restore chase"));
		Show->Advance(.012f);
		if (!ChaseAt(0,1)) return Fail(TEXT("Scene chase first beat"));
		Show->Advance(.024f);
		if (!ChaseAt(1,0)) return Fail(TEXT("Scene chase second beat"));
		Fx.ChaseDirection=2;
		if (Show->StoreEffect(Fx)) return Fail(TEXT("Invalid chase direction accepted"));
		Show->StopAllStacks();
		auto* House=World->GetSubsystem<UTSAVHouseLights>();
		if (!House) return Fail(TEXT("House service"));
		const auto Original=House->GetSettings();
		auto Doors=Original;
		Doors.Resize(2,2); Doors.bEnabled=true; Doors.bBlackout=false; Doors.Master=.75f;
		Doors.Zones[0].Name=TEXT("Near left"); Doors.Zones[0].Level=.5f; Doors.Zones[0].Kelvin=4400.f;
		House->Restore(Doors);
		if (!Show->Go(1) || House->GetSettings()!=Doors || Show->GetData().Cues[0].HouseLights ||
			!Show->CaptureScene(2,TEXT("Doors"),1,-1,.25f,true) || Show->CopyScene(2)!=3)
			return Fail(TEXT("Optional house capture and legacy recall"));
		auto Dark=Doors;
		Dark.bBlackout=true;
		Dark.Master=.25f; Dark.Zones[0].Kelvin=3200.f; Dark.Zones[0].Level=1;
		House->Restore(Dark);
		Show->SetSceneEditMode(true);
		if (!Show->CaptureScene(2,TEXT("Dark"),0,-1,0,true) || !Show->GetData().Cues[2].HouseLights ||
			Show->GetData().Cues[2].HouseLights.GetValue()!=Doors || !Project->SaveProject(Path) || !Project->LoadProject(Path))
			return Fail(TEXT("Independent copied house state and project save"));
		Show=ATSAVLightingShow::Find(World);
		if (!Show || !Show->Go(3) || House->GetSettings()!=Dark) return Fail(TEXT("Reopen and pre-wait"));
		Show->Advance(.75f);
		const auto Mid=House->GetSettings();
		if (Mid.bBlackout || !Mid.bEnabled || !FMath::IsNearlyEqual(Mid.Master,.375f) ||
			Mid.Zones.Num()!=4 || Mid.Zones[0].Kelvin!=3800 || !FMath::IsNearlyEqual(Mid.Zones[0].Level,.75f))
			return Fail(TEXT("House fade and color temperature"));
		Show->SetPaused(true); Show->Advance(1);
		if (House->GetSettings()!=Mid) return Fail(TEXT("Pause house fade"));
		Show->Seek(0);
		if (House->GetSettings()!=Dark) return Fail(TEXT("Rewind house fade to pre-wait"));
		Show->Seek(.75f);
		if (House->GetSettings()!=Mid) return Fail(TEXT("Seek through house fade"));
		Show->SetPaused(false); Show->Advance(.5f);
		if (House->GetSettings()!=Doors) return Fail(TEXT("Recall full grid"));
		House->Restore(Original); Show->Advance(1);
		if (House->GetSettings()!=Original || !Show->Go(2) || House->GetSettings()!=Dark) return Fail(TEXT("Manual override and instant blackout"));
		const auto HouseStack=Show->GetStackIndex();
		if (!Show->Go(3) || !Show->SelectStack(0) || !Show->CaptureScene(Show->NextSceneNumber(),TEXT("Late GO"),0,-1,0,true) ||
			!Show->Go(Show->GetData().Cues.Last().Number)) return Fail(TEXT("House transfer"));
		Show->Advance(2);
		if (House->GetSettings()!=Dark || !Show->SelectStack(HouseStack) || !Show->Go(3)) return Fail(TEXT("Latest house GO wins"));
		Show->Advance(.5f);
		House->Restore(Original); Show->Advance(1);
		if (House->GetSettings()!=Original) return Fail(TEXT("Live house override"));
		Show->StopAllStacks();
		if (!VerifyBlind(Show,Show->ResolveFixture(HeadId),Show->ResolveFixture(PartnerId))) return false;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SCENE_HOUSE_PASS copy=1 fade=1 delay=1 blackout=1 manual=1 persisted=1 ownership=1 seek=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SCENES_PASS chase2500=1 stacks=3 independent=1 overlap=1 stackundo=1 protection=1 manual=1 fade=1 follow=1 effects=1 reorder=1 pose=1 basic=1 persistence=1 white=1 legacy=1"));
		return true;
	}

	// The walkthrough is a real event generated with the normal builder and scene controls.
	// Refresh the packaged example with this command when fixture definitions change.
	static bool MakePractice(UWorld* World)
	{
		FTSAVEventOptions Options; Options.bAdvanced=true; Options.Guests=96;
		Options.Rig.bPerimeter=true; Options.Rig.UplightCount=16;
		FTSAVEventLayout Layout; FString Message;
		if (!FTSAVEventBuilder::Build(World,Options,Layout,Message)) return Fail(*Message);
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		auto* Show=ATSAVLightingShow::Find(World,true);
		if (!Show || !Project) return Fail(TEXT("Practice scene initialization"));
		Project->SetProjectName(TEXT("Scene Stack Practice"));
		if (auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController())) PC->ViewFrom(Layout.ViewLocation,Layout.ViewTarget);
		struct FPracticeLook
		{
			const TCHAR* Name;
			float Fade,Follow,Key,Accent,Wall;
			FLinearColor KeyColor,AccentColor,WallA,WallB;
		};
		const FLinearColor Amber(1,.42f,.095f), Gold(1,.69f,.32f), White(1,.84f,.7f), Blue(.04f,.24f,1),
			Indigo(.22f,.045f,1), Cyan(.025f,.78f,1), Teal(.02f,.9f,.62f), Violet(.63f,.08f,1);
		const FPracticeLook Looks[]={
			{TEXT("Doors open"),1.5f,-1,.13f,.27f,.42f,Gold,Teal,Cyan,Blue},
			{TEXT("Walk on"),.5f,8,.28f,.55f,.6f,White,Gold,Amber,Violet},
			{TEXT("Opening remarks"),1.5f,-1,.24f,.2f,.25f,White,Blue,Blue,Indigo},
			{TEXT("Audience Q&A"),1,-1,.2f,.19f,.45f,White,Teal,Gold,Amber},
			{TEXT("Walk out"),2,-1,.16f,.46f,.5f,Gold,Violet,Violet,Cyan}
		};
		TArray<ATSAVDMXFixture*> Front,Back,Wall;
		for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
			if (const auto* Tag=It->FindComponentByClass<UTSAVSceneObjectComponent>())
			{
				const FString Label=Tag->DisplayName.ToString();
				(Label.StartsWith(TEXT("Uplight "))?Wall:Label.StartsWith(TEXT("Front "))?Front:Back).Add(*It);
			}
		if (Front.Num()!=4 || Back.Num()!=4 || Wall.Num()!=16) return Fail(TEXT("Practice rig"));
		// The builder assigns the numbered uplights in patch order.
		Wall.Sort([](const ATSAVDMXFixture& A,const ATSAVDMXFixture& B)
		{
			const auto Order=[](const ATSAVDMXFixture& Light){
				return FCString::Atoi(*Light.FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString().RightChop(8));
			};
			return Order(A)<Order(B);
		});
		TArray<FGuid> StageIds,WallIds;
		for (auto* Light : Front) StageIds.Add(Show->FixtureId(Light));
		for (auto* Light : Back) StageIds.Add(Show->FixtureId(Light));
		for (auto* Light : Wall) WallIds.Add(Show->FixtureId(Light));
		Show->SetSceneEditMode(true);
		if (!Show->EditStack(TEXT("Stage"),StageIds)) return Fail(TEXT("Practice stage"));
		Show->SetSceneEditMode(false);
		Show->StoreGroup(1,TEXT("Front wash"),Front); Show->StoreGroup(2,TEXT("Upstage"),Back); Show->StoreGroup(3,TEXT("Room perimeter"),Wall);
		for (int32 I=0; I<5; ++I)
		{
			const auto& Look=Looks[I];
			auto Paint=[](ATSAVDMXFixture* Fixture,float Level,FLinearColor Color,float Zoom)
			{
				Fixture->PreviewEffects.Reset();
				Fixture->ApplyNormalizedDMX(Fixture->GetPreviewChannel(TEXT("Pan")),Fixture->GetPreviewChannel(TEXT("Tilt")),Level,Color,Zoom);
			};
			for (auto* Light : Front) Paint(Light,Look.Key,Look.KeyColor,.35f);
			for (auto* Light : Back) Paint(Light,Look.Accent,Look.AccentColor,I==1?.67f:.49f);
			if (!Show->CaptureScene(I+1,Look.Name,Look.Fade,Look.Follow)) return Fail(TEXT("Practice capture"));
		}
		if (!Show->Go(1)) return Fail(TEXT("First scene"));
		Show->Advance(2); Show->Stop();
		if (!Show->CreateStack(TEXT("Perimeter"),WallIds)) return Fail(TEXT("Practice perimeter"));
		for (int32 I=0; I<3; ++I)
		{
			for (auto* Light : Wall)
			{
				Light->PreviewEffects.Reset();
				Light->ApplyNormalizedDMX(Light->GetPreviewChannel(TEXT("Pan")),Light->GetPreviewChannel(TEXT("Tilt")),.2f,I==0?Blue:I==1?Amber:Cyan,.48f);
			}
			if (I==2)
			{
				FTSAVLightingEffect Fx;
				Fx.Name=TEXT("Chase 120 BPM"); Fx.Fixtures=WallIds; Fx.ChaseDirection=1; Fx.PeriodSeconds=.5f;
				Fx.Minimum=.12f; Fx.Maximum=.42f;
				if (!Show->StoreEffect(Fx) || !Show->StartEffect(1)) return Fail(TEXT("Practice chase"));
			}
			if (!Show->CaptureScene(I+1,I==0?TEXT("Blue wash"):I==1?TEXT("Amber wash"):TEXT("Chase 120 BPM"),I==2?0.f:1.f))
				return Fail(TEXT("Practice perimeter capture"));
		}
		if (!Show->Go(1)) return Fail(TEXT("Initial wash"));
		Show->Advance(2); Show->Stop(); Show->SelectStack(0);
		const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Scene-Stack-Practice.tsav"));
		if (!Project->SaveProject(Path) || !Project->LoadProject(Path)) return Fail(TEXT("Practice save/load"));
		Show=ATSAVLightingShow::Find(World,false);
		if (!Show || Show->GetData().Cues.Num()!=5 || Show->GetData().Groups.Num()!=3 || Show->IsSceneEditMode() ||
			Show->bNetworkOutput || !Show->Go(2)) return Fail(TEXT("Practice recall"));
		if (Show->GetStackCount()!=2 || Show->GetStackIndex()!=0 || Show->GetData().Cues[0].Values.Num()!=8 ||
			!Show->SelectStack(1) || Show->GetData().Cues.Num()!=3 || !Show->Go(3) || !Show->SelectStack(0))
			return Fail(TEXT("Practice stack playback"));
		Show->Advance(9);
		if (Show->GetCurrentCue()!=3 || !Show->Go(4) || !Show->Go(5) || !Show->Go(1)) return Fail(TEXT("Practice follow"));
		Show->Advance(.25f);
		const auto* First=Show->ResolveFixture(WallIds[2]);
		if (Show->GetStackCue(1)!=3 || !First || !FMath::IsNearlyEqual(First->GetPreviewChannel(TEXT("Dimmer")),.42f,.001f))
			return Fail(TEXT("Practice independent chase"));
		if(!Project->OpenLightingPractice()||!Project->GetCurrentProjectPath().IsEmpty()||!Project->IsDirty())return Fail(TEXT("Practice template isolation"));
		Show=ATSAVLightingShow::Find(World,false);
		if(!Show||Show->GetData().Cues.Num()!=5||Show->IsSceneEditMode()||Show->bNetworkOutput||!Show->Go(2))return Fail(TEXT("Shipped practice playback"));
		Show->Advance(9);
		if(Show->GetCurrentCue()!=3)return Fail(TEXT("Shipped auto follow"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PRACTICE_PASS fixtures=24 groups=3 scenes=8 stacks=2 chase=1 file=%s"),*Path);
		return true;
	}

	static FAutoConsoleCommand Practice(TEXT("tsav.PracticeScenesAndQuit"),TEXT("Generate and exercise the first-show practice file."),
		FConsoleCommandDelegate::CreateLambda([]()
	{
		if (GIsEditor || !FApp::IsUnattended()) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			auto* World=GEngine && GEngine->GameViewport?GEngine->GameViewport->GetWorld():nullptr;
			if (!World || !World->HasBegunPlay() || !World->GetFirstPlayerController()) return true;
			MakePractice(World);
			FPlatformMisc::RequestExit(false);
			return false;
		}),.1f);
	}));

	static FAutoConsoleCommand Check(TEXT("tsav.ValidateScenesAndQuit"),TEXT("Check protected scenes, live overrides, placement recall and follow playback."),
		FConsoleCommandDelegate::CreateLambda([]()
	{
		if (GIsEditor || !FApp::IsUnattended()) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			auto* World=GEngine && GEngine->GameViewport?GEngine->GameViewport->GetWorld():nullptr;
			if (!World || !World->HasBegunPlay() || !World->GetFirstPlayerController()) return true;
			VerifyStack(World);
			FPlatformMisc::RequestExit(false);
			return false;
		}),.1f);
	}));
}
#endif
