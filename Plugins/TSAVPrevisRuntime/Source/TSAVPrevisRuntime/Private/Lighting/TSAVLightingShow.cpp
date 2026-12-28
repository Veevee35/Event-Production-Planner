// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVLightingShow.h"
#include "TSAVOutputPolicy.h"
#include "Lighting/TSAVFader.h"
#include "TSAVDMXFixture.h"
#include "Lighting/TSAVBasicLights.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Components/SceneComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SpotLightComponent.h"
#include "Project/TSAVOpening66.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "EngineDefines.h"
#include "Engine/TimecodeProvider.h"
#include "EngineUtils.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace TSAVShow
{
	template<typename T> bool Put(TArray<T>& Items, const T& Item)
	{
		if (Item.Number < 1) return false;
		if (T* Existing = Items.FindByPredicate([&](const T& Value) { return Value.Number == Item.Number; })) *Existing = Item;
		else Items.Add(Item);
		Items.Sort([](const T& A, const T& B) { return A.Number < B.Number; });
		return true;
	}
	TMap<FName, float> Read(ATSAVDMXFixture* Fixture)
	{
		TMap<FName, float> Result;
		for (const auto& Pair : Fixture->GetAttributeValues().Map) Result.Add(ATSAVLightingShow::CanonicalAttribute(Pair.Key.Name), Pair.Value);
		return Result;
	}
	void Overlay(TMap<FName, float>& To, const TMap<FName, float>& From)
	{
		for (const auto& Pair : From) To.Add(Pair.Key, Pair.Value);
	}
}

ATSAVLightingShow::ATSAVLightingShow()
{
	Players.AddDefaulted();
	PrimaryActorTick.bCanEverTick = true;
	// Resolve local programmer/master priority after fixture DMX component updates.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bAllowTickBeforeBeginPlay = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("ShowIdentity"));
}

ATSAVLightingShow* ATSAVLightingShow::Find(UWorld* World, bool bCreate)
{
	if (!World) return nullptr;
	for (TActorIterator<ATSAVLightingShow> It(World); It; ++It) return *It;
	if (!bCreate) return nullptr;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transactional;
	ATSAVLightingShow* Show = World->SpawnActor<ATSAVLightingShow>(StaticClass(), FTransform::Identity, Params);
	if (Show)
	{
		auto* Identity = Show->FindComponentByClass<UTSAVSceneObjectComponent>();
		Identity->DisplayName = FText::FromString(TEXT("Lighting Show"));
#if WITH_EDITOR
		Show->SetActorLabel(TEXT("Lighting Show"));
#endif
	}
	return Show;
}

FGuid ATSAVLightingShow::FixtureId(ATSAVDMXFixture* Fixture, bool bCreate)
{
	if (!IsValid(Fixture)) return {};
	auto* Identity = Fixture->FindComponentByClass<UTSAVSceneObjectComponent>();
	if (!Identity && bCreate)
	{
		Fixture->Modify();
		Identity = UTSAVSceneObjectComponent::EnsureForActor(Fixture);
		Identity->ObjectType = ETSAVObjectType::Fixture;
		Identity->DisplayName = FText::FromString(Fixture->GetActorNameOrLabel());
	}
	return Identity ? Identity->ObjectId : FGuid();
}

FName ATSAVLightingShow::CanonicalAttribute(FName Name)
{
	FIntPoint Cell; FName CellAttribute;
	if (ATSAVDMXFixture::ParseMatrixAttributeKey(Name,Cell,CellAttribute)) return ATSAVDMXFixture::MatrixAttributeKey(Cell,CellAttribute);
	return FName(*ATSAVDMXFixture::CanonicalizeAttribute(Name));
}

ATSAVDMXFixture* ATSAVLightingShow::ResolveFixture(FGuid Id) const
{
	if (!Id.IsValid() || !GetWorld()) return nullptr;
	for (TActorIterator<ATSAVDMXFixture> It(GetWorld()); It; ++It)
		if (FixtureId(*It, false) == Id) return *It;
	return nullptr;
}

void ATSAVLightingShow::Changed()
{
	MarkPackageDirty();
	++Revision;
	if (UGameInstance* GI = GetGameInstance())
		if (auto* Project = GI->GetSubsystem<UTSAVProjectSubsystem>()) Project->MarkDirty();
}

void ATSAVLightingShow::Touch(ATSAVDMXFixture* Fixture)
{
	const FGuid Id = FixtureId(Fixture);
	if (!Baseline.Contains(Id)) Baseline.Add(Id, {Id, TSAVShow::Read(Fixture)});
}

TArray<FTSAVFixtureLook> ATSAVLightingShow::Capture(const TArray<ATSAVDMXFixture*>& Fixtures) const
{
	TArray<FTSAVFixtureLook> Values;
	TSet<FGuid> Seen;
	for (auto* Fixture : Fixtures)
	{
		const FGuid Id = FixtureId(Fixture);
		if (Id.IsValid() && !Seen.Contains(Id)) { Seen.Add(Id); Values.Add({Id, CurrentBase(Fixture)}); }
	}
	return Values;
}

TMap<FName, float> ATSAVLightingShow::CurrentBase(ATSAVDMXFixture* Fixture) const
{
	const FGuid Id = FixtureId(Fixture, false);
	TMap<FName, float> Values = Baseline.Contains(Id) ? Baseline[Id].Attributes : TSAVShow::Read(Fixture);
	if (const auto* ActivePlayer=OwnerOf(Id)) if (const auto* Look = ActivePlayer->Playback.Find(Id)) TSAVShow::Overlay(Values, Look->Attributes);
	OverlayExecutors(Id,Values);
	if (const auto* Look = Programmer.Find(Id)) TSAVShow::Overlay(Values, Look->Attributes);
	return Values;
}

void ATSAVLightingShow::SetProgrammer(const TArray<ATSAVDMXFixture*>& Fixtures, const TMap<FName, float>& Attributes)
{
	if (!SceneSent.IsEmpty()) KeepLiveEdits();
	for (auto* Fixture : Fixtures)
	{
		if (!IsValid(Fixture)) continue;
		Touch(Fixture);
		const FGuid Id = FixtureId(Fixture);
		auto& Look = Programmer.FindOrAdd(Id);
		Look.FixtureId = Id;
		for (const auto& Pair : Attributes)
			if (!Pair.Key.IsNone() && FMath::IsFinite(Pair.Value)) Look.Attributes.Add(CanonicalAttribute(Pair.Key), FMath::Clamp(Pair.Value, 0.0f, 1.0f));
	}
	Flush();
}

void ATSAVLightingShow::SetProgrammerFader(FName Attribute,const TArray<TWeakObjectPtr<ATSAVDMXFixture>>& Fixtures,const FTSAVFader& Gesture)
{
	if (Attribute.IsNone() || !FMath::IsFinite(Gesture.Position) || Fixtures.IsEmpty()) return;
	if (!SceneSent.IsEmpty()) KeepLiveEdits();
	const FName Key = CanonicalAttribute(Attribute);
	for (int32 I=0; I<Fixtures.Num(); ++I)
	{
		auto* Fixture=Fixtures[I].Get();
		if (!Fixture || !Gesture.Includes(I)) continue;
		Touch(Fixture);
		const FGuid Id=FixtureId(Fixture);
		auto& Look=Programmer.FindOrAdd(Id);
		Look.FixtureId=Id;
		Look.Attributes.Add(Key,Gesture.At(I));
	}
	// Resolve grand master and send output once, with the complete group.
	Flush();
}

void ATSAVLightingShow::ClearProgrammer() { if (!SceneSent.IsEmpty()) KeepLiveEdits(); Programmer.Reset(); Flush(); }

bool ATSAVLightingShow::StoreGroup(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures)
{
	return StoreLightGroup(Number,Name,TArray<AActor*>(Fixtures));
}

bool ATSAVLightingShow::StoreFocusMark(const FTSAVFocusMark& Mark)
{
	auto Candidate=Data;
	auto* Previous=Candidate.FocusMarks.FindByPredicate([&](const auto& Entry){return Entry.Id==Mark.Id;});
	if (Previous) *Previous=Mark;
	else Candidate.FocusMarks.Add(Mark);
	FString Error;
	if (!Validate(Candidate,Error)) return false;
	Modify();
	Data.FocusMarks=MoveTemp(Candidate.FocusMarks);
	Changed();
	return true;
}

bool ATSAVLightingShow::RemoveFocusMark(FGuid Id)
{
	if (!Data.FocusMarks.ContainsByPredicate([Id](const auto& M){return M.Id==Id;})) return false;
	Modify();
	Data.FocusMarks.RemoveAll([Id](const auto& M){return M.Id==Id;});
	Changed();
	return true;
}

bool ATSAVLightingShow::StoreLightGroup(int32 Number, const FString& Name, const TArray<AActor*>& Lights)
{
	if (Number < 1 || Lights.IsEmpty()) return false;
	FTSAVLightingGroup Group; Group.Number = Number; Group.Name = Name;
	for (auto* Light : Lights)
	{
		if (!IsValid(Light) || Light->GetWorld()!=GetWorld()) continue;
		const FGuid Id=SceneLightId(Light);
		if (Id.IsValid()) Group.Fixtures.AddUnique(Id);
	}
	if (Group.Fixtures.IsEmpty()) return false;
	Modify(); TSAVShow::Put(Data.Groups, Group); Changed(); return true;
}

