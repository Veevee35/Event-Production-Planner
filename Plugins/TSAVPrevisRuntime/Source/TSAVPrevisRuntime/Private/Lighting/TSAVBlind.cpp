// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVLightingShow.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Lighting/TSAVBasicLights.h"
#include "EngineUtils.h"
#include "Library/DMXEntityFixturePatch.h"

// The editor keeps working on the real actors and stored show. Only playback state
// is put aside, so a save, undo, or preview GO cannot mutate the held output.
struct ATSAVLightingShow::FBlindSession
{
	struct FLight
	{
		FTSAVFixturePlayback Playback;
		TMap<FName,float> Frame;
		TWeakObjectPtr<UDMXEntityFixturePatch> Patch;
		int32 Universe=0, Address=0, Mode=0;
	};
	TMap<TWeakObjectPtr<ATSAVDMXFixture>,FLight> Fixtures;
	TMap<TWeakObjectPtr<ATSAVBasicLight>,TMap<FName,float>> Basic;
	TMap<TWeakObjectPtr<AActor>,FTransform> Poses;
	TOptional<FTSAVHouseSettings> House;
	TOptional<FHouseTransition> HouseFade;
	TArray<FStackPlayer> States;
	TArray<FGuid> StackIds;
	TMap<int32,FTSAVLightingCue> Cues;
	TMap<int32,TMap<int32,FTSAVLightingCue>> ExecutorCues;
	TMap<FGuid,int32> Owners;
	TMap<FGuid,FTSAVFixtureLook> Baseline, Programmer, LastOutput, Sent;
	TMap<FGuid,TWeakObjectPtr<AActor>> Lights;
	bool bEdit=false, bBlackout=false;
	float Master=1;
};

void ATSAVLightingShow::TimelineRelease()
{
	if (Blind)
	{
		for (auto& Held : Blind->States) if (Held.bShowClock)
		{
			Held.bShowClock=false;
			Held.bPaused=true;
		}
	}
	for (int32 I=0; I<Players.Num(); ++I)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,I);
		if (Player().bShowClock) ReleaseStack();
	}
}

int32 ATSAVLightingShow::GetLiveCue() const
{
	if (!Blind) return GetCurrentCue();
	const auto* Held=Blind->Cues.Find(Blind->StackIds.IndexOfByKey(Data.StackId));
	if (!Held) return INDEX_NONE;
	const auto* Cue=Data.Cues.FindByPredicate([Held](const auto& Item){return Item.SceneId==Held->SceneId;});
	return Cue ? Cue->Number : INDEX_NONE;
}

bool ATSAVLightingShow::GetBlindLiveValues(ATSAVDMXFixture* Fixture,TMap<FName,float>& Out) const
{
	Out.Reset();
	if (!Blind || !IsValid(Fixture)) return false;
	const auto* Held=Blind->Fixtures.Find(Fixture);
	if (!Held) return false;
	Out=Held->Frame;
	if (bBlackout)
	{
		for (auto& Pair : Out)
		{
			FIntPoint Cell; FName Attribute;
			if (Pair.Key==TEXT("dimmer") || (ATSAVDMXFixture::ParseMatrixAttributeKey(Pair.Key,Cell,Attribute) &&
				CanonicalAttribute(Attribute)==TEXT("dimmer"))) Pair.Value=0;
		}
	}
	return true;
}

void ATSAVLightingShow::SendBlindNetwork() const
{
	// Never send to a new or changed patch from the frozen legacy DMX bus.
	TMap<FName,float> Values;
	for (const auto& Pair : Blind->Fixtures)
	{
		auto* Fixture=Pair.Key.Get();
		const auto& Held=Pair.Value;
		auto* Patch=Held.Patch.Get();
		if (!Fixture || !Patch || Fixture->GetFixturePatch()!=Patch || Patch->GetUniverseID()!=Held.Universe ||
			Patch->GetStartingChannel()!=Held.Address || Patch->GetActiveModeIndex()!=Held.Mode) continue;
		// Legacy DMX transmits unmodulated targets, unlike direct Art-Net.
		const auto* Target=Blind->LastOutput.Find(FixtureId(Fixture,false));
		if (!Target) continue;
		Values=Target->Attributes;
		Values.FindOrAdd(TEXT("dimmer")) *= bBlackout ? 0.f : Blind->Master;
		SendNetwork(Fixture,Values);
	}
}

