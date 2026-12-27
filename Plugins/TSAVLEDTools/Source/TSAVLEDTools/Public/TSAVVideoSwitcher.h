// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"

#include "TSAVVideoSwitcher.generated.h"

class UMediaSource;
class USceneComponent;
class UStaticMeshComponent;
class UStreamMediaSource;
class UTexture;
class FTSAVNDIProgram;
class FTSAVBusFeed;
class FTSAVSpoutReceiver;

UENUM(BlueprintType)
enum class ETSAVVideoInputKind : uint8
{
	MediaAsset UMETA(DisplayName = "Media Source Asset"),
	StreamUrl UMETA(DisplayName = "Stream / NDI / Spout URL"),
	CameraFeed UMETA(DisplayName = "Camera Feed"),
	StillImage UMETA(DisplayName = "Still image"),
};

USTRUCT(BlueprintType)
struct TSAVLEDTOOLS_API FTSAVVideoInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Input")
	FGuid InputId;

	/** Optional backup for a Preview-first loss drill. Session state stays in the local monitor. */
	UPROPERTY()
	FGuid StandbyId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Input")
	FText Label;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Input")
	ETSAVVideoInputKind Kind = ETSAVVideoInputKind::MediaAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Input")
	TObjectPtr<UMediaSource> MediaSource;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Input")
	FString StreamUrl;

	/** Stable provider ID used to reconnect camera feeds after loading a project. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Input")
	FGuid ProviderId;

	UPROPERTY(Transient)
	TObjectPtr<AActor> ProviderActor;

	/** Empty for the built-in stage background. User images stay on disk. */
	UPROPERTY()
	FString StillPath;

	/** Speaker notes are separate from public stills, even for the same file. */
	UPROPERTY()
	FGuid NotesOwnerId;

	UPROPERTY(Transient)
	TObjectPtr<UTexture> StillTexture;

	UPROPERTY(Transient)
	bool bStillUnavailable = false;
};

USTRUCT(BlueprintType)
struct TSAVLEDTOOLS_API FTSAVVideoBus
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Bus")
	FName Name = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Video Bus")
	FGuid SelectedInputId;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTSAVVideoBusChanged, FName, BusName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTSAVVideoInputsChanged);

/** Runtime video router with discoverable inputs and Program/Preview/Aux buses. */
UCLASS(Blueprintable, meta = (DisplayName = "Video Switcher"))
class TSAVLEDTOOLS_API ATSAVVideoSwitcher final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()

