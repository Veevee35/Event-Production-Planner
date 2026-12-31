// Copyright TSAV. All Rights Reserved.

#include "Project/TSAVProjectSubsystem.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Scene/TSAVEventEdit.h"
#include "TSAVHistory.h"
#include "TSAVOutputPolicy.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Timeline/TSAVTimeline.h"
#include "Lighting/TSAVHouseLights.h"
#include "Lighting/TSAVLightingShow.h"
#include "Laser/TSAVLaserPreview.h"
#include "JsonObjectConverter.h"

#include "TSAVPrevisRuntime.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVVideoSwitcher.h"
#include "TSAVStateSerializable.h"
#include "UI/TSAVProjectBrowserWidget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVProjectSubsystem)

namespace TSAVProject::Private
{
	constexpr int32 CurrentFormatVersion = 1;

	TSharedRef<FJsonObject> VectorToJson(const FVector& Vector)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("x"), Vector.X);
		Json->SetNumberField(TEXT("y"), Vector.Y);
		Json->SetNumberField(TEXT("z"), Vector.Z);
		return Json;
	}

	FVector JsonToVector(const TSharedPtr<FJsonObject>& Json, const FVector& DefaultValue)
	{
		if (!Json)
		{
			return DefaultValue;
		}
		return FVector(
			Json->GetNumberField(TEXT("x")),
			Json->GetNumberField(TEXT("y")),
			Json->GetNumberField(TEXT("z")));
	}

	TSharedRef<FJsonObject> TransformToJson(const FTransform& Transform)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetObjectField(TEXT("location"), VectorToJson(Transform.GetLocation()));
		const FRotator Rotation = Transform.Rotator();
		TSharedRef<FJsonObject> RotationJson = MakeShared<FJsonObject>();
		RotationJson->SetNumberField(TEXT("pitch"), Rotation.Pitch);
		RotationJson->SetNumberField(TEXT("yaw"), Rotation.Yaw);
		RotationJson->SetNumberField(TEXT("roll"), Rotation.Roll);
		Json->SetObjectField(TEXT("rotation"), RotationJson);
		Json->SetObjectField(TEXT("scale"), VectorToJson(Transform.GetScale3D()));
		return Json;
	}

	bool ValidTransformJson(const TSharedPtr<FJsonObject>& Json)
	{
		if (!Json) return false;
		for (const TCHAR* Group : {TEXT("location"),TEXT("rotation"),TEXT("scale")}) {
			const TSharedPtr<FJsonObject>* Object=nullptr;
			if (!Json->TryGetObjectField(Group,Object)) return false;
			const TArray<FString> Keys=FString(Group)==TEXT("rotation")?TArray<FString>{TEXT("pitch"),TEXT("yaw"),TEXT("roll")}:TArray<FString>{TEXT("x"),TEXT("y"),TEXT("z")};
			for (const auto& Key : Keys) { double Value=0; if (!(*Object)->TryGetNumberField(Key,Value) || !FMath::IsFinite(Value)) return false; }
		}
		return true;
	}

	FTransform JsonToTransform(const TSharedPtr<FJsonObject>& Json)
	{
		if (!Json)
		{
			return FTransform::Identity;
		}
		const TSharedPtr<FJsonObject>* LocationJson = nullptr;
		const TSharedPtr<FJsonObject>* RotationJson = nullptr;
		const TSharedPtr<FJsonObject>* ScaleJson = nullptr;
		Json->TryGetObjectField(TEXT("location"), LocationJson);
		Json->TryGetObjectField(TEXT("rotation"), RotationJson);
		Json->TryGetObjectField(TEXT("scale"), ScaleJson);
		FRotator Rotation = FRotator::ZeroRotator;
		if (RotationJson && *RotationJson)
		{
			Rotation.Pitch = (*RotationJson)->GetNumberField(TEXT("pitch"));
			Rotation.Yaw = (*RotationJson)->GetNumberField(TEXT("yaw"));
			Rotation.Roll = (*RotationJson)->GetNumberField(TEXT("roll"));
		}
		return FTransform(
			Rotation,
			JsonToVector(LocationJson ? *LocationJson : nullptr, FVector::ZeroVector),
			JsonToVector(ScaleJson ? *ScaleJson : nullptr, FVector::OneVector));
	}

	FString NormalizeProjectPath(const FString& RequestedPath, const FString& FallbackPath)
	{
		FString Result = RequestedPath.IsEmpty() ? FallbackPath : RequestedPath;
		if (FPaths::IsRelative(Result))
		{
			Result = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("TSAV Projects"), Result);
		}
		if (!Result.EndsWith(TEXT(".tsav"), ESearchCase::IgnoreCase))
		{
			Result += TEXT(".tsav");
		}
		Result = FPaths::ConvertRelativePathToFull(Result);
		FPaths::NormalizeFilename(Result);
		return Result;
	}

	void ClearSelections(UGameInstance* Game)
	{
		if (!Game) return;
		for (ULocalPlayer* Player : Game->GetLocalPlayers())
		{
			if (auto* Selection = ULocalPlayer::GetSubsystem<UTSAVSelectionSubsystem>(Player))
				Selection->ClearSelection();
		}
	}
}

void UTSAVProjectSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	NewProject();
	if (!FApp::IsUnattended())
	{
		CheckpointTimer=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,[this](float){
			if (bDirty && !IsEngineExitRequested())
			{
				UWorld* W=GetWorld();
				auto* T=W?W->GetSubsystem<UTSAVTimeline>():nullptr;
				if (T && !T->Playing() && !T->RecordingCamera() && !T->RecordingMovement() && !T->ControlledId().IsValid())
					if (!Checkpoint()) UE_LOG(LogTSAVPrevisRuntime,Warning,TEXT("Unable to update draft. Last good checkpoint retained."));
			}
			return true;
		}),45.f);
	}
}

void UTSAVProjectSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(CheckpointTimer);
	Super::Deinitialize();
}

void UTSAVProjectSubsystem::ClearCheckpoint()
{
	if (!ActiveDraft.IsEmpty()) IFileManager::Get().Delete(*ActiveDraft,false);
	ActiveDraft.Reset();
}

bool UTSAVProjectSubsystem::Checkpoint()
{
	if (!bDirty) return false;
	if (ActiveDraft.IsEmpty())
	{
		const FString Stem=FPaths::MakeValidFileName(ProjectName.Left(60)) + TEXT("-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ActiveDraft=GetProjectsDirectory()/TEXT("Recovery")/(Stem+TEXT(".draft"));
	}
	return WriteProject(ActiveDraft,true);
}

bool UTSAVProjectSubsystem::OpenDraft(const FString& Path)
{
	LoadProblem.Reset();
	if (!GetWorld() || !Path.EndsWith(TEXT(".draft")) ||
		!FPaths::IsSamePath(FPaths::GetPath(Path),GetProjectsDirectory()/TEXT("Recovery"))) return false;
	if (auto* Policy=UTSAVOutputPolicy::Find(this))
	{
		auto* World=GetWorld();
		auto* Time=World->GetSubsystem<UTSAVTimeline>();
		if (Time) { Time->Arm(false,false); Time->Arm(true,false); }
		Policy->LockAll();
		if (auto* Out=World->GetSubsystem<UTSAVArtNetOutput>()) Out->Stop();
		for(TActorIterator<ATSAVLightingShow> It(World);It;++It)It->bNetworkOutput=false;
		for(TActorIterator<ATSAVVideoSwitcher> It(World);It;++It)It->StopNDIProgram();
		if (!LoadInternal(Path,true)) return false;
		for(TActorIterator<ATSAVLightingShow> It(World);It;++It)It->bNetworkOutput=false;
		for(TActorIterator<ATSAVVideoSwitcher> It(World);It;++It)It->StopNDIProgram();
		return true;
	}
	return false;
}

void UTSAVProjectSubsystem::NewProject(const FString& InProjectName)
{
	ClearCheckpoint();
	Venue.Blocks.Reset();
	if (auto* CurrentWorld=GetWorld()) if (auto* Timeline=CurrentWorld->GetSubsystem<UTSAVTimeline>()) Timeline->Restore({});
	if(auto* ActiveWorld=GetWorld()) if(auto* Art=ActiveWorld->GetSubsystem<UTSAVArtNetOutput>()) Art->Stop();
	TSAVProject::Private::ClearSelections(GetGameInstance());
	if (UWorld* World = GetWorld())
	{
		TArray<AActor*> ActorsToDestroy;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->FindComponentByClass<UTSAVSceneObjectComponent>())
			{
				ActorsToDestroy.Add(*It);
			}
		}
		for (AActor* Actor : ActorsToDestroy)
		{
			Actor->Destroy();
		}
	}

	PlanSession = FGuid::NewGuid();
	PlanRevision = 0;
	PlanJson = TEXT("{}");
	EventSetup.Reset();
	if(auto* World=GetWorld())World->GetSubsystem<UTSAVHouseLights>()->Restore(FTSAVHouseSettings{});
	ProjectId = FGuid::NewGuid();
	ProjectName = InProjectName.IsEmpty() ? TEXT("Untitled Show") : InProjectName;
	CurrentProjectPath.Reset();
	bDirty = false;
	if (UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr)
	{
		Commands->LockedBooking.Reset();
		Commands->ClearHistory();
	}
	OnProjectChanged.Broadcast();
}

