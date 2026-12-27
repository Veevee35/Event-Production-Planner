// Copyright TSAV. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVVideoSourceProvider.h"
#include "Timeline/TSAVTimeline.h"

#include "TSAVCameraActor.generated.h"

class FSocket;
class UCineCameraComponent;
class USceneCaptureComponent2D;
class USceneComponent;
class UStaticMeshComponent;
class UTexture;
class UTextureRenderTarget2D;
struct FTSAVNamedCameraShot
{
	FString Name;
	FTSAVCameraKey Pose;
};

UENUM(BlueprintType)
enum class ETSAVCameraType : uint8
{
	Broadcast UMETA(DisplayName = "Broadcast / Studio"),
	Cinema UMETA(DisplayName = "Cinema"),
	FullFrame UMETA(DisplayName = "Full Frame / DSLR"),
	PTZ UMETA(DisplayName = "PTZ (VISCA over IP)"),
	Virtual UMETA(DisplayName = "Virtual Camera"),
};

UENUM(BlueprintType)
enum class ETSAVLensPreset : uint8
{
	UltraWide12 UMETA(DisplayName = "12mm Ultra Wide"),
	Wide18 UMETA(DisplayName = "18mm Wide"),
	Wide24 UMETA(DisplayName = "24mm Wide"),
	Standard35 UMETA(DisplayName = "35mm Standard"),
	Standard50 UMETA(DisplayName = "50mm Standard"),
	Portrait85 UMETA(DisplayName = "85mm Portrait"),
	Telephoto135 UMETA(DisplayName = "135mm Telephoto"),
	BroadcastZoom UMETA(DisplayName = "Broadcast 8-120mm Zoom"),
	PTZZoom UMETA(DisplayName = "PTZ 4-80mm Zoom"),
	Custom UMETA(DisplayName = "Custom"),
};

/** Configurable render-capable camera with optional Sony VISCA-over-IP PTZ output. */
UCLASS(Blueprintable, meta = (DisplayName = "Production Camera"))
class TSAVPREVISRUNTIME_API ATSAVCameraActor final : public AActor, public ITSAVStateSerializable, public ITSAVVideoSourceProvider
{
	GENERATED_BODY()

public:
	ATSAVCameraActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Event Production Planner|Camera|Identity")
	FGuid CameraId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Identity")
	FText CameraLabel = NSLOCTEXT("TSAVCamera", "DefaultCameraLabel", "CAM 1");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Configuration")
	ETSAVCameraType CameraType = ETSAVCameraType::Broadcast;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Lens")
	ETSAVLensPreset LensPreset = ETSAVLensPreset::BroadcastZoom;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Lens", meta = (ClampMin = "1.0", ClampMax = "2000.0"))
	float FocalLengthMm = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Lens", meta = (ClampMin = "0.7", ClampMax = "64.0"))
	float Aperture = 2.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Lens", meta = (ClampMin = "1.0"))
	float FocusDistanceCm = 1000.0f;

	/** Electronic gain in decibels. The previs feed represents this as exposure compensation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Image", meta = (ClampMin = "-12.0", ClampMax = "36.0"))
	float GainDb = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Video Output")
	FIntPoint OutputResolution = FIntPoint(1280, 720);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|Video Output")
	bool bEnableVideoOutput = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|PTZ")
	float PanDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|PTZ")
	float TiltDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|PTZ", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ZoomNormalized = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|VISCA over IP")
	bool bEnableViscaOverIp = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|VISCA over IP")
	FString ViscaIpAddress = TEXT("192.168.1.100");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|VISCA over IP", meta = (ClampMin = "1", ClampMax = "65535"))
	int32 ViscaPort = 52381;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|VISCA over IP", meta = (ClampMin = "1", ClampMax = "24"))
	int32 ViscaPanSpeed = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|Camera|VISCA over IP", meta = (ClampMin = "1", ClampMax = "20"))
	int32 ViscaTiltSpeed = 10;

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|Configuration")
	void SetCameraType(ETSAVCameraType NewType);

	void SetPTZ(bool bEnabled);
	bool IsPTZ() const { return CameraType == ETSAVCameraType::PTZ; }

	/** Local head and lens movement. Leaves the mount, gain and VISCA transport untouched. */
	void CaptureCameraKey(FTSAVCameraKey& Key) const;
	void ApplyCameraKey(const FTSAVCameraKey& Key);