TArray<FTSAVFixtureLook> ATSAVLightingShow::CaptureForStore(const TArray<ATSAVDMXFixture*>& Fixtures,ETSAVLightingStoreScope Scope) const
{
	if (static_cast<uint8>(Scope)>static_cast<uint8>(ETSAVLightingStoreScope::Beam)) return {};
	auto Looks=Capture(Fixtures);
	for (auto& Look : Looks) {
		if (Scope==ETSAVLightingStoreScope::Programmer) { const auto* Values=Programmer.Find(Look.FixtureId); Look.Attributes=Values?Values->Attributes:TMap<FName,float>(); continue; }
		if (Scope==ETSAVLightingStoreScope::All) continue;
		for (auto It=Look.Attributes.CreateIterator(); It; ++It) {
			FName Key=CanonicalAttribute(It.Key()); FIntPoint Cell; FName CellAttribute; if (ATSAVDMXFixture::ParseMatrixAttributeKey(Key,Cell,CellAttribute)) Key=CellAttribute;
			const bool bColor=Key==TEXT("red") || Key==TEXT("green") || Key==TEXT("blue") || Key==TEXT("white") || Key==TEXT("amber") || Key==TEXT("cyan") || Key==TEXT("magenta") || Key==TEXT("yellow") || Key==TEXT("cto") || Key==TEXT("colorwheel");
			const bool bPosition=Key==TEXT("pan") || Key==TEXT("tilt"),bDimmer=Key==TEXT("dimmer");
			const bool Keep=Scope==ETSAVLightingStoreScope::Color?bColor:Scope==ETSAVLightingStoreScope::Position?bPosition:Scope==ETSAVLightingStoreScope::Dimmer?bDimmer:!bColor && !bPosition && !bDimmer;
			if (!Keep) It.RemoveCurrent();
		}
	}
	Looks.RemoveAll([](const auto& Look) { return Look.Attributes.IsEmpty(); }); return Looks;
}

bool ATSAVLightingShow::StorePreset(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures,ETSAVLightingStoreScope Scope)
{
	FTSAVLightingPreset Preset; Preset.Number = Number; Preset.Name = Name; Preset.Values = CaptureForStore(Fixtures,Scope);
	if (Number < 1 || Preset.Values.IsEmpty()) return false;
	Modify(); TSAVShow::Put(Data.Presets, Preset); Changed(); return true;
}

bool ATSAVLightingShow::RecallPreset(int32 Number)
{
	const auto* Preset = Data.Presets.FindByPredicate([&](const auto& Item) { return Item.Number == Number; });
	if (!Preset) return false;
	TMap<FGuid,ATSAVDMXFixture*> Fixtures;
	for (TActorIterator<ATSAVDMXFixture> It(GetWorld()); It; ++It) Fixtures.Add(FixtureId(*It,false),*It);
	for (const auto& Look : Preset->Values)
		if (auto* Fixture = Fixtures.FindRef(Look.FixtureId)) {
			Touch(Fixture); auto& Target=Programmer.FindOrAdd(Look.FixtureId); Target.FixtureId=Look.FixtureId;
			TSAVShow::Overlay(Target.Attributes,Look.Attributes);
		}
	Flush();
	return true;
}

namespace TSAVShow
{
	static FGuid SceneIdentity(ATSAVBasicLight* Light)
	{
		auto* Tag=Light->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Tag)
		{
			Tag=UTSAVSceneObjectComponent::EnsureForActor(Light);
			Tag->ObjectType=ETSAVObjectType::Fixture;
			Tag->DisplayName=FText::FromString(Light->GetActorNameOrLabel());
		}
		return Tag->ObjectId;
	}
	static TMap<FName,float> ReadLight(AActor* Actor)
	{
		if (auto* Fixture=Cast<ATSAVDMXFixture>(Actor))
		{
			auto DMX=Read(Fixture);
			// The inspector also exposes virtual white emitters on profiles without those channels.
			// Explicit homes prevent a prior cue's warm or cool override leaking into this look.
			DMX.FindOrAdd(ATSAVLightingShow::CanonicalAttribute(TEXT("ColorAdd_WW")));
			DMX.FindOrAdd(ATSAVLightingShow::CanonicalAttribute(TEXT("ColorAdd_CW")));
			return DMX;
		}
		TMap<FName,float> Values;
		if (auto* Light=Cast<ATSAVBasicLight>(Actor))
			for (FName Key : {TEXT("Dimmer"),TEXT("Red"),TEXT("Green"),TEXT("Blue"),TEXT("Zoom"),TEXT("Focus")})
				Values.Add(Key,Light->Read(Key));
		return Values;
	}
}


FGuid ATSAVLightingShow::SceneLightId(AActor* Actor)
{
	if (!IsValid(Actor)) return {};
	if (auto* Fixture=Cast<ATSAVDMXFixture>(Actor))
		return Fixture->IsShowAccessory() ? FGuid() : FixtureId(Fixture);
	if (auto* Light=Cast<ATSAVBasicLight>(Actor)) return TSAVShow::SceneIdentity(Light);
	return {};
}

const FTSAVLightingStack& ATSAVLightingShow::StackAt(int32 Index) const
{
	if (Index==Data.SelectedStack) return Data;
	return Data.OtherStacks[Index-(Index>Data.SelectedStack ? 1 : 0)];
}

FString ATSAVLightingShow::GetStackName(int32 Index) const
{
	return Index>=0 && Index<GetStackCount() ? StackAt(Index).StackName : FString();
}

TArray<FGuid> ATSAVLightingShow::GetStackFixtures(int32 Index) const
{
	return Index>=0 && Index<GetStackCount() ? StackAt(Index).StackFixtures : TArray<FGuid>();
}

int32 ATSAVLightingShow::GetStackCue(int32 Index) const
{
	return Players.IsValidIndex(Index) ? Players[Index].CurrentCue : INDEX_NONE;
}

bool ATSAVLightingShow::IsStackPaused(int32 Index) const
{
	return Players.IsValidIndex(Index) && Players[Index].bPaused;
}

bool ATSAVLightingShow::Includes(FGuid Id) const
{
	return Stack().StackFixtures.IsEmpty() || Stack().StackFixtures.Contains(Id);
}

const ATSAVLightingShow::FStackPlayer* ATSAVLightingShow::OwnerOf(FGuid Id) const
{
	const int32* ActivePlayer=Owners.Find(Id);
	return ActivePlayer && Players.IsValidIndex(*ActivePlayer) ? &Players[*ActivePlayer] : nullptr;
}

bool ATSAVLightingShow::StackOptions(FString& Name,const TArray<FGuid>& Ids,int32 Except) const
{
	const auto Exists=[&](const FString& Value)
	{
		for (int32 Index=0; Index<GetStackCount(); ++Index)
			if (Index!=Except && StackAt(Index).StackName.Equals(Value,ESearchCase::IgnoreCase)) return true;
		return false;
	};
	Name=Name.TrimStartAndEnd().Left(64).TrimEnd();
	if (Name.IsEmpty())
	{
		int32 Suffix=GetStackCount()+1;
		do { Name=FString::Printf(TEXT("Stack %d"),Suffix++); } while (Exists(Name));
	}
	else if (Exists(Name)) return false;
	TSet<FGuid> Seen;
	for (const auto& Id : Ids)
	{
		if (!Id.IsValid() || Seen.Contains(Id)) return false;
		Seen.Add(Id);
	}
	return true;
}

bool ATSAVLightingShow::SelectStack(int32 Index)
{
	if (Index<0 || Index>=GetStackCount()) return false;
	if (Index==Data.SelectedStack) return true;
	// Only the stored definition moves. Clocks, ownership and fades keep their stable indices.
	Data.bLoop=bLoop;
	auto& Current=static_cast<FTSAVLightingStack&>(Data);
	Data.OtherStacks.Insert(MoveTemp(Current),Data.SelectedStack);
	Current=MoveTemp(Data.OtherStacks[Index]);
	Data.OtherStacks.RemoveAt(Index,1,EAllowShrinking::No);
	Data.SelectedStack=Index;
	bLoop=Data.bLoop;
	bSceneEditMode=IsBlind();
	++Revision;
	return true;
}

bool ATSAVLightingShow::CreateStack(const FString& Name,const TArray<FGuid>& Fixtures)
{
	FTSAVLightingStack NewStack;
	NewStack.StackName=Name;
	if (!StackOptions(NewStack.StackName,Fixtures,INDEX_NONE)) return false;
	NewStack.StackFixtures=Fixtures;
	Modify();
	Data.OtherStacks.Add(MoveTemp(NewStack));
	Players.AddDefaulted();
	SelectStack(GetStackCount()-1);
	Changed();
	return true;
}

bool ATSAVLightingShow::EditStack(const FString& Name,const TArray<FGuid>& Fixtures)
{
	FString Updated=Name;
	if (!bSceneEditMode || !StackOptions(Updated,Fixtures,Data.SelectedStack)) return false;
	Modify();
	if (Data.StackFixtures!=Fixtures) Stop();
	Data.StackName=MoveTemp(Updated);
	Data.StackFixtures=Fixtures;
	Changed();
	return true;
}

bool ATSAVLightingShow::DeleteStack()
{
	if (!bSceneEditMode || GetStackCount()<=1) return false;
	Modify();
	const int32 Removed=Data.SelectedStack;
	Stop();
	Players.RemoveAt(Removed);
	if (HouseTransition && HouseTransition->StackIndex>Removed) --HouseTransition->StackIndex;
	for (auto& Pair : Owners) if (Pair.Value>Removed) --Pair.Value;
	Data.SelectedStack=FMath::Min(Removed,Data.OtherStacks.Num()-1);
	static_cast<FTSAVLightingStack&>(Data)=MoveTemp(Data.OtherStacks[Data.SelectedStack]);
	Data.OtherStacks.RemoveAt(Data.SelectedStack);
	bLoop=Data.bLoop;
	bSceneEditMode=IsBlind();
	Changed();
	return true;
}

void ATSAVLightingShow::ClearWalkOnAir()
{
	for (const auto& Pair : WalkOnScattering)
		if (auto* Spot=Pair.Key.Get()) Spot->SetVolumetricScatteringIntensity(Pair.Value);
	WalkOnScattering.Reset();
	if (auto* Air=FindComponentByClass<UExponentialHeightFogComponent>()) Air->SetVisibility(false);
}

void ATSAVLightingShow::EndPlay(const EEndPlayReason::Type Reason)
{
	ClearWalkOnAir();
	Super::EndPlay(Reason);
}

void ATSAVLightingShow::ResetPlayers()
{
	ClearWalkOnAir();
	Players.Reset();
	Players.SetNum(GetStackCount());
	HouseTransition.Reset();
	Owners.Reset();
	SceneLights.Reset();
	SceneSent.Reset();
	Baseline.Reset();
	Programmer.Reset();
	LastOutput.Reset();
	EvaluatingStack=INDEX_NONE;
}

void ATSAVLightingShow::SetSceneLoop(bool bValue)
{
	if (bLoop==bValue) return;
	Modify(); bLoop=bValue; Data.bLoop=bValue; Changed();
}

