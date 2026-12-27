// Copyright TSAV. All Rights Reserved.

#include "Interaction/TSAVCommandSubsystem.h"

#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVPlacement.h"
#include "Imports/TSAVRoomBounds.h"
#include "Imports/TSAVModel.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Interaction/TSAVSceneObjectActor.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Dom/JsonObject.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TSAVDMXFixture.h"
#include "TSAVStateSerializable.h"
#include "TSAVVideoSwitcher.h"
#include "TSAVMediaSurfaceActor.h"
#include "Video/TSAVCameraActor.h"
#include "Scene/TSAVCameraRiser.h"
#include "Scene/TSAVEventBuilder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVCommandSubsystem)

namespace TSAVCommands::Private
{
	AActor* FindActorById(UWorld* World, const FGuid& ObjectId);

	static bool IsVenue(const AActor* Actor)
	{
		const auto* Info=IsValid(Actor)?Actor->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
		return Info && Info->ObjectType==ETSAVObjectType::Venue;
	}

	static bool FitPlacement(const TArray<AActor*>& Actors)
	{
		// The room defines the reference frame. A complete show is fitted by the builder
		// before the cable routes are created, never translated a second time here.
		if (Actors.ContainsByPredicate(IsVenue)) return true;
		FVector Shift;
		if (!TSAVPlacement::Fit(Actors,Shift)) return false;
		if (!Shift.IsNearlyZero())
			for (AActor* Actor:Actors) Actor->AddActorWorldOffset(Shift,false,nullptr,ETeleportType::TeleportPhysics);
		return true;
	}

	struct FActorSnapshot
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UWorld> World;
		FString ClassPath;
		FTransform Transform;
		FGuid ObjectId;
		FText DisplayName;
		ETSAVObjectType ObjectType = ETSAVObjectType::Unknown;
		bool bLocked = false;
		bool bVisible = true;
		FString CustomState;

		static FActorSnapshot Capture(AActor* InActor)
		{
			FActorSnapshot Snapshot;
			if (!IsValid(InActor))
			{
				return Snapshot;
			}

			Snapshot.Actor = InActor;
			Snapshot.World = InActor->GetWorld();
			Snapshot.ClassPath = InActor->GetClass()->GetPathName();
			Snapshot.Transform = InActor->GetActorTransform();
			if (const UTSAVSceneObjectComponent* SceneObject = InActor->FindComponentByClass<UTSAVSceneObjectComponent>())
			{
				Snapshot.ObjectId = SceneObject->ObjectId;
				Snapshot.DisplayName = SceneObject->DisplayName;
				Snapshot.ObjectType = SceneObject->ObjectType;
				Snapshot.bLocked = SceneObject->bLocked;
				Snapshot.bVisible = SceneObject->bVisible;
			}
			if (const ITSAVStateSerializable* Serializable = Cast<ITSAVStateSerializable>(InActor))
			{
				Snapshot.CustomState = Serializable->CaptureTSAVState();
			}
			return Snapshot;
		}

		void Destroy()
		{
			// A later delete/undo can recreate an object under the same scene id.
			AActor* Live = Actor.IsValid() ? Actor.Get() : FindActorById(World.Get(), ObjectId);
			if (Live) Live->Destroy();
		}

		AActor* Spawn()
		{
			UWorld* TargetWorld = World.Get();
			UClass* ActorClass = LoadObject<UClass>(nullptr, *ClassPath);
			if (!TargetWorld || !ActorClass || !ActorClass->IsChildOf(AActor::StaticClass()))
			{
				return nullptr;
			}

			FActorSpawnParameters SpawnParameters;
			SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* SpawnedActor = TargetWorld->SpawnActor<AActor>(ActorClass, Transform, SpawnParameters);
			if (UTSAVSceneObjectComponent* SceneObject = UTSAVSceneObjectComponent::EnsureForActor(SpawnedActor))
			{
				SceneObject->ObjectId = ObjectId.IsValid() ? ObjectId : FGuid::NewGuid();
				SceneObject->DisplayName = DisplayName;
				SceneObject->ObjectType = ObjectType;
				SceneObject->bLocked = bLocked;
				SceneObject->SetObjectVisible(bVisible);
			}
			if (ITSAVStateSerializable* Serializable = Cast<ITSAVStateSerializable>(SpawnedActor))
			{
				if (CustomState.IsEmpty())
				{
					CustomState = Serializable->CaptureTSAVState();
				}
				else
				{
					Serializable->RestoreTSAVState(CustomState);
				}
			}
			// Construction runs before a camera has its final label and restored ID.
			// Register it here so add, duplicate and redo all update an open console.
			if (auto* Camera = Cast<ATSAVCameraActor>(SpawnedActor))
				for (TActorIterator<ATSAVVideoSwitcher> It(TargetWorld); It; ++It)
					It->RegisterCameraInput(Camera);
			Actor = SpawnedActor;
			return SpawnedActor;
		}
	};

	AActor* FindActorById(UWorld* World, const FGuid& ObjectId)
	{
		if (!World || !ObjectId.IsValid())
		{
			return nullptr;
		}
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (const UTSAVSceneObjectComponent* SceneObject = It->FindComponentByClass<UTSAVSceneObjectComponent>())
			{
				if (SceneObject->ObjectId == ObjectId)
				{
					return *It;
				}
			}
		}
		return nullptr;
	}
}

class UTSAVCommandSubsystem::ITSAVCommand
{
public:
	virtual ~ITSAVCommand() = default;
	virtual void Execute() = 0;
	virtual void Undo() = 0;
	virtual FText GetDescription() const = 0;
	virtual AActor* GetAffectedActor() const = 0;
};