	/** Head-relative lens and framing marks. Never issue a VISCA command. */
	TArray<FTSAVNamedCameraShot> Shots;
	bool StoreShot(const FString& Name);
	// Operator bank is saved, controller assignments and active sessions are local.
	bool bBankB=false;

	/** Dedicated, rate-limited off-air sample. The output target is never resized. */
	UTexture* SampleMonitor(int32 WidthLimit,int32 FramesPerSecond,double Now);
	void SetOperatorVideoEnabled(bool bEnable);
	/** Recover a wide shot of the largest visible stage. No change if none is available. */
	bool FrameStageForOperator();
	/** Sample the center of the simulated feed. A miss leaves the last focus distance intact. */
	bool ResolveCenterFocus(float& DistanceCm);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|Lens")
	void SetLensPreset(ETSAVLensPreset NewPreset);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|Lens")
	void SetLens(float NewFocalLengthMm, float NewAperture, float NewFocusDistanceCm);

	/** Apply iris, manual focus, and gain to the previs feed and optionally send their VISCA direct commands. */
	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|Image")
	bool ApplyImageControls(float NewAperture, float NewFocusDistanceCm, float NewGainDb, bool bSendVisca = true);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|PTZ")
	void ApplyPTZ(float NewPanDegrees, float NewTiltDegrees, float NewZoomNormalized, bool bSendVisca = true);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|PTZ")
	bool SendViscaHome();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|PTZ")
	bool SendViscaStop();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|PTZ")
	bool SendViscaPtzControls();

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|Camera|PTZ")
	bool SendViscaImageControls();

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Camera|Components")
	UCineCameraComponent* GetCineCameraComponent() const { return CineCamera; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|Camera|Components")
	USceneCaptureComponent2D* GetSceneCaptureComponent() const { return SceneCapture; }

	virtual FGuid GetTSAVVideoSourceId() const override { return CameraId; }
	virtual FText GetTSAVVideoSourceName() const override;
	virtual UTexture* GetTSAVVideoTexture() const override;
	virtual void SetTSAVRealtimeCapture(AActor* Router, bool bActive) override;
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Destroyed() override;

private:
	void ApplyCameraConfiguration();
	void UpdateCaptureMode();
	TSet<TWeakObjectPtr<AActor>> RealtimeRouters;
	void UpdateHousing();
	void SetBroadcastDimensions();
	void ApplyPTZPreview();
	void EnsureRenderTarget();
	void UpdateRenderTarget();
	bool SendViscaPayload(const TArray<uint8>& Payload);
	bool SendViscaPanTilt();
	bool SendViscaZoom();
	bool SendViscaIris();
	bool SendViscaFocus();
	bool SendViscaGain();
	void CloseViscaSocket();
	static float GetPresetFocalLength(ETSAVLensPreset Preset);

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<UStaticMeshComponent> BaseVisual;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<USceneComponent> PanPivot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<USceneComponent> TiltPivot;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<UStaticMeshComponent> BodyVisual;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<UStaticMeshComponent> LensVisual;

	/** Derived solely from CameraType, including when loading or undoing an edit. */
	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> PTZDetails;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<UCineCameraComponent> CineCamera;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<USceneCaptureComponent2D> SceneCapture;

	/** Per-camera scene-capture target. Transient so runtime texture internals are never serialized into a level. */
	UPROPERTY(Transient, DuplicateTransient, VisibleAnywhere, Category = "Event Production Planner|Camera|Components")
	TObjectPtr<UTextureRenderTarget2D> VideoRenderTarget;
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<USceneCaptureComponent2D> FocusSensor;
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<USceneCaptureComponent2D> MonitorSensor;
	double NextMonitor=0.;
	TSharedPtr<struct FTSAVFocusReadback,ESPMode::ThreadSafe> FocusReadback;

	FSocket* ViscaSocket = nullptr;
	uint32 ViscaSequenceNumber = 1;
};