public:
	ATSAVVideoSwitcher();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Video|Identity")
	FGuid SwitcherId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Video|Discovery")
	bool bAutoDiscoverSources = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Video|Inputs")
	TArray<FTSAVVideoInput> Inputs;

	/** Camera input IDs in tile order. Unlisted cameras follow in input order. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Video|Multiview")
	TArray<FGuid> MultiviewOrder;

	/** Empty resets to automatic order. This never changes an input or bus. */
	bool SetMultiviewOrder(const TArray<FGuid>& Order);
	int32 TileWidth=640;
	int32 TileRate=15;
	bool SetStandby(FGuid Primary,FGuid Standby);
	FGuid GetStandby(FGuid Primary) const;
	bool CueStandby(FGuid Primary);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Video|Buses")
	TArray<FTSAVVideoBus> Buses;

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Inputs")
	int32 DiscoverSources();

	/** Register one newly placed camera after its permanent provider ID and label exist. */
	void RegisterCameraInput(AActor* Actor);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Inputs")
	FGuid AddStreamInput(const FText& Label, const FString& StreamUrl);

	/** Discovery never adds an input, starts playback or changes a crosspoint. */
	void ListExternalSources(TArray<FString>& NDI, TArray<FString>& Spout, FString& NDIStatus, FString& SpoutStatus);
	FGuid AddExternalInput(const FString& Url, const FText& Label=FText::GetEmpty());
	FString GetExternalStatus(FGuid InputId);

	/** Add the camera-independent background once without taking a live bus. */
	FGuid EnsureBackdropInput();
	FGuid AddStillInput(const FString& Path, FString& Error, FGuid NotesOwnerId = FGuid());

	/** Each confidence monitor can follow a source independently of all four shared outputs. */
	static bool IsConfidenceBus(FName BusName);
	FName SetConfidenceInput(FGuid MonitorId, FGuid InputId);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Inputs")
	bool RemoveInput(FGuid InputId);

	/** Remove every input supplied by a provider actor (for example, a deleted camera). */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Inputs")
	int32 RemoveProviderInputs(FGuid ProviderId);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Routing")
	bool SetBusInput(FName BusName, FGuid InputId);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Routing")
	void Cut();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Video|Routing")
	void AutoTransition();

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Video|Routing")
	FGuid GetBusInputId(FName BusName) const;

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Video|Routing")
	FText GetBusInputLabel(FName BusName) const;

	/** Reapply all current bus outputs to their routed video walls. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Event Production Planner|Video|Routing")
	void RefreshOutputs();

	/** Reapply buses that currently use the specified provider. */
	void RefreshOutputsForProvider(FGuid ProviderId);

	UMediaSource* GetOutputMediaSource(FName BusName);
	UTexture* GetOutputTexture(FName BusName);

	/** The monitor and the network sender share one decoder per bus, even across windows. */
	TSharedPtr<FTSAVBusFeed> AcquireBusFeed(FName BusName);
	UTexture* SampleBusFeed(const TSharedPtr<FTSAVBusFeed>& Feed, FString& Status);

	/** Network output is opt-in for this session and is never serialized into a show. */
	void StartNDIProgram(const FString& Name);
	void StopNDIProgram();
	bool IsNDIProgramActive() const { return NDIProgram.IsValid(); }
	FString GetNDIProgramStatus() const;
	const FString& GetNDIProgramName() const { return NDIProgramName; }
#if !UE_BUILD_SHIPPING
	bool ValidateNDIProgramOffline();
	bool ValidateExternalInputsOffline();
	bool ValidateSpoutReceiverOffline();
	bool ValidateMultiviewOrderOffline();
#endif

	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;

	UPROPERTY(BlueprintAssignable, Category = "Event Production Planner|Video|Routing")
	FTSAVVideoBusChanged OnBusChanged;

	UPROPERTY(BlueprintAssignable, Category = "Event Production Planner|Video|Inputs")
	FTSAVVideoInputsChanged OnInputsChanged;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	friend class ATSAVMediaSurfaceActor;
	void NormalizeConfiguration();
	FTSAVVideoInput* FindInput(FGuid InputId);
	const FTSAVVideoInput* FindInput(FGuid InputId) const;
	FTSAVVideoBus* FindBus(FName BusName);
	const FTSAVVideoBus* FindBus(FName BusName) const;
	AActor* ResolveProvider(FTSAVVideoInput& Input);
	UMediaSource* ResolveMediaSource(FTSAVVideoInput& Input);
	UTexture* ResolveStill(FTSAVVideoInput& Input);
	void BroadcastBusChanged(FName BusName);
	void UpdateRealtimeProviders(bool bReleaseAll = false);
	TMap<FName,TWeakPtr<FTSAVBusFeed>> BusFeeds;
	TMap<FGuid,TSharedPtr<FTSAVSpoutReceiver>> SpoutReceivers;
	TArray<FString> RecentNDI, RecentSpout;
	FString RecentNDIStatus, RecentSpoutStatus;
	double NextExternalScan = 0.;
	void UpdateSpoutReceivers(const TSet<FGuid>& Active);
	void TickSpoutReceivers();
	UTexture* GetSpoutTexture(FGuid Id) const;
	TSharedPtr<FTSAVNDIProgram> NDIProgram;
	FString NDIProgramName = TEXT("Event Production Planner PGM");
	FString NDIError;
	TArray<TWeakObjectPtr<AActor>> RealtimeProviders;
	void NormalizeBusSelections();
	int32 PruneUnavailableProviderInputs();

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Video|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Video|Components")
	TObjectPtr<UStaticMeshComponent> ConsoleBody;

	UPROPERTY(Transient)
	TMap<FGuid, TObjectPtr<UStreamMediaSource>> RuntimeStreamSources;
};