int32 ATSAVLightingShow::NextSceneNumber() const
{
	if (Data.Cues.IsEmpty()) return 1;
	if (Data.Cues.Last().Number<MAX_int32) return Data.Cues.Last().Number+1;
	int32 NextNumber=1;
	for (const auto& Cue : Data.Cues) { if (Cue.Number!=NextNumber) break; ++NextNumber; }
	return NextNumber;
}

float ATSAVLightingShow::GetFollowRemaining() const
{
	if (Player().CurrentCue==INDEX_NONE || Player().bTimeline) return -1;
	const auto* Cue=Data.Cues.FindByPredicate([this](const auto& Item){ return Item.Number==Player().CurrentCue; });
	if (!Cue || Cue->FollowSeconds<0 || (!bLoop && Data.Cues.Last().Number==Player().CurrentCue)) return -1;
	return FMath::Max(0.f,Cue->DelaySeconds+Cue->FadeSeconds+Cue->FollowSeconds-Player().CueTime);
}

TMap<FName,float> ATSAVLightingShow::LiveValues(AActor* Actor, FGuid Id) const
{
	auto Values=TSAVShow::ReadLight(Actor);
	// Grand master and blackout affect the preview only, never bake their attenuation into new cues.
	if (const auto* Raw=LastOutput.Find(Id))
	{
		const float Level=Raw->Attributes.FindRef(TEXT("dimmer"));
		if (FMath::IsNearlyEqual(Values.FindRef(TEXT("dimmer")),Level*(bBlackout?0.f:Master),.00001f))
			Values.Add(TEXT("dimmer"),Level);
	}
	return Values;
}

bool ATSAVLightingShow::CaptureScene(int32 Number, const FString& Name, float Fade, float Follow, float Delay, bool bCaptureHouseLights)
{
	if (Number<1 || !GetWorld() || (!bSceneEditMode && Data.Cues.ContainsByPredicate([&](const auto& Item){return Item.Number==Number;}))) return false;
	if (!SceneSent.IsEmpty()) KeepLiveEdits();
	FTSAVLightingCue Cue;
	Cue.Number=Number; Cue.Name=Name.TrimStartAndEnd().Left(128);
	if (Cue.Name.IsEmpty()) Cue.Name=FString::Printf(TEXT("Scene %d"),Number);
	Cue.bScene=true; Cue.bTrack=false;
	if (bCaptureHouseLights)
	{
		const auto* House=GetWorld()->GetSubsystem<UTSAVHouseLights>();
		if (!House) return false;
		Cue.HouseLights=House->GetSettings();
	}
	Cue.FadeSeconds=Fade; Cue.DelaySeconds=Delay; Cue.FollowSeconds=Follow;
	Cue.SceneEffects=Player().RunningSceneEffects;
	for (const int32 EffectNumber : Player().ActiveEffects)
		if (const auto* Fx=Data.Effects.FindByPredicate([&](const auto& E){return E.Number==EffectNumber;}))
			Cue.SceneEffects.Add(*Fx);
	auto AddLight=[&](AActor* Actor,FGuid Id)
	{
		if (!Includes(Id)) return;
		auto& Placement=Cue.Placements.AddDefaulted_GetRef();
		Placement.FixtureId=Id; Placement.Location=Actor->GetActorLocation(); Placement.Rotation=Actor->GetActorRotation();
		if (auto* Fixture=Cast<ATSAVDMXFixture>(Actor)) Placement.Motion=Fixture->PreviewEffects;
		auto Values=LiveValues(Actor,Id);
		// Keep the static center values, not a sampled frame of an active waveform.
		for (int32 I=Cue.SceneEffects.Num()-1; I>=0; --I)
		{
			auto& Fx=Cue.SceneEffects[I];
			if (!Fx.Fixtures.Contains(Id)) continue;
			const FName Key=CanonicalAttribute(Fx.Attribute);
			if (const auto* Manual=Programmer.Find(Id); Manual && Manual->Attributes.Contains(Key))
				Fx.Fixtures.Remove(Id);
			else if (auto* Fixture=Cast<ATSAVDMXFixture>(Actor))
				Values.Add(Key,CurrentBase(Fixture).FindRef(Key));
		}
		Cue.Values.Add({Id,MoveTemp(Values)});
	};
	for (TActorIterator<ATSAVDMXFixture> It(GetWorld());It;++It) if(!It->IsShowAccessory())AddLight(*It,FixtureId(*It));
	for (TActorIterator<ATSAVBasicLight> It(GetWorld());It;++It) AddLight(*It,TSAVShow::SceneIdentity(*It));
	if (Cue.Values.IsEmpty() && !Cue.HouseLights) return false;
	for (auto& Fx : Cue.SceneEffects)
		Fx.Fixtures.RemoveAll([this](FGuid Id){return !Includes(Id) || OwnerOf(Id)!=&Player();});
	Cue.SceneEffects.RemoveAll([](const auto& Fx){return Fx.Fixtures.IsEmpty();});
	if (const auto* Old=Data.Cues.FindByPredicate([Number](const auto& Item){return Item.Number==Number;})) Cue.SceneId=Old->SceneId;
	FTSAVLightingShowData Candidate=Data;
	TSAVShow::Put(Candidate.Cues,Cue);
	FString Error;
	if (!Validate(Candidate,Error)) return false;
	Modify();
	if (Number==Player().CurrentCue) Stop();
	Data=MoveTemp(Candidate);
	Changed(); return true;
}

int32 ATSAVLightingShow::CopyScene(int32 Number)
{
	const auto* Source=Data.Cues.FindByPredicate([Number](const auto& Cue){return Cue.Number==Number && Cue.bScene;});
	if (!Source) return INDEX_NONE;
	// Copy the stored look, not any in-progress fade or live changes. Keep all existing slot references.
	FTSAVLightingCue Copy=*Source;
	Copy.SceneId=FGuid::NewGuid();
	Copy.Number=NextSceneNumber();
	if (Copy.Number<=0 || Data.Cues.ContainsByPredicate([&](const auto& Cue){return Cue.Number==Copy.Number;})) return INDEX_NONE;
	const FString Suffix=FString::Printf(TEXT(" (copy %d)"),Copy.Number);
	Copy.Name=Source->Name.Left(128-Suffix.Len())+Suffix;
	Modify();
	TSAVShow::Put(Data.Cues,Copy);
	Changed();
	return Copy.Number;
}

bool ATSAVLightingShow::EditScene(int32 Number, const FString& Name, float Fade, float Follow, float Delay)
{
	if (!bSceneEditMode || !FMath::IsFinite(Fade) || !FMath::IsFinite(Follow) || !FMath::IsFinite(Delay) ||
		Fade<0 || Follow < -1 || Delay<0) return false;
	auto* Cue=Data.Cues.FindByPredicate([&](const auto& Item){return Item.Number==Number;});
	if (!Cue) return false;
	Modify();
	if (!Name.TrimStartAndEnd().IsEmpty()) Cue->Name=Name.TrimStartAndEnd().Left(128);
	Cue->FadeSeconds=Fade; Cue->DelaySeconds=Delay; Cue->FollowSeconds=Follow;
	Changed(); return true;
}

bool ATSAVLightingShow::MoveScene(int32 Number, int32 Direction)
{
	if (!bSceneEditMode || (Direction!=-1 && Direction!=1)) return false;
	const int32 Index=Data.Cues.IndexOfByPredicate([&](const auto& Item){return Item.Number==Number;});
	if (Index==INDEX_NONE || !Data.Cues.IsValidIndex(Index+Direction)) return false;
	Modify();
	// Preserve slot numbers in the stack. Redirect timeline and executor references to the same stored looks.
	const int32 Other=Data.Cues[Index+Direction].Number;
	Data.Cues.Swap(Index,Index+Direction);
	Data.Cues[Index].Number=Number; Data.Cues[Index+Direction].Number=Other;
	auto Relink=[&](int32& Key){ if (Key==Number) Key=Other; else if (Key==Other) Key=Number; };
	Relink(Player().CurrentCue);
	for (auto& E : Data.Timecode) Relink(E.CueNumber);
	for (auto& E : Data.Executors) for (int32& Id : E.Cues) Relink(Id);
	Changed(); return true;
}

// Scenes own no live data by reference. A manual change becomes a temporary channel override,
// including a direct inspector change or an undo that arrives midway through a transition.
void ATSAVLightingShow::KeepLiveEdits()
{
	for (auto& Sent : SceneSent)
	{
		AActor* Actor=SceneLights.FindRef(Sent.Key).Get();
		if (!Actor) continue;
		const auto Actual=TSAVShow::ReadLight(Actor);
		for (const auto& Attr : Actual)
		{
			const auto* Old=Sent.Value.Attributes.Find(Attr.Key);
			if (Old && FMath::IsNearlyEqual(*Old,Attr.Value,.00002f)) continue;
			auto& Override=Programmer.FindOrAdd(Sent.Key);
			Override.FixtureId=Sent.Key;
			Override.Attributes.Add(Attr.Key,Attr.Value);
			Sent.Value.Attributes.Add(Attr.Key,Attr.Value);
		}
	}
}

bool ATSAVLightingShow::StartScene(const FTSAVLightingCue& Cue)
{
	TMap<FGuid,TWeakObjectPtr<AActor>> Lights;
	for (TActorIterator<ATSAVDMXFixture> It(GetWorld());It;++It) Lights.Add(FixtureId(*It,false),*It);
	for (TActorIterator<ATSAVBasicLight> It(GetWorld());It;++It) Lights.Add(TSAVShow::SceneIdentity(*It),*It);
	TMap<FGuid,FTSAVFixtureLook> From,To;
	for (const auto& Target : Cue.Values)
	{
		if (!Includes(Target.FixtureId)) continue;
		if (auto* Actor=Lights.FindRef(Target.FixtureId).Get())
		{
			From.Add(Target.FixtureId,{Target.FixtureId,LiveValues(Actor,Target.FixtureId)});
			To.Add(Target.FixtureId,Target);
		}
	}
	if (From.IsEmpty() && (!Cue.HouseLights || !GetWorld()->GetSubsystem<UTSAVHouseLights>())) return false;
	// Claim only the addressed lights. A shared fixture stays with the latest GO
	// even if an older stack is still fading or waiting to recall a position.
	const bool bTimelineActive=Player().bTimeline;
	const float Elapsed=Player().TimelineTime;
	ReleaseStack();
	Player().bTimeline=bTimelineActive;
	Player().TimelineTime=Elapsed;
	for (const auto& Pair : From)
	{
		Owners.Add(Pair.Key,PlayerIndex());
		SceneLights.Add(Pair.Key,Lights.FindRef(Pair.Key));
		SceneSent.Remove(Pair.Key);
		Programmer.Remove(Pair.Key);
		Baseline.Add(Pair.Key,Pair.Value);
	}
	Player().FadeFrom=MoveTemp(From); Player().FadeTo=MoveTemp(To);
	Player().CurrentCue=Cue.Number; Player().CueTime=0; Player().bPaused=false;
	Player().bSceneActive=true; Player().bScenePlaced=false; Player().bSceneAtTarget=false;
	StartHouseTransition(Cue);
	EvaluateCue(); Flush();
	return true;
}