namespace TSAVCommands::Private
{
	class FBatchCommand final : public UTSAVCommandSubsystem::ITSAVCommand
	{
	public:
		TArray<TSharedPtr<UTSAVCommandSubsystem::ITSAVCommand>> Commands;
		FText Description;
		TFunction<void(bool)> ToggleExtras;
		virtual void Execute() override
		{
			for (const auto& Command : Commands) Command->Execute();
			if (ToggleExtras) ToggleExtras(true);
		}
		virtual void Undo() override
		{
			if (ToggleExtras) ToggleExtras(false);
			for (int32 I=Commands.Num()-1; I>=0; --I) Commands[I]->Undo();
		}
		virtual FText GetDescription() const override { return Description; }
		virtual AActor* GetAffectedActor() const override { return Commands.IsEmpty() ? nullptr : Commands[0]->GetAffectedActor(); }
	};
	class FSpawnCommand final : public UTSAVCommandSubsystem::ITSAVCommand
	{
	public:
		FSpawnCommand(FActorSnapshot InSnapshot, FText InDescription)
			: Snapshot(MoveTemp(InSnapshot)), Description(MoveTemp(InDescription)) {}
		virtual void Execute() override { Snapshot.Spawn(); }
		virtual void Undo() override { Snapshot.Destroy(); }
		virtual FText GetDescription() const override { return Description; }
		virtual AActor* GetAffectedActor() const override { return Snapshot.Actor.Get(); }
		AActor* GetActor() const { return Snapshot.Actor.Get(); }
		void RememberPlacement() { if (AActor* Actor=GetActor()) Snapshot.Transform=Actor->GetActorTransform(); }
	private:
		FActorSnapshot Snapshot;
		FText Description;
	};

	class FDeleteCommand final : public UTSAVCommandSubsystem::ITSAVCommand
	{
	public:
		explicit FDeleteCommand(AActor* Actor) : Snapshot(FActorSnapshot::Capture(Actor))
		{
			// Camera destruction prunes its switcher inputs and can change Program/Preview.
			// Capture only affected routers so undo restores the user's live crosspoints.
			if (const auto* Camera = Cast<ATSAVCameraActor>(Actor))
			{
				for (TActorIterator<ATSAVVideoSwitcher> It(Actor->GetWorld()); It; ++It)
				{
					if (It->Inputs.ContainsByPredicate([Camera](const FTSAVVideoInput& Input) { return Input.ProviderId == Camera->CameraId; }))
						SwitcherStates.Add(It->SwitcherId, It->CaptureTSAVState());
				}
			}
		}
		virtual void Execute() override { Snapshot.Destroy(); }
		virtual void Undo() override
		{
			if (!Snapshot.Spawn() || SwitcherStates.IsEmpty()) return;
			for (TActorIterator<ATSAVVideoSwitcher> It(Snapshot.World.Get()); It; ++It)
			{
				if (const FString* State = SwitcherStates.Find(It->SwitcherId)) It->RestoreTSAVState(*State);
			}
		}
		virtual FText GetDescription() const override { return NSLOCTEXT("TSAVPreVis", "DeleteCommand", "Delete Object"); }
		virtual AActor* GetAffectedActor() const override { return Snapshot.Actor.Get(); }
	private:
		FActorSnapshot Snapshot;
		TMap<FGuid, FString> SwitcherStates;
	};

	class FTransformCommand final : public UTSAVCommandSubsystem::ITSAVCommand
	{
	public:
		FTransformCommand(AActor* InActor, const FTransform& InBefore, const FTransform& InAfter, FText InDescription)
			: Actor(InActor), World(InActor ? InActor->GetWorld() : nullptr), Before(InBefore), After(InAfter), Description(MoveTemp(InDescription))
		{
			if (const UTSAVSceneObjectComponent* SceneObject = InActor ? InActor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr)
			{
				ObjectId = SceneObject->ObjectId;
			}
		}
		virtual void Execute() override { Apply(After); }
		virtual void Undo() override { Apply(Before); }
		virtual FText GetDescription() const override { return Description; }
		virtual AActor* GetAffectedActor() const override { return Resolve(); }
	private:
		AActor* Resolve() const { return Actor.IsValid() ? Actor.Get() : FindActorById(World.Get(), ObjectId); }
		void Apply(const FTransform& Transform) { if (AActor* Target = Resolve()) { Target->SetActorTransform(Transform, false, nullptr, ETeleportType::TeleportPhysics); } }
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UWorld> World;
		FGuid ObjectId;
		FTransform Before;
		FTransform After;
		FText Description;
	};

	class FCustomStateCommand final : public UTSAVCommandSubsystem::ITSAVCommand
	{
	public:
		FCustomStateCommand(AActor* InActor, FString InBefore, FString InAfter, FText InDescription)
			: Actor(InActor), World(InActor ? InActor->GetWorld() : nullptr), Before(MoveTemp(InBefore)), After(MoveTemp(InAfter)), Description(MoveTemp(InDescription))
		{
			if (const UTSAVSceneObjectComponent* SceneObject = InActor ? InActor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr)
			{
				ObjectId = SceneObject->ObjectId;
			}
		}
		virtual void Execute() override { Apply(After); }
		virtual void Undo() override { Apply(Before); }
		virtual FText GetDescription() const override { return Description; }
		virtual AActor* GetAffectedActor() const override { return Resolve(); }
	private:
		AActor* Resolve() const { return Actor.IsValid() ? Actor.Get() : FindActorById(World.Get(), ObjectId); }
		void Apply(const FString& State)
		{
			if (ITSAVStateSerializable* Serializable = Cast<ITSAVStateSerializable>(Resolve()))
			{
				Serializable->RestoreTSAVState(State);
			}
		}
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UWorld> World;
		FGuid ObjectId;
		FString Before;
		FString After;
		FText Description;
	};

	enum class EPropertyKind : uint8 { DisplayName, Locked, Visible };

	class FPropertyCommand final : public UTSAVCommandSubsystem::ITSAVCommand
	{
	public:
		FPropertyCommand(AActor* InActor, EPropertyKind InKind, FString InBefore, FString InAfter, FText InDescription)
			: Actor(InActor), World(InActor ? InActor->GetWorld() : nullptr), Kind(InKind), Before(MoveTemp(InBefore)), After(MoveTemp(InAfter)), Description(MoveTemp(InDescription))
		{
			if (const UTSAVSceneObjectComponent* SceneObject = InActor ? InActor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr)
			{
				ObjectId = SceneObject->ObjectId;
			}
		}
		virtual void Execute() override { Apply(After); }
		virtual void Undo() override { Apply(Before); }
		virtual FText GetDescription() const override { return Description; }
		virtual AActor* GetAffectedActor() const override { return Resolve(); }
	private:
		AActor* Resolve() const { return Actor.IsValid() ? Actor.Get() : FindActorById(World.Get(), ObjectId); }
		void Apply(const FString& Value)
		{
			if (UTSAVSceneObjectComponent* SceneObject = Resolve() ? Resolve()->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr)
			{
				switch (Kind)
				{
				case EPropertyKind::DisplayName: SceneObject->DisplayName = FText::FromString(Value); break;
				case EPropertyKind::Locked: SceneObject->bLocked = Value.ToBool(); break;
				case EPropertyKind::Visible: SceneObject->SetObjectVisible(Value.ToBool()); break;
				}
			}
		}
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UWorld> World;
		FGuid ObjectId;
		EPropertyKind Kind;
		FString Before;
		FString After;
		FText Description;
	};
}