FString UTSAVProjectSubsystem::GetProjectsDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("TSAV Projects")));
}

bool UTSAVProjectSubsystem::IsProjectNameValid(const FString& Name, FString& Problem)
{
	Problem.Reset();
	if (Name.TrimStartAndEnd().IsEmpty() || Name.Len() > 100)
	{
		Problem = TEXT("Enter an event name between 1 and 100 characters.");
		return false;
	}
	// Windows allows ordinary event punctuation such as "A & B", "#" and "@". The
	// engine's asset-name helper would strip them and collapse distinct event names.
	bool bReserved = Name.EndsWith(TEXT(".")) || Name != Name.TrimStartAndEnd();
	for (const TCHAR Character : Name)
	{
		if (Character < 32 || FCString::Strchr(TEXT("<>:\"/\\|?*"), Character)) bReserved = true;
	}
	if (bReserved)
	{
		Problem = TEXT("Use a file name without slashes, reserved characters or a trailing period.");
		return false;
	}
	int32 Dot = Name.Len();
	if (!Name.FindChar(TEXT('.'), Dot)) Dot = Name.Len();
	const FString Stem = Name.Left(Dot).TrimEnd().ToUpper();
	if (Stem == TEXT("CON") || Stem == TEXT("PRN") || Stem == TEXT("AUX") || Stem == TEXT("NUL")
		|| (Stem.Len() == 4 && (Stem.StartsWith(TEXT("COM")) || Stem.StartsWith(TEXT("LPT"))) && FChar::IsDigit(Stem[3])))
	{
		Problem = TEXT("Windows reserves this file name. Choose another event name.");
		return false;
	}
	return true;
}

void UTSAVProjectSubsystem::SetProjectName(const FString& NewName)
{
	const FString Trimmed = NewName.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || (Trimmed == ProjectName && CurrentProjectPath.IsEmpty())) return;
	ProjectName = Trimmed;
	CurrentProjectPath.Reset();
	bDirty = true;
	GuardWindowClose();
	OnProjectChanged.Broadcast();
}

bool UTSAVProjectSubsystem::SaveNamedProject(const FString& Name)
{
	FString Problem;
	if (!IsProjectNameValid(Name, Problem)) return false;
	const FString OldName = ProjectName;
	ProjectName = Name;
	if (SaveProject(GetDefaultProjectPath())) return true;
	ProjectName = OldName;
	return false;
}

void UTSAVProjectSubsystem::GuardWindowClose()
{
#if !WITH_EDITOR
	// The standalone window may be created after game-instance initialization.
	if (FApp::IsUnattended()) return;
	auto* Viewport = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr;
	if (!Viewport || Viewport->OnWindowCloseRequested().IsBound()) return;
	Viewport->OnWindowCloseRequested().BindWeakLambda(this, [this]
	{
		if (!bDirty || !GetGameInstance()) return true;
		auto* Player = GetGameInstance()->GetFirstLocalPlayerController();
		if (!Player) return true;
		UTSAVProjectBrowserWidget::Open(Player, ETSAVProjectAction::Quit);
		return !UTSAVProjectBrowserWidget::IsOpen(Player);
	});
#endif
}

void UTSAVProjectSubsystem::MarkDirty(const bool bInDirty)
{
	if (bDirty == bInDirty)
	{
		return;
	}

	bDirty = bInDirty;
	if (bDirty) GuardWindowClose();
	OnProjectChanged.Broadcast();
}