void ATSAVLightingShow::StartHouseTransition(const FTSAVLightingCue& Cue,int32 Executor)
{
	if (!Cue.HouseLights)
	{
		if (HouseTransition && HouseTransition->StackIndex==PlayerIndex() && HouseTransition->Executor==Executor)
			HouseTransition.Reset();
		return;
	}
	auto* House=GetWorld()->GetSubsystem<UTSAVHouseLights>();
	if (!House) return;
	House->RefreshRoom();
	auto& Transition=HouseTransition.Emplace();
	Transition.StackIndex=PlayerIndex();
	Transition.Executor=Executor;
	Transition.From=Transition.Last=House->GetSettings();
}

void ATSAVLightingShow::EvaluateHouse(const FTSAVLightingCue& Cue,float Alpha,int32 Executor)
{
	if (!Cue.HouseLights || !HouseTransition || HouseTransition->StackIndex!=PlayerIndex() || HouseTransition->Executor!=Executor) return;
	auto* House=GetWorld()->GetSubsystem<UTSAVHouseLights>();
	auto& Transition=HouseTransition.GetValue();
	// A manual adjustment, including undo, takes precedence until the next house cue.
	if (!House || House->GetSettings()!=Transition.Last) { HouseTransition.Reset(); return; }
	// A seek back into the pre-wait must also restore the original blackout and grid.
	if (Alpha<=0.f && Transition.Last==Transition.From) return;
	auto Next=Alpha<=0.f ? Transition.From : Cue.HouseLights.GetValue();
	const auto Grid=House->GridSize();
	if (House->HasRoom() && (Next.Rows>Grid.X || Next.Columns>Grid.Y))
		Next.Resize(FMath::Min(Grid.X,Next.Rows),FMath::Min(Grid.Y,Next.Columns));
	if (Alpha>0.f && Alpha<1.f)
	{
		// Keep the rig active through fades into darkness. Restore the exact stored
		// enable, blackout and master values, even when blacked out, at completion.
		const auto& From=Transition.From;
		const bool bFromOn=From.bEnabled && !From.bBlackout;
		const bool bToOn=Next.bEnabled && !Next.bBlackout;
		Next.Master=FMath::Lerp(bFromOn ? From.Master : 0.f,bToOn ? Next.Master : 0.f,Alpha);
		Next.bEnabled=From.bEnabled || Next.bEnabled;
		Next.bBlackout=!bFromOn && !bToOn;
		for (int32 I=0; I<Next.Zones.Num(); ++I)
		{
			const int32 Old=From.ZoneAt(I/Next.Columns,I%Next.Columns,FIntPoint(Next.Rows,Next.Columns));
			auto& Zone=Next.Zones[I];
			Zone.Level=FMath::Lerp(From.Zones[Old].Level,Zone.Level,Alpha);
			Zone.Kelvin=FMath::Lerp(From.Zones[Old].Kelvin,Zone.Kelvin,Alpha);
		}
	}
	if (House->ApplyPlayback(Next)) Transition.Last=MoveTemp(Next);
	else HouseTransition.Reset();
}

void ATSAVLightingShow::RecallPlacements(const FTSAVLightingCue& Cue)
{
	// Restore the mount once at the end of pre-wait. Never pin it to an animation track.
	for (const auto& Placement : Cue.Placements)
	{
		if (OwnerOf(Placement.FixtureId)!=&Player() || !Player().FadeTo.Contains(Placement.FixtureId)) continue;
		if (AActor* Actor=SceneLights.FindRef(Placement.FixtureId).Get())
		{
			Actor->SetActorLocationAndRotation(Placement.Location,Placement.Rotation,false,nullptr,ETeleportType::TeleportPhysics);
			if (auto* Fixture=Cast<ATSAVDMXFixture>(Actor))
			{
				Fixture->PreviewEffects=Placement.Motion;
				Fixture->SetOpticsTime(0.f);
			}
		}
	}
	Player().RunningSceneEffects=Cue.SceneEffects;
	Player().EffectTime=FMath::Max(0.f,Player().CueTime-Cue.DelaySeconds);
	Player().EffectStarts.Reset();
	Player().bScenePlaced=true;
}

bool ATSAVLightingShow::StoreCue(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures, float Fade, float Delay, float Follow, bool bTrack,ETSAVLightingStoreScope Scope)
{
	if (!bSceneEditMode && Data.Cues.ContainsByPredicate([&](const auto& Item){return Item.Number==Number;})) return false;
	FTSAVLightingCue Cue; Cue.Number = Number; Cue.Name = Name; Cue.Values = CaptureForStore(Fixtures,Scope);
	Cue.Values.RemoveAll([this](const auto& Look){return !Includes(Look.FixtureId);});
	Cue.FadeSeconds = Fade; Cue.DelaySeconds = Delay; Cue.FollowSeconds = Follow; Cue.bTrack = bTrack;
	if (const auto* Old=Data.Cues.FindByPredicate([Number](const auto& Item){return Item.Number==Number;})) Cue.SceneId=Old->SceneId;
	FTSAVLightingShowData Candidate = Data;
	if (Cue.Values.IsEmpty() || !TSAVShow::Put(Candidate.Cues, Cue)) return false;
	FString Error; if (!Validate(Candidate, Error)) return false;
	Modify(); if (Number==Player().CurrentCue) Stop(); Data = MoveTemp(Candidate); Changed(); return true;
}

bool ATSAVLightingShow::SetSceneWaves(FGuid SceneId,const TArray<FTSAVLightingEffect>& Waves)
{
	if (!bSceneEditMode || !SceneId.IsValid()) return false;
	FTSAVLightingShowData Candidate=Data;
	auto* Scene=Candidate.Cues.FindByPredicate([SceneId](const auto& Item){return Item.bScene && Item.SceneId==SceneId;});
	if (!Scene) return false;
	Scene->SceneEffects=Waves;
	FString Reason;
	if (!Validate(Candidate,Reason)) return false;
	Modify();
	Data=MoveTemp(Candidate);
	Changed();
	return true;
}

bool ATSAVLightingShow::StoreEffect(const FTSAVLightingEffect& Effect)
{
	FTSAVLightingShowData Candidate = Data;
	if (!TSAVShow::Put(Candidate.Effects, Effect)) return false;
	FString Error; if (!Validate(Candidate, Error)) return false;
	Modify(); Data = MoveTemp(Candidate); Changed(); return true;
}

bool ATSAVLightingShow::DeleteSlot(FName Kind, int32 Number)
{
	if (Kind==TEXT("Cue") && !bSceneEditMode) return false;
	Modify(); int32 Removed = 0;
	const auto Match = [&](const auto& Item) { return Item.Number == Number; };
	if (Kind == TEXT("Group")) Removed = Data.Groups.RemoveAll(Match);
	else if (Kind == TEXT("Preset")) Removed = Data.Presets.RemoveAll(Match);
	else if (Kind == TEXT("Cue")) { if (Player().CurrentCue == Number) Stop(); Removed = Data.Cues.RemoveAll(Match); Data.Timecode.RemoveAll([&](const auto& Event) { return Event.CueNumber == Number; }); }
	else if (Kind == TEXT("Effect")) { for (auto& State : Players) { State.ActiveEffects.Remove(Number); State.EffectStarts.Remove(Number); } Removed = Data.Effects.RemoveAll(Match); Flush(); }
	else if (Kind == TEXT("Recording")) { for (auto& State : Players) if (State.PlayingRecording==Number) { State.bRecordingPlayback=false; State.PlayingRecording=INDEX_NONE; State.RecordedPlayback.Reset(); } Flush(); Removed = Data.Recordings.RemoveAll(Match); }
	else if (Kind == TEXT("Executor")) { StopExecutor(Number); Removed=Data.Executors.RemoveAll(Match); }
	if (Kind==TEXT("Cue") && Removed) { for (auto& Executor : Data.Executors) Executor.Cues.Remove(Number); Data.Executors.RemoveAll([](const auto& E) { return E.Cues.IsEmpty(); }); Player().ExecutorPlayback.Reset(); }
	if (Removed) Changed(); return Removed > 0;
}

bool ATSAVLightingShow::Go(int32 Number)
{
	if (!DispatchCue(Number)) return false;
	// The operator just took control from any external timecode or timeline.
	Player().bTimeline=false;
	Player().bShowClock=false;
	return true;
}

bool ATSAVLightingShow::TimelineGo(FGuid StackId,FGuid SceneId,float Elapsed,bool bFixed)
{
	if (IsBlind()) return false;
	for (int32 I=0; I<Players.Num(); ++I)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,I);
		if (Stack().StackId!=StackId) continue;
		const auto* Cue=Stack().Cues.FindByPredicate([SceneId](const auto& Item){return Item.SceneId==SceneId;});
		if (!Cue || !Go(Cue->Number)) return false;
		if (Elapsed>0.f && AdvanceStack(Elapsed)) Flush();
		Player().bShowClock=true;
		Player().bFixedClock=bFixed;
		return true;
	}
	return false;
}

void ATSAVLightingShow::TimelineAdvance(float Seconds,bool bOnlyFixed)
{
	if (IsBlind() || Seconds<=0.f) return;
	bool bRefresh=false;
	for (int32 I=0; I<Players.Num(); ++I)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,I);
		if (!Player().bShowClock || (bOnlyFixed && !Player().bFixedClock)) continue;
		const bool bFixed=Player().bFixedClock;
		bRefresh|=AdvanceStack(Seconds);
		Player().bFixedClock=bFixed;
		Player().bShowClock=true; // An automatic follow calls GO internally.
	}
	if (bRefresh) Flush();
}