void UTSAVCommandSubsystem::Deinitialize()
{
	ClearHistory();
	Super::Deinitialize();
}

AActor* UTSAVCommandSubsystem::SpawnSceneObject(UWorld* World, const FTransform& Transform, const FText& DisplayName)
{
	return SpawnActorClass(World, ATSAVSceneObjectActor::StaticClass(), Transform,
		DisplayName.IsEmpty() ? NSLOCTEXT("TSAVPreVis", "DefaultCubeName", "Scene Cube") : DisplayName,
		ETSAVObjectType::Scenic);
}

AActor* UTSAVCommandSubsystem::SpawnActorClass(
	UWorld* World,
	TSubclassOf<AActor> ActorClass,
	const FTransform& Transform,
	const FText& DisplayName,
	const ETSAVObjectType ObjectType)
{
	if(ShowLocked()){return nullptr;}
	if (!World || !ActorClass)
	{
		return nullptr;
	}
	TSAVCommands::Private::FActorSnapshot Snapshot;
	Snapshot.World = World;
	Snapshot.ClassPath = ActorClass->GetPathName();
	Snapshot.Transform = Transform;
	Snapshot.ObjectId = FGuid::NewGuid();
	Snapshot.DisplayName = DisplayName.IsEmpty() ? NSLOCTEXT("TSAVPreVis", "DefaultObjectName", "Scene Object") : DisplayName;
	Snapshot.ObjectType = ObjectType;
	const FText Description = FText::Format(NSLOCTEXT("TSAVPreVis", "SpawnNamedCommand", "Add {0}"), Snapshot.DisplayName);
	const TSharedRef<TSAVCommands::Private::FSpawnCommand> Command = MakeShared<TSAVCommands::Private::FSpawnCommand>(MoveTemp(Snapshot), Description);
	Command->Execute();
	if (!Command->GetActor()) return nullptr;
	if (!TSAVCommands::Private::FitPlacement({Command->GetActor()})) { Command->Undo(); return nullptr; }
	Command->RememberPlacement();
	StoreApplied(Command);
	return Command->GetActor();
}

bool UTSAVCommandSubsystem::FindFreePatch(UWorld* World, int32 Span, int32& Universe, int32& Address, const AActor* Ignore)
{
	if (!World || Span < 1 || Span > 512 || Universe < 1 || Universe > 63999 || Address < 1 || Address > 512) return false;
	TArray<FIntPoint> Used;
	for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
	{
		if (*It == Ignore) continue;
		const UDMXEntityFixturePatch* Patch = It->GetFixturePatch();
		if (!Patch || Patch->GetUniverseID() < 1 || Patch->GetUniverseID() > 63999) continue;
		const int32 Start = (Patch->GetUniverseID() - 1) * 512 + Patch->GetStartingChannel() - 1;
		Used.Emplace(Start, Start + Patch->GetChannelSpan());
	}
	FTSAVVenuePatch::Reserve(World,Used);
	Used.Sort([](FIntPoint A, FIntPoint B) { return A.X < B.X; });
	int32 Candidate = (Universe - 1) * 512 + Address - 1;
	auto FitUniverse = [&]() { if (Candidate % 512 + Span > 512) Candidate += 512 - Candidate % 512; };
	FitUniverse();
	for (FIntPoint Block : Used)
	{
		if (Candidate + Span <= Block.X) break;
		if (Block.Y > Candidate)
		{
			Candidate = Block.Y;
			FitUniverse();
		}
	}
	if (Candidate >= 63999 * 512) return false;
	Universe = 1 + Candidate / 512;
	Address = 1 + Candidate % 512;
	return true;
}