bool UTSAVProjectSubsystem::SaveProject(const FString& FilePath)
{
	return WriteProject(FilePath,false);
}

bool UTSAVProjectSubsystem::WriteProject(const FString& FilePath,bool bDraft)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const FString TargetPath = bDraft ? FilePath : TSAVProject::Private::NormalizeProjectPath(FilePath, CurrentProjectPath.IsEmpty() ? GetDefaultProjectPath() : CurrentProjectPath);
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("formatVersion"), TSAVProject::Private::CurrentFormatVersion);
	TSharedRef<FJsonObject> ProjectJson = MakeShared<FJsonObject>();
	ProjectJson->SetStringField(TEXT("id"), ProjectId.ToString(EGuidFormats::DigitsWithHyphens));
	ProjectJson->SetStringField(TEXT("name"), ProjectName);
	Root->SetObjectField(TEXT("project"), ProjectJson);
	Root->SetStringField(TEXT("showPlan"), PlanJson);
	// Use the same geometry for linked operations as the open room.
	// Saved actor data remains authoritative when the room is reopened.
	if (auto* Planning = GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
	{
		auto Inventory=Planning->Snapshot();
		Inventory->SetNumberField(TEXT("planningVersion"),2);
		Root->SetObjectField(TEXT("inventoryScene"),Inventory);
	}
	if (!EventSetup.IsEmpty()) Root->SetStringField(TEXT("eventSetup"), EventSetup);

	TArray<TSharedPtr<FJsonValue>> Objects;
	TSet<FGuid> SavedIds;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const UTSAVSceneObjectComponent* SceneObject = It->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!SceneObject)
		{
			continue;
		}

		if (!SceneObject->ObjectId.IsValid() || SavedIds.Contains(SceneObject->ObjectId) || !It->GetActorTransform().IsValid())
		{
			UE_LOG(LogTSAVPrevisRuntime, Warning, TEXT("Refusing to save invalid or duplicate scene object %s."), *It->GetName());
			return false;
		}
		SavedIds.Add(SceneObject->ObjectId);
		TSharedRef<FJsonObject> ObjectJson = MakeShared<FJsonObject>();
		ObjectJson->SetStringField(TEXT("id"), SceneObject->ObjectId.ToString(EGuidFormats::DigitsWithHyphens));
		ObjectJson->SetStringField(TEXT("class"), It->GetClass()->GetPathName());
		ObjectJson->SetNumberField(TEXT("type"), static_cast<uint8>(SceneObject->ObjectType));
		ObjectJson->SetObjectField(TEXT("transform"), TSAVProject::Private::TransformToJson(It->GetActorTransform()));
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetStringField(TEXT("displayName"), SceneObject->DisplayName.ToString());
		Properties->SetBoolField(TEXT("locked"), SceneObject->bLocked);
		Properties->SetBoolField(TEXT("visible"), SceneObject->bVisible);
		ObjectJson->SetObjectField(TEXT("properties"), Properties);
		if (const ITSAVStateSerializable* Serializable = Cast<ITSAVStateSerializable>(*It))
		{
			ObjectJson->SetStringField(TEXT("customState"), Serializable->CaptureTSAVState());
		}
		Objects.Add(MakeShared<FJsonValueObject>(ObjectJson));
	}
	Root->SetArrayField(TEXT("objects"), Objects);
	Root->SetArrayField(TEXT("videoRoutes"), TArray<TSharedPtr<FJsonValue>>());
	const auto Settings=MakeShared<FJsonObject>();
	const auto House=MakeShared<FJsonObject>();
	const auto& Lighting=World->GetSubsystem<UTSAVHouseLights>()->GetSettings();
	if(!FJsonObjectConverter::UStructToJsonObject(FTSAVHouseSettings::StaticStruct(),&Lighting,House,0,0))return false;
	Settings->SetObjectField(TEXT("houseLights"),House);
	if (!Venue.Valid()) return false;
	auto VenueJson=FJsonObjectConverter::UStructToJsonObject(Venue);
	if (!VenueJson) return false;
	Settings->SetObjectField(TEXT("venueDMX"),VenueJson.ToSharedRef());
	Root->SetObjectField(TEXT("settings"),Settings);
	if (auto* Timeline=World->GetSubsystem<UTSAVTimeline>())
	{
		// A file that fails the load-time limits must never replace a working show.
		if (!Timeline->GetData().Validate()) return false;
		auto TimelineJson=FJsonObjectConverter::UStructToJsonObject(Timeline->GetData());
		if (!TimelineJson) return false;
		Root->SetObjectField(TEXT("timeline"),TimelineJson);
	}

	FString Output;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	if (!FJsonSerializer::Serialize(Root, Writer))
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Could not serialize project JSON for %s."), *TargetPath);
		return false;
	}
	const FString TargetDirectory = FPaths::GetPath(TargetPath);
	if (!IFileManager::Get().MakeDirectory(*TargetDirectory, true) && !IFileManager::Get().DirectoryExists(*TargetDirectory))
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Could not create project directory %s."), *TargetDirectory);
		return false;
	}
	IFileManager& Files = IFileManager::Get();
	const FString TempPath = FPaths::CreateTempFilename(*TargetDirectory, TEXT("event-"), TEXT(".tmp"));
	ON_SCOPE_EXIT { if (Files.FileExists(*TempPath)) Files.Delete(*TempPath); };
	if (!FFileHelper::SaveStringToFile(Output, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Could not write temporary project for %s."), *TargetPath);
		return false;
	}
	// Recovery drafts never advance history, change the active file or clear dirty state.
	if (bDraft) return Files.Move(*TargetPath,*TempPath,true,false);
	// The latest .bak remains compatible with the project browser. Archive
	// a separate immutable copy before replacing the last working room.
	const FString BackupPath = TargetPath + TEXT(".bak");
	const bool bExists = Files.FileExists(*TargetPath);
	if (bExists && (Files.IsReadOnly(*TargetPath) || !TSAVHistory::Archive(TargetPath) || Files.Copy(*BackupPath, *TargetPath, true, false) != COPY_OK))
	{
		UE_LOG(LogTSAVPrevisRuntime, Warning, TEXT("Could not back up %s. Original preserved."), *TargetPath);
		return false;
	}
	if (!Files.Move(*TargetPath, *TempPath, true, false))
	{
		if (bExists && !Files.FileExists(*TargetPath)) Files.Copy(*TargetPath, *BackupPath, false, false);
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Could not write project file %s (system error %d)."), *TargetPath, FPlatformMisc::GetLastError());
		return false;
	}

	if (bExists) TSAVHistory::Prune(TargetPath);
	ClearCheckpoint();
	CurrentProjectPath = TargetPath;
	bDirty = false;
	if (auto* Planning = GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>()) Planning->SavedShowChanged();
	OnProjectChanged.Broadcast();
	return true;
}