bool ATSAVLightingShow::DispatchCue(int32 Number)
{
	const int32 Index = Stack().Cues.IndexOfByPredicate([&](const auto& Item) { return Item.Number == Number; });
	if (Index == INDEX_NONE) return false;
	if (Stack().Cues[Index].bScene) return StartScene(Stack().Cues[Index]);
	if (Player().bSceneActive)
	{
		if (HouseTransition && HouseTransition->StackIndex==PlayerIndex() && HouseTransition->Executor==INDEX_NONE)
			HouseTransition.Reset();
		Player().bSceneActive=false; Player().bScenePlaced=false; Player().bSceneAtTarget=false;
		for (const auto& Entry : Player().FadeTo)
			if (OwnerOf(Entry.Key)==&Player()) Programmer.Remove(Entry.Key);
		Player().RunningSceneEffects.Reset();
	}
	// Resolve tracking from the start of the stack, independent of how the user jumped here.
	TMap<FGuid, FTSAVFixtureLook> Target;
	for (int32 I = 0; I <= Index; ++I)
	{
		if (!Stack().Cues[I].bTrack) Target.Reset();
		for (const auto& Look : Stack().Cues[I].Values)
		{
			if (!Includes(Look.FixtureId)) continue;
			auto& Value = Target.FindOrAdd(Look.FixtureId); Value.FixtureId = Look.FixtureId;
			TSAVShow::Overlay(Value.Attributes, Look.Attributes);
		}
	}
	if (Target.IsEmpty()) return false;
	for (const auto& Pair : Target) if (auto* Fixture = ResolveFixture(Pair.Key))
	{
		Touch(Fixture);
		Owners.Add(Pair.Key,PlayerIndex());
	}
	Player().FadeFrom.Reset(); Player().FadeTo.Reset();
	for (const auto& Pair : Baseline)
	{
		if (OwnerOf(Pair.Key)!=&Player()) continue;
		Player().FadeTo.Add(Pair.Key,Pair.Value);
		FTSAVFixtureLook From = Pair.Value;
		if (const auto* Previous = Player().Playback.Find(Pair.Key)) TSAVShow::Overlay(From.Attributes, Previous->Attributes);
		Player().FadeFrom.Add(Pair.Key, MoveTemp(From));
	}
	for (const auto& Pair : Target) TSAVShow::Overlay(Player().FadeTo.FindOrAdd(Pair.Key).Attributes, Pair.Value.Attributes);
	Player().CurrentCue = Number; Player().CueTime = 0.0f; Player().bPaused = false;
	EvaluateCue(); Flush(); return true;
}

bool ATSAVLightingShow::Next()
{
	for (const auto& Cue : Stack().Cues) if (Player().CurrentCue == INDEX_NONE || Cue.Number > Player().CurrentCue) return Go(Cue.Number);
	return Looping() && !Stack().Cues.IsEmpty() ? Go(Stack().Cues[0].Number) : false;
}

bool ATSAVLightingShow::Previous()
{
	for (int32 I = Stack().Cues.Num() - 1; I >= 0; --I) if (Stack().Cues[I].Number < Player().CurrentCue) return Go(Stack().Cues[I].Number);
	return false;
}

void ATSAVLightingShow::ReleaseStack()
{
	const int32 Index=PlayerIndex();
	if (HouseTransition && HouseTransition->StackIndex==Index) HouseTransition.Reset();
	auto& State=Player();
	for (auto It=Owners.CreateIterator(); It; ++It)
	{
		if (It.Value()!=Index) continue;
		const auto Id=It.Key();
		// Keep each scene's displayed look at STOP, with no subsequent writes to its siblings.
		if (State.bSceneActive && State.FadeTo.Contains(Id))
		{
			if (auto* Actor=SceneLights.FindRef(Id).Get())
				Baseline.Add(Id,{Id,LiveValues(Actor,Id)});
			Programmer.Remove(Id);
		}
		It.RemoveCurrent();
	}
	State=FStackPlayer();
}

void ATSAVLightingShow::Stop()
{
	ReleaseStack();
	Flush();
}

void ATSAVLightingShow::StopAllStacks()
{
	for (int32 Index=0; Index<Players.Num(); ++Index)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,Index);
		ReleaseStack();
	}
	Flush();
}

void ATSAVLightingShow::SetMaster(float Value) { if (FMath::IsFinite(Value)) Master = FMath::Clamp(Value, 0.0f, 1.0f); Flush(); }
void ATSAVLightingShow::SetBlackout(bool bValue) { bBlackout = bValue; Flush(); }

bool ATSAVLightingShow::StartEffect(int32 Number)
{
	const auto* Effect = Data.Effects.FindByPredicate([&](const auto& Item) { return Item.Number == Number; });
	if (!Effect) return false;
	bool bFound=false;
	for (const auto& Id : Effect->Fixtures)
		if (Includes(Id)) if (auto* Fixture=ResolveFixture(Id))
		{
			bFound=true;
			Touch(Fixture);
			Owners.Add(Id,PlayerIndex());
		}
	if (!bFound) return false;
	Player().EffectStarts.Add(Number,Player().EffectTime);
	Player().ActiveEffects.AddUnique(Number); Flush(); return true;
}
void ATSAVLightingShow::StopEffects() { Player().ActiveEffects.Reset(); Player().EffectStarts.Reset(); Player().RunningSceneEffects.Reset(); Flush(); }

void ATSAVLightingShow::EvaluateCue()
{
	auto& State=Player();
	const auto* Cue = Stack().Cues.FindByPredicate([&](const auto& Item) { return Item.Number == State.CurrentCue; });
	if (!Cue) return;
	const float Alpha = State.CueTime < Cue->DelaySeconds ? 0.0f : Cue->FadeSeconds <= 0.0f ? 1.0f : FMath::Clamp((State.CueTime - Cue->DelaySeconds) / Cue->FadeSeconds, 0.0f, 1.0f);
	if (State.bSceneActive)
	{
		if (!State.bScenePlaced && State.CueTime>=Cue->DelaySeconds) RecallPlacements(*Cue);
		if (State.bSceneAtTarget && Alpha>=1.f) return;
		EvaluateHouse(*Cue,Alpha);
		State.bSceneAtTarget=Alpha>=1.f;
	}
	State.Playback = State.FadeTo;
	for (auto& Pair : State.Playback)
	{
		Pair.Value.FixtureId = Pair.Key;
		const auto* From=State.FadeFrom.Find(Pair.Key);
		for (auto& Attr : Pair.Value.Attributes)
			Attr.Value = FMath::Lerp(From ? From->Attributes.FindRef(Attr.Key) : 0.0f, Attr.Value, Alpha);
	}
}

void ATSAVLightingShow::Seek(float Seconds)
{
	if (!FMath::IsFinite(Seconds)) return;
	auto& State=Player();
	State.CueTime = FMath::Max(0.0f, Seconds);
	// An absolute seek also locates scene-owned movement and color waves.
	if (State.bSceneActive && State.ActiveEffects.IsEmpty())
	{
		const auto* Cue=Stack().Cues.FindByPredicate([&](const auto& Item){return Item.Number==State.CurrentCue;});
		if (Cue && !Cue->SceneEffects.IsEmpty())
		{
			State.EffectTime=FMath::Max(0.f,State.CueTime-Cue->DelaySeconds);
			if (State.CueTime<Cue->DelaySeconds)
			{
				State.bScenePlaced=false;
				State.RunningSceneEffects.Reset();
			}
		}
	}
	EvaluateCue(); Flush();
}

bool ATSAVLightingShow::AdvanceStack(float DeltaSeconds)
{
	auto& State=Player();
	const bool bWasPlaying=State.bRecordingPlayback;
	const bool bHolding=State.bSceneActive && State.bSceneAtTarget && !State.bTimeline;
	const int32 PreviousCue=State.CurrentCue;
	if (!State.bPaused)
	{
		State.EffectTime += DeltaSeconds;
		if (State.bTimeline) AdvanceTimeline(DeltaSeconds);
		else
		{
			State.CueTime += DeltaSeconds; EvaluateCue();
			// Carry elapsed time through positive-duration follows. Bound instant loops.
			for (int32 Transitions=0; Transitions<128; ++Transitions)
			{
				const auto* Cue = Stack().Cues.FindByPredicate([&](const auto& Item) { return Item.Number == State.CurrentCue; });
				if (!Cue || Cue->FollowSeconds < 0) break;
				const float Duration = Cue->DelaySeconds + Cue->FadeSeconds + Cue->FollowSeconds;
				if (State.CueTime < Duration) break;
				const float Remainder = State.CueTime - Duration;
				if (!Looping() && Cue->Number==Stack().Cues.Last().Number) break;
				// A large frame can cross the entire fade. The next scene must start from its final values.
				if (State.bSceneActive) Flush();
				if (!Next()) break;
				State.CueTime = Remainder;
				if (State.bSceneActive) State.EffectTime=Remainder;
				EvaluateCue();
				if (Duration <= 0) break;
			}
		}
		if (State.bRecordingPlayback) { State.RecordingPlaybackTime += DeltaSeconds; EvaluateRecording(); }
		AdvanceExecutors(DeltaSeconds);
	}
	// A held scene releases the fixture controls, so inspector edits and undo survive while we wait for GO.
	return (!bHolding && State.IsRunning()) || State.CurrentCue!=PreviousCue || !State.RunningSceneEffects.IsEmpty() ||
		!State.ActiveEffects.IsEmpty() || !State.ExecutorPlayback.IsEmpty() || bWasPlaying ||
		(!State.bSceneActive && !Programmer.IsEmpty());
}

void ATSAVLightingShow::Advance(float DeltaSeconds)
{
	AdvancePlayers(DeltaSeconds,false);
}