static TSharedPtr<TSAVCommands::Private::FSpawnCommand> MakeTSAVCopy(AActor* SourceActor, const FVector& WorldOffset)
{
	if (!IsValid(SourceActor))
	{
		return nullptr;
	}
	// The import dialog enforces one calibrated reference frame per project.
	if (const auto* Model=Cast<ATSAVModel>(SourceActor); Model && Model->GetSpec().HasRoomBounds()) return nullptr;
	TSAVCommands::Private::FActorSnapshot Snapshot = TSAVCommands::Private::FActorSnapshot::Capture(SourceActor);
	Snapshot.Actor = nullptr;
	Snapshot.ObjectId = FGuid::NewGuid();
	Snapshot.Transform.AddToTranslation(WorldOffset);
	Snapshot.DisplayName = FText::Format(NSLOCTEXT("TSAVPreVis", "DuplicateName", "{0} Copy"), Snapshot.DisplayName);
	// Allocate independent routing identities before capturing the redo command.
	auto* Fixture = Cast<ATSAVDMXFixture>(SourceActor);
	const auto* Patch = Fixture ? Fixture->GetFixturePatch() : nullptr;
	const auto* Scenery=Cast<ATSAVEventScenery>(SourceActor);
	const bool bRiser=Scenery && Scenery->GetSettings().Kind==ETSAVEventPiece::CameraRiser;
	if (Patch || SourceActor->IsA<ATSAVCameraActor>() || SourceActor->IsA<ATSAVVideoSwitcher>() || bRiser)
	{
		TSharedPtr<FJsonObject> State;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Snapshot.CustomState), State) || !State) return nullptr;
		if (Patch)
		{
			int32 Universe = Patch->GetUniverseID(), Address = Patch->GetStartingChannel();
			if (!UTSAVCommandSubsystem::FindFreePatch(SourceActor->GetWorld(), Patch->GetChannelSpan(), Universe, Address)) return nullptr;
			State->SetNumberField(TEXT("universe"), Universe);
			State->SetNumberField(TEXT("address"), Address);
		}
		else if (SourceActor->IsA<ATSAVCameraActor>())
		{
			State->SetStringField(TEXT("cameraId"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
			State->SetStringField(TEXT("label"), Snapshot.DisplayName.ToString());
			State->SetBoolField(TEXT("viscaEnabled"), false);
		}
		else if (bRiser) State->RemoveField(TEXT("cameraParts")); // A copy must never move the original cameras.
		else State->SetStringField(TEXT("switcherId"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
		Snapshot.CustomState.Reset();
		if (!FJsonSerializer::Serialize(State.ToSharedRef(), TJsonWriterFactory<>::Create(&Snapshot.CustomState))) return nullptr;
	}
	const TSharedRef<TSAVCommands::Private::FSpawnCommand> Command = MakeShared<TSAVCommands::Private::FSpawnCommand>(
		MoveTemp(Snapshot), NSLOCTEXT("TSAVPreVis", "DuplicateCommand", "Duplicate Object"));
	return Command;
}

AActor* UTSAVCommandSubsystem::DuplicateActor(AActor* SourceActor, const FVector& WorldOffset)
{
	const auto Copy=MakeTSAVCopy(SourceActor,WorldOffset);
	if (!Copy) return nullptr;
	Copy->Execute();
	if (!Copy->GetActor()) return nullptr;
	if (!TSAVCommands::Private::FitPlacement({Copy->GetActor()})) { Copy->Undo(); return nullptr; }
	Copy->RememberPlacement();
	StoreApplied(Copy.ToSharedRef());
	return Copy->GetActor();
}

static bool TSAVAllowsGroupEdit(AActor* Actor)
{
	const auto* Tag=IsValid(Actor)?Actor->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
	return Tag && !Tag->bLocked;
}

bool UTSAVCommandSubsystem::DuplicateActors(const TArray<AActor*>& Sources,TArray<AActor*>& OutCopies,const FVector& WorldOffset)
{
	if(ShowLocked()){return false;}
	OutCopies.Reset();
	auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>();
	Batch->Description=FText::FromString(TEXT("Duplicate selection"));
	for (AActor* Actor:Sources)
	{
		if(!TSAVAllowsGroupEdit(Actor)) continue;
		// Create copies sequentially so the next fixture sees the previous patch.
		const auto Copy=MakeTSAVCopy(Actor,WorldOffset);
		if(Copy) Copy->Execute();
		if(!Copy || !Copy->GetActor())
		{
			Batch->Undo();
			OutCopies.Reset();
			return false;
		}
		Batch->Commands.Add(Copy);
		OutCopies.Add(Copy->GetActor());
	}
	if(Batch->Commands.IsEmpty()) return false;
	if(!TSAVCommands::Private::FitPlacement(OutCopies))
	{
		Batch->Undo();
		OutCopies.Reset();
		return false;
	}
	for (const auto& Copy:Batch->Commands)
		StaticCastSharedPtr<TSAVCommands::Private::FSpawnCommand>(Copy)->RememberPlacement();
	StoreApplied(Batch);
	return true;
}

bool UTSAVCommandSubsystem::DeleteActors(const TArray<AActor*>& Actors)
{
	if(ShowLocked()){return false;}
	auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>();
	Batch->Description=FText::FromString(TEXT("Delete selection"));
	// Snapshot all dependent actors before the first deletion can alter a switcher.
	for(AActor* Actor:Actors)
		if(TSAVAllowsGroupEdit(Actor)) Batch->Commands.Add(MakeShared<TSAVCommands::Private::FDeleteCommand>(Actor));
	if(Batch->Commands.IsEmpty()) return false;
	ExecuteAndStore(Batch);
	return true;
}

bool UTSAVCommandSubsystem::SetSelectionTransform(AActor* Primary,const FTransform& NewTransform,const FText& Description)
{
	if(ShowLocked()){return false;}
	if(!TSAVAllowsGroupEdit(Primary) || !NewTransform.IsValid() || Primary->GetActorTransform().Equals(NewTransform)) return false;
	BeginTransformTransaction(Primary);
	UpdateTransformTransaction(Primary,NewTransform);
	const bool bMoved=!Primary->GetActorTransform().Equals(TransactionStartTransform);
	EndTransformTransaction(Primary,Description);
	return bMoved;
}

bool UTSAVCommandSubsystem::DeleteActor(AActor* Actor)
{
	if(ShowLocked()){return false;}
	if (!IsValid(Actor) || !Actor->FindComponentByClass<UTSAVSceneObjectComponent>())
	{
		return false;
	}
	ExecuteAndStore(MakeShared<TSAVCommands::Private::FDeleteCommand>(Actor));
	return true;
}

bool UTSAVCommandSubsystem::SetActorTransform(AActor* Actor, const FTransform& NewTransform, const FText& Description)
{
	if(ShowLocked()){return false;}
	if (!IsValid(Actor) || Actor->GetActorTransform().Equals(NewTransform))
	{
		return false;
	}
	if (!NewTransform.IsValid()) return false;
	BeginTransform(Actor,false);
	UpdateTransformTransaction(Actor,NewTransform);
	const bool bMoved=!Actor->GetActorTransform().Equals(TransactionStartTransform);
	EndTransformTransaction(Actor,Description);
	return bMoved;
}

bool UTSAVCommandSubsystem::SetDisplayName(AActor* Actor, const FText& NewDisplayName)
{
	if(ShowLocked()){return false;}
	UTSAVSceneObjectComponent* SceneObject = IsValid(Actor) ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	if (!SceneObject || NewDisplayName.IsEmpty() || SceneObject->DisplayName.EqualTo(NewDisplayName))
	{
		return false;
	}
	ExecuteAndStore(MakeShared<TSAVCommands::Private::FPropertyCommand>(Actor, TSAVCommands::Private::EPropertyKind::DisplayName,
		SceneObject->DisplayName.ToString(), NewDisplayName.ToString(), NSLOCTEXT("TSAVPreVis", "RenameCommand", "Rename Object")));
	return true;
}

bool UTSAVCommandSubsystem::SetLocked(AActor* Actor, const bool bLocked)
{
	if(ShowLocked()){return false;}
	UTSAVSceneObjectComponent* SceneObject = IsValid(Actor) ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	if (!SceneObject || SceneObject->bLocked == bLocked)
	{
		return false;
	}
	ExecuteAndStore(MakeShared<TSAVCommands::Private::FPropertyCommand>(Actor, TSAVCommands::Private::EPropertyKind::Locked,
		LexToString(SceneObject->bLocked), LexToString(bLocked), NSLOCTEXT("TSAVPreVis", "LockCommand", "Change Lock")));
	return true;
}

bool UTSAVCommandSubsystem::SetVisible(AActor* Actor, const bool bVisible)
{
	if(ShowLocked()){return false;}
	UTSAVSceneObjectComponent* SceneObject = IsValid(Actor) ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	if (!SceneObject || SceneObject->bVisible == bVisible)
	{
		return false;
	}
	ExecuteAndStore(MakeShared<TSAVCommands::Private::FPropertyCommand>(Actor, TSAVCommands::Private::EPropertyKind::Visible,
		LexToString(SceneObject->bVisible), LexToString(bVisible), NSLOCTEXT("TSAVPreVis", "VisibilityCommand", "Change Visibility")));
	return true;
}

bool UTSAVCommandSubsystem::CommitAppliedActorState(AActor* Actor, const FString& BeforeState, const FText& Description,FString* PlacementError)
{
	if(ShowLocked()){if(IsValid(Actor))if(auto* Saved=Cast<ITSAVStateSerializable>(Actor))Saved->RestoreTSAVState(BeforeState);return false;}
	if (PlacementError) PlacementError->Reset();
	ITSAVStateSerializable* Serializable = IsValid(Actor) ? Cast<ITSAVStateSerializable>(Actor) : nullptr;
	if (!Serializable)
	{
		return false;
	}
	const FString AfterState = Serializable->CaptureTSAVState();
	if (BeforeState == AfterState)
	{
		return false;
	}
	// Determine support from the original footprint, before a resize can
	// accidentally collect equipment from the new height or a neighboring deck.
	TArray<FTSAVStageSupport> Loads;
	const FVector Travel=FTSAVStageSupport::Resize(Actor,BeforeState,Loads);
	const FTransform BeforePose=Actor->GetActorTransform();
	TArray<AActor*> Changed={Actor};
	for (const auto& Load:Loads)
		if (AActor* Item=Load.Object.Get())
		{
			Item->AddActorWorldOffset(Travel,false,nullptr,ETeleportType::TeleportPhysics);
			Changed.Add(Item);
		}
	if (!TSAVCommands::Private::FitPlacement(Changed))
	{
		for (const auto& Load:Loads)
			if (AActor* Item=Load.Object.Get()) Item->SetActorTransform(Load.Before,false,nullptr,ETeleportType::TeleportPhysics);
		Serializable->RestoreTSAVState(BeforeState);
		if (PlacementError) *PlacementError=TEXT("This size exceeds the selected room surfaces. Reduce the dimensions or adjust the room bounds.");
		return false;
	}
	auto Revision=MakeShared<TSAVCommands::Private::FCustomStateCommand>(Actor,BeforeState,AfterState,Description);
	const bool bMoved=!BeforePose.Equals(Actor->GetActorTransform());
	if (Loads.IsEmpty() && !bMoved) StoreApplied(Revision);
	else
	{
		auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>();
		Batch->Description=Description;
		Batch->Commands.Add(Revision);
		if (bMoved) Batch->Commands.Add(MakeShared<TSAVCommands::Private::FTransformCommand>(Actor,BeforePose,Actor->GetActorTransform(),Description));
		for (const auto& Load:Loads)
		{
			if (AActor* Item=Load.Object.Get())
			{
				Batch->Commands.Add(MakeShared<TSAVCommands::Private::FTransformCommand>(Item,Load.Before,Item->GetActorTransform(),Description));
			}
		}
		StoreApplied(Batch);
	}
	return true;
}

bool UTSAVCommandSubsystem::CommitAppliedActorStates(const TArray<AActor*>& Actors, const TArray<FString>& BeforeStates,
	const FText& Description, const TArray<FTransform>& BeforeTransforms,AActor* AddedPart,AActor* RemovedPart)
{
	if(ShowLocked()){
        for(int32 I=0;I<Actors.Num();++I)if(IsValid(Actors[I]))
        {
            if(BeforeStates.IsValidIndex(I)&&!BeforeStates[I].IsEmpty())
                if(auto* Saved=Cast<ITSAVStateSerializable>(Actors[I]))Saved->RestoreTSAVState(BeforeStates[I]);
            if(BeforeTransforms.IsValidIndex(I))Actors[I]->SetActorTransform(BeforeTransforms[I]);
        }
        if(IsValid(AddedPart))AddedPart->Destroy();
        return false;}
	const bool bIncludeTransforms=!BeforeTransforms.IsEmpty();
	if (Actors.Num()!=BeforeStates.Num() || (bIncludeTransforms && Actors.Num()!=BeforeTransforms.Num())) return false;
	// The PA planner and fixed-mount aiming tools apply their pose before committing.
	// A room calibration already contains explicit per-object corrections.
	if (bIncludeTransforms && !Actors.ContainsByPredicate(TSAVCommands::Private::IsVenue))
	{
		for (int32 I=0; I<Actors.Num(); ++I)
		{
			AActor* Actor=Actors[I];
			if (!IsValid(Actor) || BeforeTransforms[I].Equals(Actor->GetActorTransform(),1.e-7)) continue;
			if (!TSAVCommands::Private::FitPlacement({Actor}))
			{
				for (int32 J=0; J<Actors.Num(); ++J)
				{
					if (!IsValid(Actors[J])) continue;
					if (auto* State=Cast<ITSAVStateSerializable>(Actors[J]); State && !BeforeStates[J].IsEmpty())
						State->RestoreTSAVState(BeforeStates[J]);
					Actors[J]->SetActorTransform(BeforeTransforms[J],false,nullptr,ETeleportType::TeleportPhysics);
				}
				return false;
			}
		}
	}
	auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>(); Batch->Description=Description;
	for (int32 I=0; I<Actors.Num(); ++I)
	{
		AActor* Actor=Actors[I];
		if (!IsValid(Actor)) return false;
		// Mixed changes, e.g. moving heads and fixed mounts, share one history
		// entry. An empty state with a transform records only the pose.
		if (!bIncludeTransforms || !BeforeStates[I].IsEmpty())
		{
			auto* Serializable=Cast<ITSAVStateSerializable>(Actor);
			if (!Serializable) return false;
			const FString After=Serializable->CaptureTSAVState();
			if (After!=BeforeStates[I]) Batch->Commands.Add(MakeShared<TSAVCommands::Private::FCustomStateCommand>(Actor,BeforeStates[I],After,Description));
		}
		if (bIncludeTransforms && !BeforeTransforms[I].Equals(Actor->GetActorTransform(),1.e-7))
			Batch->Commands.Add(MakeShared<TSAVCommands::Private::FTransformCommand>(Actor,BeforeTransforms[I],Actor->GetActorTransform(),Description));
	}
	// Optional accessory changes belong to the same undo step as their owner's state.
	if (IsValid(AddedPart))
		Batch->Commands.Add(MakeShared<TSAVCommands::Private::FSpawnCommand>(TSAVCommands::Private::FActorSnapshot::Capture(AddedPart),Description));
	if (IsValid(RemovedPart))
	{
		auto Delete=MakeShared<TSAVCommands::Private::FDeleteCommand>(RemovedPart);
		Delete->Execute();
		Batch->Commands.Add(Delete);
	}
	if (Batch->Commands.IsEmpty()) return false;
	StoreApplied(Batch); return true;
}

bool UTSAVCommandSubsystem::CommitSpawnedActor(AActor* Actor,const FText& Description)
{
	if(ShowLocked()){return false;}
	if (!IsValid(Actor)) return false;
	if (!TSAVCommands::Private::FitPlacement({Actor})) return false;
	StoreApplied(MakeShared<TSAVCommands::Private::FSpawnCommand>(TSAVCommands::Private::FActorSnapshot::Capture(Actor),Description)); return true;
}

bool UTSAVCommandSubsystem::CommitRoomPlacement(AActor* Room,const TArray<AActor*>& Moved,
	const TArray<FTransform>& Before,const FText& Description)
{
	if(ShowLocked()){return false;}
	if (!TSAVCommands::Private::IsVenue(Room) || Moved.Num()!=Before.Num()) return false;
	auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>();
	Batch->Description=Description;
	Batch->Commands.Add(MakeShared<TSAVCommands::Private::FSpawnCommand>(TSAVCommands::Private::FActorSnapshot::Capture(Room),Description));
	for (int32 I=0;I<Moved.Num();++I)
	{
		AActor* Actor=Moved[I];
		if (!IsValid(Actor) || !Before[I].IsValid()) return false;
		const FTransform Pose=Actor->GetActorTransform();
		if (Actor!=Room && !Pose.Equals(Before[I]))
			Batch->Commands.Add(MakeShared<TSAVCommands::Private::FTransformCommand>(Actor,Before[I],Pose,Description));
	}
	StoreApplied(Batch);
	return true;
}

bool UTSAVCommandSubsystem::CommitSpawnedActors(const TArray<AActor*>& Actors,const FText& Description,TFunction<void(bool)> ToggleExtras)
{
	if(ShowLocked()){return false;}
	if (Actors.IsEmpty()) return false;
	for (auto* Actor : Actors) if (!IsValid(Actor)) return false;
	if (!TSAVCommands::Private::FitPlacement(Actors)) return false;
	auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>(); Batch->Description=Description;
	for (auto* Actor : Actors) Batch->Commands.Add(MakeShared<TSAVCommands::Private::FSpawnCommand>(TSAVCommands::Private::FActorSnapshot::Capture(Actor),Description));
	Batch->ToggleExtras=MoveTemp(ToggleExtras);
	StoreApplied(Batch); return true;
}

void UTSAVCommandSubsystem::BeginTransformTransaction(AActor* Actor)
{
	BeginTransform(Actor,true);
}

void UTSAVCommandSubsystem::BeginTransform(AActor* Actor,bool bIncludeSelection)
{
	if(ShowLocked()){return;}
	CancelTransformTransaction();
	if(!IsValid(Actor))return;
	TransactionActor=Actor;
	TransactionStartTransform=Actor->GetActorTransform();
	bTransformTransactionActive=true;
	ULocalPlayer* Player=Actor->GetWorld()?Actor->GetWorld()->GetFirstLocalPlayerFromController():nullptr;
	auto* Selection=Player?Player->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
	if(bIncludeSelection && Selection && Selection->GetPrimarySelection()==Actor)
	{
		for(AActor* Member:Selection->GetSelectedActors())
			if(Member!=Actor && TSAVAllowsGroupEdit(Member))
				TransactionGroup.Add(FCompanion{Member,Member->GetActorTransform()});
	}
	// The regular selection path already handles every selected object.
	TSet<AActor*> ExplicitSelection;
	ExplicitSelection.Add(Actor);
	for (const auto& Member:TransactionGroup) ExplicitSelection.Add(Member.Actor.Get());
	// A deck drag moves both platforms, the support and any heads as a rigid group.
	// A camera selected directly remains independently aimable.
	for (AActor* Selected:ExplicitSelection.Array())
	{
		auto Rig=FTSAVCameraRiser::Find(Selected);
		if (!Rig.Riser) continue;
		Rig.Equipment.Add(Rig.Riser);
		if (Rig.Deck) Rig.Equipment.Add(Rig.Deck);
		for (AActor* Part:Rig.Equipment)
		{
			if (ExplicitSelection.Contains(Part)) continue;
			if (!TSAVAllowsGroupEdit(Part)) { CancelTransformTransaction(); return; }
			ExplicitSelection.Add(Part);
			TransactionGroup.Add(FCompanion{Part,Part->GetActorTransform()});
		}
	}
	for (AActor* Selected:ExplicitSelection)
		FTSAVStageSupport::Capture(Selected,ExplicitSelection,TransactionLoads);
}

void UTSAVCommandSubsystem::UpdateTransformTransaction(AActor* Actor,const FTransform& NewTransform)
{
	if(!bTransformTransactionActive || !IsValid(Actor) || Actor!=TransactionActor.Get() || !NewTransform.IsValid())return;
	FTransform Frame;
	FBox Interior(ForceInit);
	const bool bBounded=TSAVRoomBounds::Get(Actor->GetWorld(),Frame,Interior);
	TArray<AActor*> Changed;
	TArray<FTransform> LastValid;
	auto Apply=[&](AActor* Target,const FTransform& Pose)
	{
		if (bBounded)
		{
			Changed.Add(Target);
			LastValid.Add(Target->GetActorTransform());
		}
		Target->SetActorTransform(Pose,false,nullptr,ETeleportType::TeleportPhysics);
	};
	auto Reject=[&]()
	{
		// A turn or scale may no longer fit at any position. Retain the last
		// feasible drag frame, rather than stretching or splitting the group.
		for(int32 I=0; I<Changed.Num(); ++I)
			Changed[I]->SetActorTransform(LastValid[I],false,nullptr,ETeleportType::TeleportPhysics);
		OnObjectChanged.Broadcast(Actor);
	};
	Apply(Actor,NewTransform);
	if(!TransactionGroup.IsEmpty())
	{
		// Work in the primary object's original local axes. Use the original snapshot
		// on every mouse update to avoid cumulative rounding or grid snap drift.
		const FQuat Start=TransactionStartTransform.GetRotation();
		const FQuat Rotation=NewTransform.GetRotation()*Start.Inverse();
		FVector Ratio=FVector::OneVector;
		for(int Axis=0;Axis<3;++Axis)
			if(!FMath::IsNearlyZero(TransactionStartTransform.GetScale3D()[Axis]))
				Ratio[Axis]=NewTransform.GetScale3D()[Axis]/TransactionStartTransform.GetScale3D()[Axis];
		for(const auto& Member:TransactionGroup)
		{
			if(AActor* Target=Member.Actor.Get())
			{
				const FVector Offset=Start.UnrotateVector(Member.Before.GetLocation()-TransactionStartTransform.GetLocation());
				const FVector Position=NewTransform.GetLocation()+NewTransform.GetRotation().RotateVector(Offset*Ratio);
				const FTransform Next(Rotation*Member.Before.GetRotation(),Position,Member.Before.GetScale3D()*Ratio);
				Apply(Target,Next);
			}
		}
	}
	if(bBounded)
	{
		FVector Correction;
		ATSAVModel* Room=nullptr;
		for (auto* Item:Changed)
			if (auto* Model=Cast<ATSAVModel>(Item);Model && Model->GetSpec().HasRoomBounds()) Room=Model;
		if (Room)
		{
			// Moving an unlocked venue changes the coordinate frame. Constrain the room
			// itself against stationary scenery instead of moving locked equipment.
			TArray<AActor*> Contents;
			for (TActorIterator<AActor> It(Room->GetWorld());It;++It)
				if (*It!=Room && It->FindComponentByClass<UTSAVSceneObjectComponent>()) Contents.Add(*It);
			if (!TSAVPlacement::Fit(Contents,Room->GetInteriorFrame(),Interior,Correction)) { Reject();return; }
			if (!Correction.IsNearlyZero()) Room->AddActorWorldOffset(-Correction,false,nullptr,ETeleportType::TeleportPhysics);
		}
		else
		{
			if (!TSAVPlacement::Fit(Changed,Frame,Interior,Correction)) { Reject();return; }
			if (!Correction.IsNearlyZero())
				for(AActor* Item:Changed)
					if(!TSAVCommands::Private::IsVenue(Item)) Item->AddActorWorldOffset(Correction,false,nullptr,ETeleportType::TeleportPhysics);
		}
	}
	for (const auto& Load:TransactionLoads)
		if (Load.Base.IsValid() && Load.Object.IsValid())
		{
			// Preserve the original height-only stage carry policy. Planar movement
			// of the deck must never push equipment through an adjacent wall.
			Apply(Load.Object.Get(),Load.AtHeight(Load.Base->GetActorTransform()));
			if(bBounded)
			{
				FVector Correction;
				if (!TSAVPlacement::Fit({Load.Object.Get()},Frame,Interior,Correction) || !Correction.IsNearlyZero())
				{ Reject();return; }
			}
		}
	OnObjectChanged.Broadcast(Actor);
}

void UTSAVCommandSubsystem::EndTransformTransaction(AActor* Actor,const FText& Description)
{
	if(!bTransformTransactionActive || Actor!=TransactionActor.Get())return;
	if(!IsValid(Actor)){CancelTransformTransaction();return;}
	bTransformTransactionActive=false;
	TransactionActor=nullptr;
	auto Batch=MakeShared<TSAVCommands::Private::FBatchCommand>();
	Batch->Description=TransactionGroup.IsEmpty()?Description:FText::FromString(TEXT("Transform selection"));
	auto Add=[&](AActor* Target,const FTransform& Before)
	{
		if(Target && !Target->GetActorTransform().Equals(Before))
			Batch->Commands.Add(MakeShared<TSAVCommands::Private::FTransformCommand>(Target,Before,Target->GetActorTransform(),Description));
	};
	Add(Actor,TransactionStartTransform);
	for(const auto& Member:TransactionGroup) Add(Member.Actor.Get(),Member.Before);
	for (const auto& Load:TransactionLoads) Add(Load.Object.Get(),Load.Before);
	TransactionLoads.Reset();
	TransactionGroup.Reset();
	if(!Batch->Commands.IsEmpty()) StoreApplied(Batch);
}

void UTSAVCommandSubsystem::CancelTransformTransaction()
{
	const bool bNotify=bTransformTransactionActive;
	AActor* Active=TransactionActor.Get();
	bTransformTransactionActive=false;
	TransactionActor=nullptr;
	if(Active && bNotify)Active->SetActorTransform(TransactionStartTransform,false,nullptr,ETeleportType::TeleportPhysics);
	for(const auto& Member:TransactionGroup)
		if(AActor* Target=Member.Actor.Get())Target->SetActorTransform(Member.Before,false,nullptr,ETeleportType::TeleportPhysics);
	TransactionGroup.Reset();
	for (const auto& Load:TransactionLoads)
		if (Load.Object.IsValid()) Load.Object->SetActorTransform(Load.Before,false,nullptr,ETeleportType::TeleportPhysics);
	TransactionLoads.Reset();
	if(Active && bNotify) OnObjectChanged.Broadcast(Active);
}

bool UTSAVCommandSubsystem::Undo()
{
	if(ShowLocked()){return false;}
	CancelTransformTransaction();
	if (UndoStack.IsEmpty())
	{
		return false;
	}
	TSharedPtr<ITSAVCommand> Command = UndoStack.Pop();
	Command->Undo();
	RedoStack.Add(Command);
	NotifyMutation(Command->GetAffectedActor());
	return true;
}

bool UTSAVCommandSubsystem::Redo()
{
	if(ShowLocked()){return false;}
	CancelTransformTransaction();
	if (RedoStack.IsEmpty())
	{
		return false;
	}
	TSharedPtr<ITSAVCommand> Command = RedoStack.Pop();
	Command->Execute();
	UndoStack.Add(Command);
	NotifyMutation(Command->GetAffectedActor());
	return true;
}

void UTSAVCommandSubsystem::ClearHistory()
{
	UndoStack.Reset();
	RedoStack.Reset();
	CancelTransformTransaction();
	OnHistoryChanged.Broadcast();
}

FText UTSAVCommandSubsystem::GetUndoDescription() const
{
	return UndoStack.IsEmpty() ? FText::GetEmpty() : UndoStack.Last()->GetDescription();
}

FText UTSAVCommandSubsystem::GetRedoDescription() const
{
	return RedoStack.IsEmpty() ? FText::GetEmpty() : RedoStack.Last()->GetDescription();
}

void UTSAVCommandSubsystem::ExecuteAndStore(const TSharedRef<ITSAVCommand>& Command)
{
	Command->Execute();
	StoreApplied(Command);
}

void UTSAVCommandSubsystem::CommitEventEdit(const TArray<AActor*>& Old, const TArray<AActor*>& Staged, TFunction<void(bool)> Toggle)
{
	if(ShowLocked()){for(auto* NewActor:Staged)if(IsValid(NewActor))NewActor->Destroy();return;}
	using namespace TSAVCommands::Private;
	struct FExchange
	{
		TArray<FActorSnapshot> Before, After;
		TWeakObjectPtr<UWorld> World;
		TFunction<void(bool)> Extras;
		void Apply(bool bForward, bool bStaged=false)
		{
			UWorld* W=World.Get();
			if (!W) return;
			auto& From=bForward ? Before : After;
			auto& To=bForward ? After : Before;
			// Resolve the retiring copies before spawning actors with the same stable IDs.
			// Earlier delete/undo commands may have replaced the original instances.
			TArray<AActor*> Retiring;
			for (auto& Snapshot:From)
				if (auto* Actor=Snapshot.Actor.IsValid() ? Snapshot.Actor.Get() : FindActorById(W,Snapshot.ObjectId))
					Retiring.Add(Actor);
			if (!bStaged) for (auto& Snapshot:To) Snapshot.Spawn();
			for (auto* Actor:Retiring) Actor->Destroy();
			for (TActorIterator<ATSAVVideoSwitcher> It(W);It;++It)
			{
				if (It->bAutoDiscoverSources) It->DiscoverSources();
				It->RefreshOutputs();
			}
			for (TActorIterator<ATSAVMediaSurfaceActor> It(W);It;++It) It->RefreshMedia();
			if (!bStaged) Extras(bForward);
		}
	};
	auto Edit=MakeShared<FExchange>();
	Edit->World=GetWorld();
	Edit->Extras=MoveTemp(Toggle);
	// Do not invalidate selection, open tools or the live actor behind an unchanged
	// fixture. Also keep large, unchanged imported meshes out of the undo stack.
	TMap<FGuid,AActor*> Originals;
	for (auto* Actor:Old) Originals.Add(Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId,Actor);
	for (auto* Actor:Staged)
	{
		auto After=FActorSnapshot::Capture(Actor);
		AActor* Original=nullptr;
		if (Originals.RemoveAndCopyValue(After.ObjectId,Original))
		{
			auto Before=FActorSnapshot::Capture(Original);
			// A camera removal prunes router inputs as the old cameras retire. Capture
			// the router even if its pre-retirement state still looks unchanged.
			if (!Actor->IsA<ATSAVVideoSwitcher>() && Before.ClassPath==After.ClassPath && Before.Transform.Equals(After.Transform,.0001) &&
				Before.CustomState==After.CustomState && Before.DisplayName.EqualTo(After.DisplayName) &&
				Before.bLocked==After.bLocked && Before.bVisible==After.bVisible && Before.ObjectType==After.ObjectType)
			{
				Actor->Destroy();
				continue;
			}
			Edit->Before.Add(MoveTemp(Before));
		}
		Edit->After.Add(MoveTemp(After));
	}
	for (const auto& Item:Originals) Edit->Before.Add(FActorSnapshot::Capture(Item.Value));
	Edit->Apply(true,true);
	CommitSetting(FText::FromString(TEXT("Update show")), [Edit](bool bForward){Edit->Apply(bForward);});
}

void UTSAVCommandSubsystem::CommitSetting(const FText& Description,TFunction<void(bool)> Apply)
{
	if(ShowLocked()){if(Apply)Apply(false);return;}
	auto Command=MakeShared<TSAVCommands::Private::FBatchCommand>();
	Command->Description=Description;
	Command->ToggleExtras=MoveTemp(Apply);
	StoreApplied(Command);
}

void UTSAVCommandSubsystem::StoreApplied(const TSharedRef<ITSAVCommand>& Command)
{
	UndoStack.Add(Command);
	RedoStack.Reset();
	NotifyMutation(Command->GetAffectedActor());
}

void UTSAVCommandSubsystem::NotifyMutation(AActor* Actor)
{
	if (UTSAVProjectSubsystem* ProjectSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>() : nullptr)
	{
		ProjectSubsystem->MarkDirty();
	}
	if(ULocalPlayer* Player=GetGameInstance()?GetGameInstance()->GetFirstGamePlayer():nullptr)
		if(auto* Selection=Player->GetSubsystem<UTSAVSelectionSubsystem>()) Selection->PruneInvalid();
	OnObjectChanged.Broadcast(Actor);
	OnHistoryChanged.Broadcast();
}