FString UTSAVProjectSubsystem::LightingPracticePath()
{
	const FString File=TEXT("Scene-Stack-Practice.tsav");
	const FString Package=FPaths::ConvertRelativePathToFull(FPaths::RootDir()/TEXT("Guide")/File);
	return FPaths::FileExists(Package)?Package:FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Docs/Guide")/File);
}

bool UTSAVProjectSubsystem::OpenLightingPractice()
{
	// A template always opens with a fresh project ID and no associated save path.
	if(!LoadInternal(LightingPracticePath(),true))return false;
	SetProjectName(TEXT("My Lighting Show"));
	return true;
}

bool UTSAVProjectSubsystem::LoadProject(const FString& FilePath)
{
	const FString TargetPath = TSAVProject::Private::NormalizeProjectPath(FilePath, CurrentProjectPath.IsEmpty() ? GetDefaultProjectPath() : CurrentProjectPath);
	return LoadInternal(TargetPath, false);
}

bool UTSAVProjectSubsystem::RecoverProject(const FString& FilePath)
{
	LoadProblem.Reset();
	if (FilePath.IsEmpty()) return false;
	return LoadInternal(TSAVProject::Private::NormalizeProjectPath(FilePath, FString()) + TEXT(".bak"), true);
}

bool UTSAVProjectSubsystem::LoadInternal(const FString& TargetPath, bool bRecover)
{
	LoadProblem.Reset();
	auto Reject = [this](const TCHAR* Field, const TCHAR* Reason)
	{
		LoadProblem = FString::Printf(TEXT("%s (%s)"), Reason, Field);
		UE_LOG(LogTSAVPrevisRuntime, Warning, TEXT("TSAV_PROJECT_REJECT %s"), *LoadProblem);
		return false;
	};
	UWorld* World = GetWorld();
	FString Input;
	if (!World || !FFileHelper::LoadFileToString(Input, *TargetPath))
	{
		return Reject(TEXT("file"),TEXT("Could not read this show"));
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Input);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root)
	{
		return Reject(TEXT("file"),TEXT("Incomplete or invalid show data"));
	}
	int32 FormatVersion = 0;
	if (!Root->TryGetNumberField(TEXT("formatVersion"), FormatVersion) || FormatVersion < 1 || FormatVersion > TSAVProject::Private::CurrentFormatVersion)
	{
		return Reject(TEXT("formatVersion"),TEXT("Unsupported show version"));
	}

	// Legacy rooms can omit these fields. When present, validate their
	// payloads before spawning actors, changing outputs or clearing a draft.
	FString LoadedPlan=TEXT("{}"), LoadedSetup;
	if (Root->HasField(TEXT("showPlan")))
	{
		if (!Root->HasTypedField<EJson::String>(TEXT("showPlan")) || !Root->TryGetStringField(TEXT("showPlan"), LoadedPlan))
			return Reject(TEXT("showPlan"),TEXT("Invalid planning data type"));
		if (LoadedPlan.IsEmpty()) LoadedPlan=TEXT("{}");
		TSharedPtr<FJsonObject> Plan;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(LoadedPlan),Plan) || !Plan ||
			(Plan->HasField(TEXT("state")) && !Plan->HasTypedField<EJson::Object>(TEXT("state"))))
			return Reject(TEXT("showPlan"),TEXT("The saved plan is incomplete or unreadable"));
	}
	if (Root->HasField(TEXT("eventSetup")))
	{
		FTSAVEventRecipe Recipe;
		if (!Root->HasTypedField<EJson::String>(TEXT("eventSetup")) || !Root->TryGetStringField(TEXT("eventSetup"),LoadedSetup) ||
			(!LoadedSetup.IsEmpty() && !FTSAVEventEdit::DecodeRecipe(LoadedSetup,Recipe)))
			return Reject(TEXT("eventSetup"),TEXT("The saved event layout is invalid or unsupported"));
	}

	TArray<AActor*> ActorsToDestroy;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->FindComponentByClass<UTSAVSceneObjectComponent>())
		{
			ActorsToDestroy.Add(*It);
		}
	}
	const TSharedPtr<FJsonObject>* ProjectJson = nullptr;
	FGuid LoadedProjectId; FString LoadedIdText, LoadedProjectName;
	if (!Root->TryGetObjectField(TEXT("project"), ProjectJson)
		|| !(*ProjectJson)->TryGetStringField(TEXT("id"), LoadedIdText) || !FGuid::Parse(LoadedIdText, LoadedProjectId) || !LoadedProjectId.IsValid()
		|| !(*ProjectJson)->TryGetStringField(TEXT("name"), LoadedProjectName)) return Reject(TEXT("project"),TEXT("Invalid project identity"));
	const TArray<TSharedPtr<FJsonValue>>* Objects = nullptr;
	if (!Root->TryGetArrayField(TEXT("objects"), Objects)) return Reject(TEXT("objects"),TEXT("Missing scene object list"));
	FTSAVHouseSettings Lighting;
	const TSharedPtr<FJsonObject>* Settings=nullptr;
	const TSharedPtr<FJsonObject>* House=nullptr;
	if (Root->HasField(TEXT("settings")) && !Root->TryGetObjectField(TEXT("settings"),Settings))
		return Reject(TEXT("settings"),TEXT("Invalid show settings"));
	if(Settings && (*Settings)->HasField(TEXT("houseLights")))
	{
		if(!(*Settings)->TryGetObjectField(TEXT("houseLights"),House) ||
			!FJsonObjectConverter::JsonObjectToUStruct(House->ToSharedRef(),&Lighting,0,0) || !Lighting.IsValid())
			return Reject(TEXT("settings.houseLights"),TEXT("Invalid house lighting settings"));
	}
	FTSAVVenuePatch VenueCopy;
	if (Settings && (*Settings)->HasField(TEXT("venueDMX")))
	{
		const TSharedPtr<FJsonObject>* SavedVenue=nullptr;
		if (!(*Settings)->TryGetObjectField(TEXT("venueDMX"),SavedVenue) ||
			!FJsonObjectConverter::JsonObjectToUStruct(SavedVenue->ToSharedRef(),&VenueCopy,0,0) || !VenueCopy.Valid())
			return Reject(TEXT("settings.venueDMX"),TEXT("Invalid venue DMX reservations"));
	}
	FTSAVTimelineData Schedule;
	if (Root->HasField(TEXT("timeline")))
	{
		const TSharedPtr<FJsonObject>* TimelineJson=nullptr;
		if (!Root->TryGetObjectField(TEXT("timeline"),TimelineJson) ||
			!FJsonObjectConverter::JsonObjectToUStruct(TimelineJson->ToSharedRef(),&Schedule,0,0) || !Schedule.Validate())
			return Reject(TEXT("timeline"),TEXT("Invalid timeline data"));
	}
	// Stage and validate every replacement before destroying the current scene.
	TArray<AActor*> StagedActors;
	TSet<FGuid> SeenIds;
	bool bCommitted = false;
	const bool bWasDirty = bDirty;
	ON_SCOPE_EXIT
	{
		if (!bCommitted)
		{
			for (AActor* Actor : StagedActors) Actor->Destroy();
			// A staged switcher may already have published to existing walls with matching IDs.
			for (TActorIterator<ATSAVMediaSurfaceActor> It(World); It; ++It) It->RefreshMedia();
			bDirty = bWasDirty;
		}
	};
	if (Root->TryGetArrayField(TEXT("objects"), Objects) && Objects)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Objects)
		{
			const TSharedPtr<FJsonObject> ObjectJson = Value && Value->Type==EJson::Object ? Value->AsObject() : nullptr;
			if (!ObjectJson)
			{
				return false;
			}
			FString ClassPath, ObjectIdText; FGuid ObjectId;
			if (!ObjectJson->TryGetStringField(TEXT("class"), ClassPath) || !ObjectJson->TryGetStringField(TEXT("id"), ObjectIdText)
				|| !FGuid::Parse(ObjectIdText, ObjectId) || !ObjectId.IsValid() || SeenIds.Contains(ObjectId))
				return Reject(TEXT("objects.id"),TEXT("Invalid or duplicate scene object"));
			SeenIds.Add(ObjectId);
			// Projects describe the runtime's scene actors. Never spawn arbitrary gameplay or editor classes.
			if (!ClassPath.StartsWith(TEXT("/Script/TSAVPrevisRuntime.TSAV")) && !ClassPath.StartsWith(TEXT("/Script/TSAVLEDTools.TSAV"))
				&& ClassPath != TEXT("/Script/Engine.PointLight") && ClassPath != TEXT("/Script/Engine.SpotLight")
				&& ClassPath != TEXT("/Script/Engine.RectLight")) return false;
			UClass* ActorClass = FindObject<UClass>(nullptr, *ClassPath);
			if (!ActorClass || !ActorClass->IsChildOf(AActor::StaticClass()) || ActorClass->HasAnyClassFlags(CLASS_Abstract)
				|| (!ActorClass->ImplementsInterface(UTSAVStateSerializable::StaticClass())
					&& ClassPath != TEXT("/Script/TSAVPrevisRuntime.TSAVSceneObjectActor") && !ClassPath.StartsWith(TEXT("/Script/Engine."))))
			{
				return false;
			}
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const TSharedPtr<FJsonObject>* TransformJson = nullptr;
			ObjectJson->TryGetObjectField(TEXT("transform"), TransformJson);
			if (!TSAVProject::Private::ValidTransformJson(TransformJson?*TransformJson:nullptr)) return false;
			int32 ObjectType=0;
			if (!ObjectJson->TryGetNumberField(TEXT("type"),ObjectType) || !StaticEnum<ETSAVObjectType>()->IsValidEnumValue(ObjectType)) return false;
			const TSharedPtr<FJsonObject>* Properties = nullptr; FString DisplayName; bool bLocked=false,bVisible=true;
			if (!ObjectJson->TryGetObjectField(TEXT("properties"),Properties)
				|| !(*Properties)->TryGetStringField(TEXT("displayName"),DisplayName) || !(*Properties)->TryGetBoolField(TEXT("locked"),bLocked)
				|| !(*Properties)->TryGetBoolField(TEXT("visible"),bVisible)) return false;
			AActor* Actor = World->SpawnActor<AActor>(ActorClass, TSAVProject::Private::JsonToTransform(TransformJson ? *TransformJson : nullptr), SpawnParameters);
			if (Actor) StagedActors.Add(Actor);
			UTSAVSceneObjectComponent* SceneObject = UTSAVSceneObjectComponent::EnsureForActor(Actor);
			if (!SceneObject)
			{
				return false;
			}
			SceneObject->ObjectId = ObjectId;
			SceneObject->ObjectType = static_cast<ETSAVObjectType>(ObjectType);
			if (Properties && *Properties)
			{
				// Only migrate exact stock labels. Keep custom names, IDs and file paths intact.
				if (Actor->IsA<ATSAVLightingShow>() && DisplayName.Equals(TEXT("TSAV Lighting Show"), ESearchCase::CaseSensitive))
					DisplayName = TEXT("Lighting Show");
				else if (Actor->IsA<ATSAVLaserPreview>() && DisplayName.Equals(TEXT("TSAV Laser Projector"), ESearchCase::CaseSensitive))
					DisplayName = TEXT("Laser Projector");
				SceneObject->DisplayName = FText::FromString(DisplayName);
				SceneObject->bLocked = bLocked;
				SceneObject->SetObjectVisible(bVisible);
			}
			FString CustomState;
			if (ITSAVStateSerializable* Serializable = Cast<ITSAVStateSerializable>(Actor))
			{
				if (!ObjectJson->TryGetStringField(TEXT("customState"), CustomState) || CustomState.IsEmpty()
					|| !Serializable->RestoreTSAVState(CustomState)) return false;
			}
			else if (ObjectJson->HasField(TEXT("customState"))) return false;
		}
	}

	if(auto* ActiveWorld=GetWorld()) if(auto* Art=ActiveWorld->GetSubsystem<UTSAVArtNetOutput>()) Art->Stop();
	TSAVProject::Private::ClearSelections(GetGameInstance());
	if (auto* Timeline=World->GetSubsystem<UTSAVTimeline>()) Timeline->Restore(MoveTemp(Schedule));
	for (AActor* Actor : ActorsToDestroy) Actor->Destroy();
	bCommitted = true;
	if (!ActiveDraft.IsEmpty() && !FPaths::IsSamePath(ActiveDraft,TargetPath)) ClearCheckpoint();
	ActiveDraft.Reset();
	Venue=MoveTemp(VenueCopy);
	World->GetSubsystem<UTSAVHouseLights>()->Restore(Lighting);
	PlanSession = FGuid::NewGuid();
	PlanRevision = 0;
	PlanJson = MoveTemp(LoadedPlan);
	EventSetup = MoveTemp(LoadedSetup);
	ProjectId = bRecover ? FGuid::NewGuid() : LoadedProjectId;
	ProjectName = bRecover ? LoadedProjectName.Left(88) + TEXT(" (recovered)") : LoadedProjectName;
	// Resolve cross-actor video routes after every switcher and camera has been restored.
	// A staged router can initially resolve a saved ID to a retiring camera.
	// Rebind Preview and Aux captures too, even when no wall monitors them.
	for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It) It->RefreshOutputs();
	for (TActorIterator<ATSAVMediaSurfaceActor> It(World); It; ++It)
	{
		It->RefreshMedia();
	}

	CurrentProjectPath = bRecover ? FString() : TargetPath;
	bDirty = bRecover;
	if (bDirty) GuardWindowClose();
	if (UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr)
	{
		Commands->LockedBooking.Reset();
		Commands->ClearHistory();
	}
	OnProjectChanged.Broadcast();
	return true;
}

FString UTSAVProjectSubsystem::GetDefaultProjectPath() const
{
	FString Problem;
	const FString SafeProjectName = IsProjectNameValid(ProjectName, Problem) ? ProjectName : TEXT("Untitled Show");
	return FPaths::Combine(GetProjectsDirectory(), SafeProjectName + TEXT(".tsav"));
}