void ATSAVLightingShow::AdvancePlayers(float DeltaSeconds,bool bEngineTick)
{
	if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds<=0.f) return;
	bool bFlush=bNetworkOutput || bBlackout || Master<1.f || bRecording;
	for (int32 Index=0; Index<Players.Num(); ++Index)
	{
		const TGuardValue<int32> Guard(EvaluatingStack,Index);
		if (Player().bShowClock && !IsBlind()) continue;
		if (bEngineTick && Player().bTimeline && Stack().bFollowEngineTimecode)
		{
			if (!Player().bPaused && IsExternalTimecodeReady())
				FollowExternalTimecode(GEngine->GetTimecodeProvider()->GetDelayedQualifiedFrameTime().AsSeconds());
			bFlush=true;
			continue;
		}
		if (Player().IsRunning() || Index==Data.SelectedStack)
			bFlush |= AdvanceStack(DeltaSeconds);
	}
	if (bFlush) Flush();
	if (bRecording)
	{
		RecordingTime += DeltaSeconds;
		if (RecordingBuffer.Frames.IsEmpty() || RecordingTime - RecordingBuffer.Frames.Last().Seconds >= 1.0f/RecordingRate) CaptureRecordingFrame();
	}
}

void ATSAVLightingShow::PostLoad()
{
	Super::PostLoad();
	ResetPlayers();
	bLoop=Data.bLoop;
}

void ATSAVLightingShow::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Players.ContainsByPredicate([](const auto& State){return State.IsRunning();}) || !Programmer.IsEmpty()
		|| (!Baseline.IsEmpty() && (bBlackout || Master<1)) || bRecording) AdvancePlayers(DeltaSeconds,true);
}

void ATSAVLightingShow::SetExternalTimecode(bool bEnabled,double OffsetSeconds)
{
	if (!FMath::IsFinite(OffsetSeconds) || FMath::Abs(OffsetSeconds)>86400) return;
	Modify(); Data.bFollowEngineTimecode=bEnabled; Data.TimecodeOffsetSeconds=OffsetSeconds; Changed();
}
bool ATSAVLightingShow::IsExternalTimecodeReady() const { const auto* Provider=GEngine?GEngine->GetTimecodeProvider():nullptr; return Provider && Provider->GetSynchronizationState()==ETimecodeProviderSynchronizationState::Synchronized && Provider->GetFrameRate().IsValid(); }
void ATSAVLightingShow::FollowExternalTimecode(double Seconds)
{
	if (!Player().bTimeline || !Stack().bFollowEngineTimecode || !FMath::IsFinite(Seconds)) return;
	const float Target=FMath::Clamp(static_cast<float>(Seconds+Stack().TimecodeOffsetSeconds),0.0f,86400.0f);
	const float Delta=Target-Player().TimelineTime;
	if (Delta<0 || Delta>0.5f) SeekTimeline(Target);
	else if (Delta>0 && AdvanceStack(Delta)) Flush();
}

void ATSAVLightingShow::Flush()
{
	if (!GetWorld()) return;
	if (!SceneSent.IsEmpty()) KeepLiveEdits();
	// Render the entrance beams in the tutorial only. The effect follows the
	// playing scene, including manual GO, timeline seeks and a reopened project.
	auto* Air=FindComponentByClass<UExponentialHeightFogComponent>();
	const bool Chase=Players.ContainsByPredicate([](const FStackPlayer& State){
		return State.RunningSceneEffects.ContainsByPredicate([](const FTSAVLightingEffect& E){
			return E.Name==TEXT("Entrance / Dimmer");
		});
	}) && TSAVOpening66::IsOpening(GetWorld());
	if (Chase && !Air && FApp::CanEverRender())
	{
		Air=NewObject<UExponentialHeightFogComponent>(this,NAME_None,RF_Transient);
		Air->SetMobility(EComponentMobility::Movable);
		Air->SetupAttachment(RootComponent);
		Air->SetFogDensity(.004f);
		Air->SetFogHeightFalloff(.05f);
		Air->SetVolumetricFog(true);
		Air->SetVolumetricFogDistance(12500.f);
		Air->SetVolumetricFogExtinctionScale(4.f);
		Air->SetVolumetricFogScatteringDistribution(.22f);
		Air->RegisterComponent();
	}
	if (Air && Air->IsVisible()!=Chase)
	{
		if (Chase) Air->SetVisibility(true);
		else ClearWalkOnAir();
	}
	TMap<FGuid, ATSAVDMXFixture*> Fixtures;
	for (TActorIterator<ATSAVDMXFixture> It(GetWorld()); It; ++It) Fixtures.Add(FixtureId(*It, false), *It);
	TMap<FGuid,ATSAVBasicLight*> BasicLights;
	for (TActorIterator<ATSAVBasicLight> It(GetWorld());It;++It)
		if (const auto* Tag=It->FindComponentByClass<UTSAVSceneObjectComponent>()) BasicLights.Add(Tag->ObjectId,*It);
	for (const auto& Pair : Baseline)
	{
		ATSAVDMXFixture* Fixture = Fixtures.FindRef(Pair.Key);
		ATSAVBasicLight* Basic=BasicLights.FindRef(Pair.Key);
		if (!Fixture && !Basic) continue;
		TMap<FName, float> Values = Pair.Value.Attributes;
		const FStackPlayer* ActivePlayer=OwnerOf(Pair.Key);
		if (ActivePlayer)
		{
			if (const auto* Look=ActivePlayer->Playback.Find(Pair.Key)) TSAVShow::Overlay(Values,Look->Attributes);
			OverlayExecutors(Pair.Key,Values);
			const auto ApplyEffect=[&](const FTSAVLightingEffect& Effect,double Elapsed)
			{
				const int32 Index=Effect.Fixtures.IndexOfByKey(Pair.Key);
				if (Index==INDEX_NONE) return;
				const int32 Count=Effect.Fixtures.Num();
				const double Beat=Elapsed/FMath::Max(60.f/2500.f,Effect.PeriodSeconds);
				if (Effect.ChaseDirection!=0 && Count>1)
				{
					const int32 Step=static_cast<int32>(FMath::Fmod(FMath::FloorToDouble(Beat),static_cast<double>(Count)));
					if (Index!=(Effect.ChaseDirection<0 ? Count-1-Step : Step))
					{
						Values.Add(CanonicalAttribute(Effect.Attribute),Effect.Minimum);
						return;
					}
				}
				const double Phase=Beat+(Effect.ChaseDirection==0 && Count>1 ? Effect.SpreadCycles*Index/(Count-1) : 0.);
				const float P=static_cast<float>(Phase-FMath::FloorToDouble(Phase));
				float Value=P;
				switch (Effect.Wave)
				{
				case ETSAVLightingWave::Sine: Value=.5f-.5f*FMath::Cos(P*2*PI); break;
				case ETSAVLightingWave::Triangle: Value=1.f-FMath::Abs(2*P-1); break;
				case ETSAVLightingWave::Square: Value=P<.5f ? 0.f : 1.f; break;
				default: break;
				}
				Values.Add(CanonicalAttribute(Effect.Attribute),FMath::Lerp(Effect.Minimum,Effect.Maximum,Value));
			};
			for (const auto& Fx : ActivePlayer->RunningSceneEffects) ApplyEffect(Fx,ActivePlayer->EffectTime);
			for (const int32 Number : ActivePlayer->ActiveEffects)
				if (const auto* Fx=Data.Effects.FindByPredicate([&](const auto& Item){return Item.Number==Number;}))
					ApplyEffect(*Fx,ActivePlayer->EffectTime-ActivePlayer->EffectStarts.FindRef(Number));
			if (const auto* Look=ActivePlayer->RecordedPlayback.Find(Pair.Key)) TSAVShow::Overlay(Values,Look->Attributes);
		}
		if (const auto* Look = Programmer.Find(Pair.Key)) TSAVShow::Overlay(Values, Look->Attributes);
		LastOutput.Add(Pair.Key, {Pair.Key, Values});
		Values.FindOrAdd(TEXT("dimmer")) *= bBlackout ? 0.0f : Master;
		if (SceneLights.Contains(Pair.Key)) SceneSent.Add(Pair.Key,{Pair.Key,Values});
		if (Basic)
		{
			for (const auto& Attr : Values)
				if (!FMath::IsNearlyEqual(Basic->Read(Attr.Key),Attr.Value)) Basic->Set(Attr.Key,Attr.Value);
			continue;
		}
		FDMXNormalizedAttributeValueMap Input;
		for (const auto& Attr : Values) Input.Map.Add(FDMXAttributeName(Attr.Key), Attr.Value);
		Fixture->ApplyAttributeValues(Input,ActivePlayer && ActivePlayer->bSceneActive);
		if (Chase && Air && ActivePlayer && Fixture->GetActorLocation().Z>140 &&
			ActivePlayer->RunningSceneEffects.ContainsByPredicate([&](const FTSAVLightingEffect& E){
				return E.Name==TEXT("Entrance / Dimmer") && E.Fixtures.Contains(Pair.Key);
			}))
		{
			if (USpotLightComponent* Spot=Fixture->GetBeamLightComponent(); Spot)
			{
				// The fixture optics restore the base scattering on each update.
				if (!WalkOnScattering.Contains(Spot)) WalkOnScattering.Add(Spot,Spot->VolumetricScatteringIntensity);
				Spot->SetVolumetricScatteringIntensity(48.f);
			}
		}
		if (bNetworkOutput && !IsBlind()) SendNetwork(Fixture,Values);
	}
	if (bNetworkOutput && IsBlind()) SendBlindNetwork();
}

void ATSAVLightingShow::SendNetwork(ATSAVDMXFixture* Fixture,const TMap<FName,float>& Values)
{
	if (UTSAVOutputPolicy::Blocked(Fixture,ETSAVOutput::DMX)) return;
	UDMXEntityFixturePatch* Patch = Fixture->GetFixturePatch();
	const FDMXFixtureMode* Mode = Patch ? Patch->GetActiveMode() : nullptr;
	if (!Mode) return;
	TMap<FDMXAttributeName, int32> DMX;
	for (const auto& Function : Mode->Functions)
	{
		if (const float* Value = Values.Find(CanonicalAttribute(Function.Attribute.Name)))
		{
			const uint64 Max = Function.GetNumChannels() >= 4 ? MAX_uint32 : (1ULL << (8 * Function.GetNumChannels())) - 1;
			DMX.Add(Function.Attribute, static_cast<int32>(static_cast<uint32>(FMath::RoundToInt64(*Value * Max))));
		}
	}
	Patch->SendDMX(DMX);
	if (Mode->bFixtureMatrixEnabled) for (const auto& CellPair : Values) {
		FIntPoint Cell; FName Attribute;
		if (!ATSAVDMXFixture::ParseMatrixAttributeKey(CellPair.Key,Cell,Attribute)) continue;
		for (const auto& Entry : Mode->FixtureMatrixConfig.CellAttributes) if (CanonicalAttribute(Entry.Attribute.Name)==Attribute) Patch->SendNormalizedMatrixCellValue(Cell,Entry.Attribute,CellPair.Value);
	}
}

