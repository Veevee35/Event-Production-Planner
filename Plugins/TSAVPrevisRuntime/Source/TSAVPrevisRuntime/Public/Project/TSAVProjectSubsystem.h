// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "TSAVDMXPatchPlan.h"
#include "Containers/Ticker.h"
#include "TSAVProjectSubsystem.generated.h"

USTRUCT()
struct FTSAVVenuePatch
{
	GENERATED_BODY()
	UPROPERTY() TArray<FIntVector> Blocks; // Universe, first address, last address inclusive
	bool Valid() const;
	static FTSAVVenuePatch* For(UWorld* World);
	static void Append(UWorld* World,TArray<TSAVDMXPatchPlan::FRange>& Occupied);
	static void Reserve(UWorld* World,TArray<FIntPoint>& Used);
	static bool Skip(UWorld* World,int32 Span,int32& Universe,int32& Address);
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTSAVProjectChanged);

/** Owns the active document identity and application-wide dirty state. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVProjectSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	FTSAVVenuePatch Venue;
	bool Checkpoint();
	FString DraftPath() const { return ActiveDraft; }
	bool OpenDraft(const FString& Path);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Project")
	void NewProject(const FString& InProjectName = TEXT("Untitled Show"));

	// Session and revision prevent stale planner tabs from overwriting another edit.
	// Generated layout and object identities. Separate from web planner revisions.
	FString EventSetup;
	FString PlanJson = TEXT("{}");
	FGuid PlanSession;
	int32 PlanRevision = 0;

	/** Name a new or copied event without clearing the scene or writing to an earlier document. */
	void SetProjectName(const FString& NewName);

	static FString GetProjectsDirectory();
	static FString LightingPracticePath();
	bool OpenLightingPractice();
	static bool IsProjectNameValid(const FString& Name, FString& Problem);
	bool SaveNamedProject(const FString& Name);
	/** Open a .tsav.bak as an unsaved copy, keeping both versions intact. */
	bool RecoverProject(const FString& FilePath);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Project")
	void MarkDirty(bool bInDirty = true);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Project")
	bool SaveProject(const FString& FilePath = FString());

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Project")
	bool LoadProject(const FString& FilePath = FString());
	const FString& GetLoadProblem() const { return LoadProblem; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Project")
	FString GetCurrentProjectPath() const { return CurrentProjectPath; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Project")
	FString GetDefaultProjectPath() const;

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Project")
	FGuid GetProjectId() const { return ProjectId; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Project")
	FString GetProjectName() const { return ProjectName; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Project")
	bool IsDirty() const { return bDirty; }

	UPROPERTY(BlueprintAssignable, Category = "Event Production Planner|Project")
	FTSAVProjectChanged OnProjectChanged;

private:
	FTSTicker::FDelegateHandle CheckpointTimer;
	FString ActiveDraft;
	FString LoadProblem;
	void ClearCheckpoint();
	bool WriteProject(const FString& FilePath,bool bDraft);
	bool LoadInternal(const FString& TargetPath, bool bRecover);
	void GuardWindowClose();

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Project")
	FGuid ProjectId;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Project")
	FString ProjectName;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Project")
	bool bDirty = false;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Project")
	FString CurrentProjectPath;
};