void ATSAVLightingShow::SetBlind(bool bValue)
{
	if (bValue==IsBlind() || !GetWorld()) return;
	auto* Art=GetWorld()->GetSubsystem<UTSAVArtNetOutput>();
	auto* House=GetWorld()->GetSubsystem<UTSAVHouseLights>();
	if (bValue)
	{
		if (!SceneSent.IsEmpty()) KeepLiveEdits();
		if (Art) Art->BeginBlind();
		Blind=MakeShared<FBlindSession>();
		auto& Held=*Blind;
		Held.bEdit=bSceneEditMode;
		Held.Master=Master;
		Held.bBlackout=bBlackout;
		Held.States=Players;
		Held.Owners=Owners;
		Held.Baseline=Baseline;
		Held.Programmer=Programmer;
		Held.LastOutput=LastOutput;
		Held.Sent=SceneSent;
		Held.Lights=SceneLights;
		Held.HouseFade=HouseTransition;
		if (House) Held.House=House->GetSettings();
		for (int32 Index=0; Index<Players.Num(); ++Index)
		{
			const TGuardValue<int32> Guard(EvaluatingStack,Index);
			Held.StackIds.Add(Stack().StackId);
			const int32 Number=Players[Index].CurrentCue;
			if (const auto* Cue=StackAt(Index).Cues.FindByPredicate([Number](const auto& Item){return Item.Number==Number;}))
				Held.Cues.Add(Index,*Cue);
			for (const auto& Pair : Player().ExecutorPlayback)
			{
				const int32 Slot=GetExecutorCue(Pair.Key);
				if (const auto* Cue=Stack().Cues.FindByPredicate([Slot](const auto& Item){return Item.Number==Slot;}))
					Held.ExecutorCues.FindOrAdd(Index).Add(Pair.Key,*Cue);
			}
		}
		for (TActorIterator<ATSAVDMXFixture> It(GetWorld()); It; ++It)
		{
			auto& Light=Held.Fixtures.Add(*It);
			Held.Poses.Add(*It,It->GetActorTransform());
			Light.Playback=It->CapturePlayback();
			for (const auto& Pair : It->GetLiveDMXValues().Map)
				Light.Frame.Add(CanonicalAttribute(Pair.Key.Name),Pair.Value);
			if (!bNetworkOutput || !Baseline.Contains(FixtureId(*It,false))) continue;
			if (auto* Patch=It->GetFixturePatch())
			{
				Light.Patch=Patch;
				Light.Universe=Patch->GetUniverseID();
				Light.Address=Patch->GetStartingChannel();
				Light.Mode=Patch->GetActiveModeIndex();
			}
		}
		for (TActorIterator<ATSAVBasicLight> It(GetWorld()); It; ++It)
		{
			Held.Poses.Add(*It,It->GetActorTransform());
			auto& Values=Held.Basic.Add(*It);
			for (FName Key : {TEXT("Dimmer"),TEXT("Red"),TEXT("Green"),TEXT("Blue"),TEXT("Zoom"),TEXT("Focus")})
				Values.Add(Key,It->Read(Key));
		}
		bSceneEditMode=true;
		++Revision;
		return;
	}

	// Restore the actual live sources before GO calculates FadeFrom. Keeping
	// the selected editing tab independent also permits cross-stack programming.
	auto& Held=*Blind;
	for (const auto& Pair : Held.Poses)
		if (auto* Actor=Pair.Key.Get(); Actor && !Actor->GetActorTransform().Equals(Pair.Value))
			Actor->SetActorTransform(Pair.Value,false,nullptr,ETeleportType::TeleportPhysics);
	for (auto& Pair : Held.Fixtures)
		if (auto* Fixture=Pair.Key.Get()) Fixture->RestorePlayback(MoveTemp(Pair.Value.Playback));
	for (const auto& Pair : Held.Basic)
		if (auto* Light=Pair.Key.Get())
			for (const auto& Attr : Pair.Value) Light->Set(Attr.Key,Attr.Value);
	if (House && Held.House && House->GetSettings()!=*Held.House) House->Restore(*Held.House);
	Master=Held.Master;
	bSceneEditMode=Held.bEdit;
	Baseline=MoveTemp(Held.Baseline);
	Programmer=MoveTemp(Held.Programmer);
	LastOutput=MoveTemp(Held.LastOutput);
	SceneSent=MoveTemp(Held.Sent);
	SceneLights=MoveTemp(Held.Lights);
	Players.Reset();
	Players.SetNum(GetStackCount());
	Owners.Reset();
	HouseTransition.Reset();
	TMap<int32,int32> Remap;
	TArray<int32> Retrigger, Removed;
	TArray<FIntPoint> RestartExecutors;
	const auto ChangedCue=[](FTSAVLightingCue& Original,const FTSAVLightingCue& Now)
	{
		// Renaming, moving or undoing a scene doesn't change its output.
		Original.Number=Now.Number;
		Original.Name=Now.Name;
		return !FTSAVLightingCue::StaticStruct()->CompareScriptStruct(&Original,&Now,0);
	};
	for (int32 Index=0; Index<Players.Num(); ++Index)
	{
		const auto& Definition=StackAt(Index);
		const int32 Old=Held.StackIds.IndexOfByKey(Definition.StackId);
		if (Old==INDEX_NONE) continue;
		Remap.Add(Old,Index);
		Players[Index]=MoveTemp(Held.States[Old]);
		if (auto* Running=Held.ExecutorCues.Find(Old))
		{
			for (auto& Pair : *Running)
			{
				const auto* Cue=Definition.Cues.FindByPredicate([&](const auto& Item){return Item.SceneId==Pair.Value.SceneId;});
				const auto* List=Definition.Executors.FindByPredicate([&](const auto& Item){return Item.Number==Pair.Key;});
				auto& Active=Players[Index].ExecutorPlayback;
				if (!Cue || !List || !List->Cues.Contains(Cue->Number)) { Active.Remove(Pair.Key); continue; }
				auto& Position=Active.FindChecked(Pair.Key).Index;
				if (!List->Cues.IsValidIndex(Position) || List->Cues[Position]!=Cue->Number)
					Position=List->Cues.IndexOfByKey(Cue->Number);
				if (ChangedCue(Pair.Value,*Cue)) RestartExecutors.Add(FIntPoint(Index,Pair.Key));
			}
		}
		auto* Original=Held.Cues.Find(Old);
		if (!Original) continue;
		const auto* Now=Definition.Cues.FindByPredicate([Original](const auto& Cue){ return Cue.SceneId==Original->SceneId; });
		if (!Now) { Removed.Add(Index); continue; }
		Players[Index].CurrentCue=Now->Number;
		if (ChangedCue(*Original,*Now)) Retrigger.Add(Index);
	}
	for (const auto& Pair : Held.Owners)
		if (const int32* StackIndex=Remap.Find(Pair.Value)) Owners.Add(Pair.Key,*StackIndex);
		else if (const auto* Output=LastOutput.Find(Pair.Key)) Baseline.Add(Pair.Key,*Output);
	if (Held.HouseFade)
		if (const auto* StackIndex=Remap.Find(Held.HouseFade->StackIndex))
		{
			HouseTransition=MoveTemp(Held.HouseFade);
			HouseTransition->StackIndex=*StackIndex;
		}
	const bool bBlackoutChanged=Held.bBlackout!=bBlackout;
	// When moving from a local chase to a new look, the held frame may
	// differ from the static center. Fade from the actual visible sample.
	for (int32 Index : Retrigger)
	{
		const auto* Cue=StackAt(Index).Cues.FindByPredicate([this,Index](const auto& Item){return Item.Number==Players[Index].CurrentCue;});
		if (!Cue || !Cue->bScene) continue;
		for (const auto& Look : Cue->Values)
		{
			auto* Fixture=Cast<ATSAVDMXFixture>(SceneLights.FindRef(Look.FixtureId).Get());
			if (!Fixture || Fixture->PreviewEffects.IsEmpty()) continue;
			const auto* Sample=Held.Fixtures.Find(Fixture);
			if (!Sample) continue;
			FDMXNormalizedAttributeValueMap Frame;
			for (const auto& Pair : Sample->Frame) Frame.Map.Add(FDMXAttributeName(Pair.Key),Pair.Value);
			Fixture->PreviewEffects.Reset();
			Fixture->ApplyAttributeValues(Frame,true);
			if (auto* Raw=LastOutput.Find(Look.FixtureId); Raw && Master>0.f && !Held.bBlackout)
				Raw->Attributes.Add(TEXT("dimmer"),Sample->Frame.FindRef(TEXT("dimmer"))/Master);
		}
	}
	Blind.Reset();
	if (Art) Art->EndBlind();
	for (int32 Index : Removed)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,Index);
		ReleaseStack();
	}
	if (bBlackoutChanged) Flush();
	for (int32 Index : Retrigger)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,Index);
		Go(Player().CurrentCue);
	}
	for (FIntPoint Restart : RestartExecutors)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,Restart.X);
		if (auto* State=Player().ExecutorPlayback.Find(Restart.Y))
		{
			// GO normally advances first. Replay this same entry from its held values.
			--State->Index;
			if (!GoExecutor(Restart.Y)) ++State->Index;
		}
	}
	++Revision;
}