bool ATSAVLightingShow::Validate(const FTSAVLightingShowData& Candidate, FString& Error)
{
	const auto Fail = [&](const TCHAR* Message) { Error = Message; return false; };
	TSet<FGuid> MarkIds;
	TSet<FString> MarkNames;
	if (Candidate.FocusMarks.Num()>1024) return Fail(TEXT("Too many focus marks."));
	for (const auto& Mark:Candidate.FocusMarks)
	{
		const FString Key=Mark.Name.TrimStartAndEnd().ToLower();
		if (!Mark.Id.IsValid() || MarkIds.Contains(Mark.Id) || Key.IsEmpty() || MarkNames.Contains(Key) ||
			Mark.Name.Len()>80 || Mark.LastPosition.ContainsNaN() || Mark.LocalOffset.ContainsNaN() ||
			Mark.LastPosition.GetAbsMax()>1.e8 || Mark.LocalOffset.GetAbsMax()>1.e8 || Mark.Groups.Num()>1024)
			return Fail(TEXT("Check focus mark identity, name and coordinates."));
		TSet<int32> Bound;
		for (int32 Number:Mark.Groups)
		{
			if (Number<1 || Bound.Contains(Number)) return Fail(TEXT("Invalid focus group."));
			Bound.Add(Number);
		}
		MarkIds.Add(Mark.Id);
		MarkNames.Add(Key);
	}
	if (Candidate.Version != 1) return Fail(TEXT("Unsupported lighting show version."));
	if (Candidate.SelectedStack<0 || Candidate.SelectedStack>Candidate.OtherStacks.Num()
		|| Candidate.StackName.TrimStartAndEnd().IsEmpty() || Candidate.StackName.Len()>64)
		return Fail(TEXT("Invalid selected stack or stack name."));
	TSet<FString> Names;
	Names.Add(Candidate.StackName.ToLower());
	for (const auto& Additional : Candidate.OtherStacks)
	{
		if (Names.Contains(Additional.StackName.ToLower())) return Fail(TEXT("Stack names must be unique."));
		Names.Add(Additional.StackName.ToLower());
		// Each stack has an independent cue namespace, loop, timecode and executor references.
		FTSAVLightingShowData Single;
		static_cast<FTSAVLightingStack&>(Single)=Additional;
		if (!Validate(Single,Error)) return false;
	}
	if (!FMath::IsFinite(Candidate.TimecodeOffsetSeconds) || FMath::Abs(Candidate.TimecodeOffsetSeconds)>86400) return Fail(TEXT("Invalid timecode offset."));
	const auto SlotsValid = [](const auto& Items) { TSet<int32> Seen; for (const auto& Item : Items) { if (Item.Number < 1 || Seen.Contains(Item.Number)) return false; Seen.Add(Item.Number); } return true; };
	if (!SlotsValid(Candidate.Groups) || !SlotsValid(Candidate.Presets) || !SlotsValid(Candidate.Cues) || !SlotsValid(Candidate.Effects) || !SlotsValid(Candidate.Recordings)) return Fail(TEXT("Slot numbers must be positive and unique within each collection."));
	if (!SlotsValid(Candidate.Executors)) return Fail(TEXT("Executor numbers must be positive and unique."));
	for (const auto& Executor : Candidate.Executors) {
		if (Executor.Cues.IsEmpty()) return Fail(TEXT("An executor needs at least one cue."));
		for (int32 Number : Executor.Cues) if (!Candidate.Cues.ContainsByPredicate([&](const auto& Cue) { return Cue.Number==Number; })) return Fail(TEXT("Executor references an unavailable cue."));
	}
	const auto LooksValid = [](const TArray<FTSAVFixtureLook>& Looks) { TSet<FGuid> Seen; for (const auto& Look : Looks) { if (!Look.FixtureId.IsValid() || Seen.Contains(Look.FixtureId)) return false; Seen.Add(Look.FixtureId); for (const auto& Attr : Look.Attributes) if (Attr.Key.IsNone() || !FMath::IsFinite(Attr.Value) || Attr.Value < 0 || Attr.Value > 1) return false; } return true; };
	const auto IdsValid = [](const TArray<FGuid>& Ids) { TSet<FGuid> Seen; for (const auto& Id : Ids) { if (!Id.IsValid() || Seen.Contains(Id)) return false; Seen.Add(Id); } return !Ids.IsEmpty(); };
	if (!Candidate.StackFixtures.IsEmpty() && !IdsValid(Candidate.StackFixtures)) return Fail(TEXT("Invalid stack membership."));
	for (const auto& Group : Candidate.Groups) if (!IdsValid(Group.Fixtures)) return Fail(TEXT("Group fixture IDs must be valid and unique."));
	for (const auto& Preset : Candidate.Presets) if (!LooksValid(Preset.Values)) return Fail(TEXT("Invalid preset values."));
	const auto ValidEffect=[&](const FTSAVLightingEffect& Fx)
	{
		return !Fx.Attribute.IsNone() && FMath::IsFinite(Fx.PeriodSeconds) && Fx.PeriodSeconds>=.01f &&
			FMath::IsFinite(Fx.Minimum) && FMath::IsFinite(Fx.Maximum) && Fx.Minimum>=0 && Fx.Maximum<=1 && Fx.Minimum<=Fx.Maximum &&
			Fx.ChaseDirection>=-1 && Fx.ChaseDirection<=1 && FMath::IsFinite(Fx.SpreadCycles) && static_cast<uint8>(Fx.Wave)<=static_cast<uint8>(ETSAVLightingWave::Saw) &&
			IdsValid(Fx.Fixtures);
	};
	for (const auto& Cue : Candidate.Cues)
	{
		if (!LooksValid(Cue.Values) || !FMath::IsFinite(Cue.FadeSeconds) || !FMath::IsFinite(Cue.DelaySeconds) || !FMath::IsFinite(Cue.FollowSeconds)
			|| Cue.FadeSeconds < 0 || Cue.DelaySeconds < 0 || Cue.FollowSeconds < -1) return Fail(TEXT("Invalid cue values or timing."));
		if (Cue.HouseLights && (!Cue.bScene || !Cue.HouseLights->IsValid())) return Fail(TEXT("Invalid house lights in scene."));
		if (!Cue.bScene) continue;
		if (Cue.bTrack || (Cue.Values.IsEmpty() && !Cue.HouseLights) || Cue.Values.Num()!=Cue.Placements.Num()) return Fail(TEXT("Incomplete scene."));
		for (int32 Index=0; Index<Cue.Placements.Num(); ++Index)
		{
			const auto& Pose=Cue.Placements[Index];
			if (Pose.FixtureId!=Cue.Values[Index].FixtureId || Pose.Location.ContainsNaN() || Pose.Rotation.ContainsNaN() ||
				Pose.Location.GetAbsMax()>HALF_WORLD_MAX || Pose.Motion.Num()>static_cast<int32>(ETSAVLightLane::Count)) return Fail(TEXT("Invalid scene placement."));
			for (int32 I=0; I<Pose.Motion.Num(); ++I)
			{
				const auto& Lane=Pose.Motion[I];
				if (!Lane.IsValidWave(I) || !FMath::IsFinite(Lane.Seconds) || Lane.Seconds<=0 ||
					!FMath::IsFinite(Lane.Depth) || Lane.Depth<0 || Lane.Depth>1 || !FMath::IsFinite(Lane.Phase) ||
					Lane.Phase<0 || Lane.Phase>1 || Lane.ChaseCount<1 || Lane.ChaseCount>65535 ||
					Lane.ChaseIndex<0 || Lane.ChaseIndex>=Lane.ChaseCount) return Fail(TEXT("Invalid scene effects."));
			}
		}
		for (const auto& Fx : Cue.SceneEffects) if (!ValidEffect(Fx)) return Fail(TEXT("Invalid scene wave."));
	}
	for (const auto& Effect : Candidate.Effects)
		if (!ValidEffect(Effect)) return Fail(TEXT("Invalid effect parameters or fixture IDs."));
	int64 SampleCount = 0;
	for (const auto& Recording : Candidate.Recordings)
	{
		float Previous = -1;
		if (Recording.Frames.IsEmpty() || Recording.Frames.Num() > 100000 || Recording.Frames[0].Seconds != 0) return Fail(TEXT("Invalid recording frames."));
		for (const auto& Frame : Recording.Frames)
		{
			if (!FMath::IsFinite(Frame.Seconds) || Frame.Seconds <= Previous || Frame.Seconds > 86400 || !LooksValid(Frame.Values)) return Fail(TEXT("Invalid recording time or values."));
			Previous = Frame.Seconds;
			for (const auto& Look : Frame.Values) SampleCount += Look.Attributes.Num();
			if (SampleCount > 2000000) return Fail(TEXT("Show exceeds the recording capacity."));
		}
	}
	float PreviousEvent = -1;
	for (const auto& Event : Candidate.Timecode)
	{
		if (!FMath::IsFinite(Event.Seconds) || Event.Seconds <= PreviousEvent || Event.Seconds > 86400
			|| !Candidate.Cues.ContainsByPredicate([&](const auto& Cue) { return Cue.Number == Event.CueNumber; })) return Fail(TEXT("Invalid timeline event or missing cue."));
		PreviousEvent = Event.Seconds;
	}
	return true;
}

FString ATSAVLightingShow::CaptureTSAVState() const
{
	FTSAVLightingShowData Snapshot=Data; Snapshot.bLoop=bLoop;
	if (bRecording && !RecordingBuffer.Frames.IsEmpty()) TSAVShow::Put(Snapshot.Recordings,RecordingBuffer);
	FString Json; FJsonObjectConverter::UStructToJsonObjectString(Snapshot,Json); return Json;
}

bool ATSAVLightingShow::RestoreTSAVState(const FString& State)
{
	FTSAVLightingShowData Candidate; FString Error;
	TSharedPtr<FJsonObject> Root; int32 Version=0;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State),Root) || !Root || !Root->TryGetNumberField(TEXT("version"),Version) || Version!=1
		|| !FJsonObjectConverter::JsonObjectToUStruct(Root.ToSharedRef(),&Candidate) || !Validate(Candidate, Error)) return false;
	const auto Normalize=[](TArray<FTSAVFixtureLook>& Looks) { for (auto& Look : Looks) { TMap<FName,float> Values; for (const auto& Pair : Look.Attributes) { const FName Key=CanonicalAttribute(Pair.Key); if (const float* Existing=Values.Find(Key)) { if (*Existing!=Pair.Value) return false; } Values.Add(Key,Pair.Value); } Look.Attributes=MoveTemp(Values); } return true; };
	for (auto& Preset : Candidate.Presets) if (!Normalize(Preset.Values)) return false;
	for (auto& Cue : Candidate.Cues) if (!Normalize(Cue.Values)) return false;
	for (auto& Other : Candidate.OtherStacks)
	{
		for (auto& Cue : Other.Cues) if (!Normalize(Cue.Values)) return false;
		Other.Cues.Sort([](const auto& A,const auto& B){return A.Number<B.Number;});
	}
	for (auto& Recording : Candidate.Recordings) for (auto& Frame : Recording.Frames) if (!Normalize(Frame.Values)) return false;
	// Undo/redo replaces the editable data, never the protected output held by Blind.
	Modify();
	if (!IsBlind()) { bNetworkOutput=false; bSceneEditMode=false; }
	bRecording = false; RecordingBuffer = {};
	Data=MoveTemp(Candidate); ResetPlayers();
	bLoop=Data.bLoop;
	const auto Sort = [](const auto& A, const auto& B) { return A.Number < B.Number; };
	Data.Groups.Sort(Sort); Data.Presets.Sort(Sort); Data.Cues.Sort(Sort); Data.Effects.Sort(Sort); Data.Recordings.Sort(Sort);
	Changed(); return true;
}

bool ATSAVLightingShow::SaveShow(const FString& Path) const
{
	if (Path.IsEmpty()) return false;
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	const FString Temp = Path + TEXT(".tmp");
	return FFileHelper::SaveStringToFile(CaptureTSAVState(), *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& IFileManager::Get().Move(*Path, *Temp, true, true);
}
bool ATSAVLightingShow::LoadShow(const FString& Path) { FString Text; return !IsBlind() && FFileHelper::LoadFileToString(Text, *Path) && RestoreTSAVState(Text); }

bool ATSAVLightingShow::BeginRecording(int32 Number, const FString& Name, const TArray<ATSAVDMXFixture*>& Fixtures, int32 SamplesPerSecond)
{
	if (bRecording || Number < 1 || Fixtures.IsEmpty() || SamplesPerSecond < 1 || SamplesPerSecond > 60) return false;
	RecordingFixtures.Reset();
	for (auto* Fixture : Fixtures) { const FGuid Id=FixtureId(Fixture); if (Id.IsValid()) RecordingFixtures.AddUnique(Id); }
	if (RecordingFixtures.IsEmpty()) return false;
	RecordingBuffer = {}; RecordingBuffer.Number=Number; RecordingBuffer.Name=Name;
	RecordedValues=0;
	for (const auto& Take : Data.Recordings) if (Take.Number != Number)
		for (const auto& Frame : Take.Frames) for (const auto& Look : Frame.Values) RecordedValues += Look.Attributes.Num();
	if (RecordedValues >= 2000000) return false;
	RecordingRate=SamplesPerSecond; RecordingTime=0; bRecording=true;
	CaptureRecordingFrame(); return bRecording;
}

void ATSAVLightingShow::CaptureRecordingFrame()
{
	FTSAVLightingFrame Frame; Frame.Seconds=RecordingTime;
	int32 Count=0;
	for (const FGuid& Id : RecordingFixtures) if (auto* Fixture=ResolveFixture(Id))
	{
		// Capture show output before grand master and blackout so playback applies those once.
		const auto* Cached=LastOutput.Find(Id);
		Frame.Values.Add(Cached ? *Cached : FTSAVFixtureLook{Id,TSAVShow::Read(Fixture)});
		Count += Frame.Values.Last().Attributes.Num();
	}
	if (Frame.Values.IsEmpty() || RecordedValues + Count > 2000000 || RecordingBuffer.Frames.Num() >= 100000 || RecordingTime > 86400) { EndRecording(); return; }
	RecordedValues += Count; RecordingBuffer.Frames.Add(MoveTemp(Frame));
}

void ATSAVLightingShow::EndRecording()
{
	if (!bRecording) return;
	bRecording=false;
	if (!RecordingBuffer.Frames.IsEmpty() && RecordingTime > RecordingBuffer.Frames.Last().Seconds) CaptureRecordingFrame();
	if (!RecordingBuffer.Frames.IsEmpty()) { Modify(); TSAVShow::Put(Data.Recordings, RecordingBuffer); Changed(); }
	RecordingBuffer={}; RecordingFixtures.Reset();
}

bool ATSAVLightingShow::PlayRecording(int32 Number)
{
	const auto* Take=Data.Recordings.FindByPredicate([&](const auto& Item) { return Item.Number==Number; });
	if (!Take || Take->Frames.IsEmpty()) return false;
	// Claim the take once. Sampling an older recording must never steal back a newer GO.
	TSet<FGuid> TakeIds;
	for (const auto& Frame : Take->Frames) for (const auto& Look : Frame.Values) TakeIds.Add(Look.FixtureId);
	bool bFound=false;
	for (TActorIterator<ATSAVDMXFixture> It(GetWorld()); It; ++It)
	{
		const auto Id=FixtureId(*It,false);
		if (!TakeIds.Contains(Id) || !Includes(Id)) continue;
		Touch(*It);
		Owners.Add(Id,PlayerIndex());
		bFound=true;
	}
	if (!bFound) return false;
	Player().PlayingRecording=Number; Player().RecordingPlaybackTime=0; Player().bRecordingPlayback=true; Player().bPaused=false;
	EvaluateRecording(); Flush(); return true;
}

void ATSAVLightingShow::StopRecordingPlayback() { Player().bRecordingPlayback=false; Player().PlayingRecording=INDEX_NONE; Player().RecordedPlayback.Reset(); Flush(); }
void ATSAVLightingShow::SeekRecording(float Seconds)
{
	if (!FMath::IsFinite(Seconds)) return;
	Player().RecordingPlaybackTime=FMath::Max(0.0f,Seconds); EvaluateRecording(); Flush();
}

void ATSAVLightingShow::EvaluateRecording()
{
	const auto* Take=Data.Recordings.FindByPredicate([&](const auto& Item) { return Item.Number==Player().PlayingRecording; });
	if (!Take || Take->Frames.IsEmpty()) return;
	const float Duration=Take->Frames.Last().Seconds;
	if (Player().RecordingPlaybackTime > Duration) {
		if (Looping() && Duration>0) Player().RecordingPlaybackTime=FMath::Fmod(Player().RecordingPlaybackTime,Duration);
		else { Player().RecordingPlaybackTime=Duration; Player().bRecordingPlayback=false; }
	}
	int32 Low=0, High=Take->Frames.Num();
	while (Low<High) { const int32 Middle=(Low+High)/2; if (Take->Frames[Middle].Seconds<=Player().RecordingPlaybackTime) Low=Middle+1; else High=Middle; }
	Player().RecordedPlayback.Reset();
	for (const auto& Look : Take->Frames[FMath::Max(0,Low-1)].Values)
		if (OwnerOf(Look.FixtureId)==&Player()) Player().RecordedPlayback.Add(Look.FixtureId,Look);
}

bool ATSAVLightingShow::StoreTimecodeEvent(float Seconds, int32 CueNumber)
{
	if (!FMath::IsFinite(Seconds) || Seconds<0 || Seconds>86400 || !Data.Cues.ContainsByPredicate([&](const auto& C) { return C.Number==CueNumber; })) return false;
	Modify();
	if (auto* Existing=Data.Timecode.FindByPredicate([&](const auto& E) { return FMath::IsNearlyEqual(E.Seconds,Seconds); })) Existing->CueNumber=CueNumber;
	else Data.Timecode.Add({Seconds,CueNumber});
	Data.Timecode.Sort([](const auto& A,const auto& B) { return A.Seconds<B.Seconds; }); Changed(); return true;
}
bool ATSAVLightingShow::DeleteTimecodeEvent(float Seconds)
{
	Modify(); const int32 Count=Data.Timecode.RemoveAll([&](const auto& Event) { return FMath::IsNearlyEqual(Event.Seconds,Seconds); });
	if (Count) Changed(); return Count>0;
}
void ATSAVLightingShow::StartTimeline() { Player().bShowClock=false; SeekTimeline(0); Player().bTimeline=!Stack().Timecode.IsEmpty(); Player().bPaused=false; }
void ATSAVLightingShow::SeekTimeline(float Seconds)
{
	if (!FMath::IsFinite(Seconds) || Seconds<0) return;
	const bool bWasRunning=Player().bTimeline;
	Stop(); Player().TimelineTime=0;
	for (const auto& Event : Stack().Timecode) {
		if (Event.Seconds>Seconds) break;
		Player().CueTime += Event.Seconds-Player().TimelineTime; EvaluateCue();
		DispatchCue(Event.CueNumber); Player().TimelineTime=Event.Seconds;
	}
	Player().CueTime += Seconds-Player().TimelineTime; Player().TimelineTime=Seconds; EvaluateCue(); Flush(); Player().bTimeline=bWasRunning;
}
void ATSAVLightingShow::AdvanceTimeline(float DeltaSeconds)
{
	const float End=Player().TimelineTime+DeltaSeconds;
	for (const auto& Event : Stack().Timecode) {
		if (Event.Seconds<=Player().TimelineTime || Event.Seconds>End) continue;
		Player().CueTime += Event.Seconds-Player().TimelineTime; EvaluateCue(); DispatchCue(Event.CueNumber); Player().TimelineTime=Event.Seconds;
	}
	Player().CueTime += End-Player().TimelineTime; Player().TimelineTime=End; EvaluateCue();
}
#if WITH_EDITOR
void ATSAVLightingShow::PostEditUndo() { Super::PostEditUndo(); bSceneEditMode=false; ResetPlayers(); bLoop=Data.bLoop; ++Revision; }
#endif
