// Copyright TSAV. All Rights Reserved.

#include "Video/TSAVCameraActor.h"
#include "Scene/TSAVPreviewExposure.h"
#include "Scene/TSAVScenerySurface.h"

#include "Camera/CameraComponent.h"
#include "CineCameraComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/LineBatchComponent.h"
#include "Engine/World.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EngineUtils.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Materials/Material.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "TSAVVideoSwitcher.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVCameraActor)

ATSAVCameraActor::ATSAVCameraActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	BaseVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Camera Base"));
	BaseVisual->SetupAttachment(SceneRoot);
	PanPivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pan Pivot"));
	PanPivot->SetupAttachment(SceneRoot);
	TiltPivot = CreateDefaultSubobject<USceneComponent>(TEXT("Tilt Pivot"));
	TiltPivot->SetupAttachment(PanPivot);
	BodyVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Camera Body"));
	BodyVisual->SetupAttachment(TiltPivot);
	LensVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Camera Lens"));
	LensVisual->SetupAttachment(TiltPivot);
	CineCamera = CreateDefaultSubobject<UCineCameraComponent>(TEXT("Cine Camera"));
	CineCamera->SetupAttachment(TiltPivot);
	SceneCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Video Output"));
	SceneCapture->SetupAttachment(TiltPivot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		BaseVisual->SetStaticMesh(CubeMesh.Object);
		BodyVisual->SetStaticMesh(CubeMesh.Object);
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		LensVisual->SetStaticMesh(Cylinder.Object);
		LensVisual->SetRelativeRotation(FRotator(90,0,0));
	}
	BaseVisual->SetRelativeScale3D(FVector(0.35f, 0.35f, 0.08f));
	BaseVisual->SetRelativeLocation(FVector(0.0f, 0.0f, -22.0f));
	BodyVisual->SetRelativeScale3D(FVector(0.32f, 0.22f, 0.20f));
	LensVisual->SetRelativeScale3D(FVector(0.15f, 0.15f, 0.31f));
	LensVisual->SetRelativeLocation(FVector(30.0f, 0.0f, 0.0f));
	CineCamera->SetRelativeLocation(FVector(50.0f, 0.0f, 0.0f));
	SceneCapture->SetRelativeLocation(FVector(50.0f, 0.0f, 0.0f));
	SceneCapture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	SceneCapture->bCaptureEveryFrame = true;
	SceneCapture->bCaptureOnMovement = true;
}

void ATSAVCameraActor::BeginPlay()
{
	Super::BeginPlay();
	// Foreground lines are overlays for the operator, including all cable guides.
	if(auto* Guides=GetWorld()->GetLineBatcher(UWorld::ELineBatcherType::Foreground))
		SceneCapture->HideComponent(Guides);
	ApplyCameraConfiguration();
}

void ATSAVCameraActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseViscaSocket();
	Super::EndPlay(EndPlayReason);
}

void ATSAVCameraActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	TSAVScenery::Tint(BaseVisual,FColor(44,52,66));
	TSAVScenery::Tint(BodyVisual,FColor(62,74,88));
	TSAVScenery::Tint(LensVisual,FColor(25,31,39));
	if (!CameraId.IsValid() && !HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		CameraId = FGuid::NewGuid();
	}
	ApplyCameraConfiguration();
	if (CameraId.IsValid() && GetWorld())
	{
		// A routed wall may have constructed before this transient capture target
		// existed. Republish affected buses once the camera output is ready.
		for (TActorIterator<ATSAVVideoSwitcher> It(GetWorld()); It; ++It)
		{
			It->RefreshOutputsForProvider(CameraId);
		}
	}
}

void ATSAVCameraActor::Destroyed()
{
	if (CameraId.IsValid() && GetWorld())
	{
		// Atomic project load stages replacements with their saved provider IDs.
		// Retiring the old camera must not erase routes to its live replacement.
		bool bHasReplacement=false;
		for (TActorIterator<ATSAVCameraActor> It(GetWorld()); It; ++It)
		{
			if (*It!=this && !It->IsActorBeingDestroyed() && It->CameraId==CameraId) { bHasReplacement=true; break; }
		}
		if (bHasReplacement) { Super::Destroyed(); return; }
		for (TActorIterator<ATSAVVideoSwitcher> It(GetWorld()); It; ++It)
		{
			It->Modify();
			It->RemoveProviderInputs(CameraId);
		}
	}
	Super::Destroyed();
}

void ATSAVCameraActor::SetCameraType(const ETSAVCameraType NewType)
{
	CameraType = NewType;
	if (NewType == ETSAVCameraType::PTZ && LensPreset != ETSAVLensPreset::PTZZoom)
	{
		LensPreset = ETSAVLensPreset::PTZZoom;
	}
	ApplyCameraConfiguration();
}

void ATSAVCameraActor::SetLensPreset(const ETSAVLensPreset NewPreset)
{
	LensPreset = NewPreset;
	if (NewPreset != ETSAVLensPreset::Custom)
	{
		FocalLengthMm = GetPresetFocalLength(NewPreset);
	}
	ApplyCameraConfiguration();
}

void ATSAVCameraActor::SetLens(const float NewFocalLengthMm, const float NewAperture, const float NewFocusDistanceCm)
{
	LensPreset = ETSAVLensPreset::Custom;
	FocalLengthMm = FMath::Clamp(NewFocalLengthMm, 1.0f, 2000.0f);
	Aperture = FMath::Clamp(NewAperture, 0.7f, 64.0f);
	FocusDistanceCm = FMath::Max(NewFocusDistanceCm, 1.0f);
	ApplyCameraConfiguration();
}

bool ATSAVCameraActor::ApplyImageControls(
	const float NewAperture,
	const float NewFocusDistanceCm,
	const float NewGainDb,
	const bool bSendVisca)
{
	Aperture = FMath::Clamp(NewAperture, 0.7f, 64.0f);
	FocusDistanceCm = FMath::Clamp(NewFocusDistanceCm, 1.0f, 1000000.0f);
	GainDb = FMath::Clamp(NewGainDb, -12.0f, 36.0f);
	ApplyCameraConfiguration();
	return !bSendVisca || (bEnableViscaOverIp && SendViscaImageControls());
}

void ATSAVCameraActor::ApplyCameraConfiguration()
{
	if (!CineCamera || !SceneCapture)
	{
		return;
	}
	FCameraFilmbackSettings Filmback;
	switch (CameraType)
	{
	case ETSAVCameraType::Broadcast: Filmback.SensorWidth = 9.6f; Filmback.SensorHeight = 5.4f; break;
	case ETSAVCameraType::Cinema: Filmback.SensorWidth = 24.89f; Filmback.SensorHeight = 14.0f; break;
	case ETSAVCameraType::FullFrame: Filmback.SensorWidth = 36.0f; Filmback.SensorHeight = 24.0f; break;
	case ETSAVCameraType::PTZ: Filmback.SensorWidth = 6.4f; Filmback.SensorHeight = 3.6f; break;
	case ETSAVCameraType::Virtual: Filmback.SensorWidth = 36.0f; Filmback.SensorHeight = 20.25f; break;
	}
	Filmback.SensorAspectRatio = Filmback.SensorWidth / FMath::Max(Filmback.SensorHeight, 0.01f);
	CineCamera->SetFilmback(Filmback);
	FCameraLensSettings LensSettings = CineCamera->LensSettings;
	LensSettings.MinFocalLength = 1.0f;
	LensSettings.MaxFocalLength = 2000.0f;
	LensSettings.MinFStop = 0.7f;
	LensSettings.MaxFStop = 64.0f;
	LensSettings.MinimumFocusDistance = 10.0f;
	CineCamera->SetLensSettings(LensSettings);
	if (LensPreset != ETSAVLensPreset::Custom)
	{
		FocalLengthMm = GetPresetFocalLength(LensPreset);
	}
	if (CameraType == ETSAVCameraType::PTZ || LensPreset == ETSAVLensPreset::PTZZoom || LensPreset == ETSAVLensPreset::BroadcastZoom)
	{
		const float MinFocal = CameraType == ETSAVCameraType::PTZ || LensPreset == ETSAVLensPreset::PTZZoom ? 4.0f : 8.0f;
		const float MaxFocal = CameraType == ETSAVCameraType::PTZ || LensPreset == ETSAVLensPreset::PTZZoom ? 80.0f : 120.0f;
		FocalLengthMm = FMath::Lerp(MinFocal, MaxFocal, FMath::Clamp(ZoomNormalized, 0.0f, 1.0f));
	}
	CineCamera->SetCurrentFocalLength(FocalLengthMm);
	CineCamera->SetCurrentAperture(Aperture);
	FCameraFocusSettings Focus = CineCamera->FocusSettings;
	Focus.FocusMethod = ECameraFocusMethod::Manual;
	Focus.ManualFocusDistance = FocusDistanceCm;
	CineCamera->SetFocusSettings(Focus);
	const float SafeAperture = FMath::Clamp(Aperture, 0.7f, 64.0f);
	const float IrisExposureCompensation = 2.0f * FMath::Log2(2.8f / SafeAperture);
	const float GainExposureCompensation = GainDb / 6.0206f;
	const float ExposureCompensation = FMath::Clamp(
		TSAVPreview::StageExposureEV + IrisExposureCompensation + GainExposureCompensation, -15.0f, 15.0f);
	auto ApplyOpticalPostProcess = [this, &Filmback, ExposureCompensation](FPostProcessSettings& Settings)
	{
		Settings.bOverride_AutoExposureBias = true;
		Settings.AutoExposureBias = ExposureCompensation;
		Settings.bOverride_DepthOfFieldEnabled = true;
		Settings.DepthOfFieldEnabled = true;
		Settings.bOverride_DepthOfFieldFocalDistance = true;
		Settings.DepthOfFieldFocalDistance = FMath::Max(FocusDistanceCm, 1.0f);
		Settings.bOverride_DepthOfFieldFstop = true;
		Settings.DepthOfFieldFstop = FMath::Clamp(Aperture, 1.0f, 32.0f);
		Settings.bOverride_DepthOfFieldMinFstop = true;
		Settings.DepthOfFieldMinFstop = 0.7f;
		Settings.bOverride_DepthOfFieldSensorWidth = true;
		Settings.DepthOfFieldSensorWidth = FMath::Max(Filmback.SensorWidth, 0.1f);
	};
	ApplyOpticalPostProcess(CineCamera->PostProcessSettings);
	CineCamera->PostProcessBlendWeight = 1.0f;
	SceneCapture->FOVAngle = CineCamera->GetHorizontalFieldOfView();
	ApplyOpticalPostProcess(SceneCapture->PostProcessSettings);
	SceneCapture->PostProcessBlendWeight = 1.0f;
	SceneCapture->SetVisibility(bEnableVideoOutput);
	SceneCapture->SetComponentTickEnabled(bEnableVideoOutput);
	UpdateRenderTarget();
	ApplyPTZPreview();
	if (bEnableVideoOutput && SceneCapture->IsRegistered())
	{
		SceneCapture->CaptureSceneDeferred();
	}
}

void ATSAVCameraActor::UpdateRenderTarget()
{
	EnsureRenderTarget();
	const int32 Width = FMath::Clamp(OutputResolution.X, 160, 3840);
	const int32 Height = FMath::Clamp(OutputResolution.Y, 90, 2160);
	if (VideoRenderTarget->SizeX != Width || VideoRenderTarget->SizeY != Height)
	{
		VideoRenderTarget->ResizeTarget(Width, Height);
	}
	if (SceneCapture)
	{
		SceneCapture->TextureTarget = VideoRenderTarget;
	}
}

void ATSAVCameraActor::EnsureRenderTarget()
{
	// UTextureRenderTarget2D owns editor-only AssetImportData. Making it a
	// default subobject causes level instances to retain a private CDO reference,
	// which Unreal correctly rejects when saving the map. A transient object is
	// the canonical scene-capture target and is recreated whenever the actor is
	// constructed or loaded.
	if (!VideoRenderTarget || !VideoRenderTarget->HasAnyFlags(RF_Transient) || VideoRenderTarget->GetOuter() != this)
	{
		VideoRenderTarget = NewObject<UTextureRenderTarget2D>(this, TEXT("TSAV Camera Video Render Target"), RF_Transient);
		VideoRenderTarget->RenderTargetFormat = RTF_RGBA8;
		VideoRenderTarget->ClearColor = FLinearColor::Black;
		const int32 Width = FMath::Clamp(OutputResolution.X, 160, 3840);
		const int32 Height = FMath::Clamp(OutputResolution.Y, 90, 2160);
		VideoRenderTarget->InitAutoFormat(Width, Height);
	}
}

void ATSAVCameraActor::ApplyPTZ(const float NewPanDegrees, const float NewTiltDegrees, const float NewZoomNormalized, const bool bSendVisca)
{
	PanDegrees = FMath::Clamp(NewPanDegrees, -170.0f, 170.0f);
	TiltDegrees = FMath::Clamp(NewTiltDegrees, -30.0f, 90.0f);
	ZoomNormalized = FMath::Clamp(NewZoomNormalized, 0.0f, 1.0f);
	ApplyCameraConfiguration();
	if (bSendVisca && bEnableViscaOverIp)
	{
		SendViscaPanTilt();
		SendViscaZoom();
	}
}

void ATSAVCameraActor::ApplyPTZPreview()
{
	if (PanPivot) { PanPivot->SetRelativeRotation(FRotator(0.0f, PanDegrees, 0.0f)); }
	if (TiltPivot) { TiltPivot->SetRelativeRotation(FRotator(TiltDegrees, 0.0f, 0.0f)); }
}

bool ATSAVCameraActor::SendViscaPanTilt()
{
	const int32 PanPosition = FMath::RoundToInt(FMath::GetMappedRangeValueClamped(FVector2D(-170.0, 170.0), FVector2D(-2448.0, 2448.0), PanDegrees));
	const int32 TiltPosition = FMath::RoundToInt(FMath::GetMappedRangeValueClamped(FVector2D(-30.0, 90.0), FVector2D(-432.0, 1296.0), TiltDegrees));
	auto AppendNibbles = [](TArray<uint8>& Bytes, const int32 Value)
	{
		const uint16 Packed = static_cast<uint16>(Value);
		Bytes.Add((Packed >> 12) & 0x0f);
		Bytes.Add((Packed >> 8) & 0x0f);
		Bytes.Add((Packed >> 4) & 0x0f);
		Bytes.Add(Packed & 0x0f);
	};
	TArray<uint8> Payload = { 0x81, 0x01, 0x06, 0x02, static_cast<uint8>(FMath::Clamp(ViscaPanSpeed, 1, 24)), static_cast<uint8>(FMath::Clamp(ViscaTiltSpeed, 1, 20)) };
	AppendNibbles(Payload, PanPosition);
	AppendNibbles(Payload, TiltPosition);
	Payload.Add(0xff);
	return SendViscaPayload(Payload);
}

bool ATSAVCameraActor::SendViscaZoom()
{
	const uint16 Position = static_cast<uint16>(FMath::RoundToInt(FMath::Clamp(ZoomNormalized, 0.0f, 1.0f) * 0x4000));
	const TArray<uint8> Payload = {
		0x81, 0x01, 0x04, 0x47,
		static_cast<uint8>((Position >> 12) & 0x0f), static_cast<uint8>((Position >> 8) & 0x0f),
		static_cast<uint8>((Position >> 4) & 0x0f), static_cast<uint8>(Position & 0x0f), 0xff };
	return SendViscaPayload(Payload);
}

bool ATSAVCameraActor::SendViscaIris()
{
	// Standard VISCA iris direct positions run from closed (0x00) to open (0x11).
	const int32 Position = FMath::RoundToInt(FMath::GetMappedRangeValueClamped(
		FVector2D(1.6, 22.0), FVector2D(0x11, 0x01), Aperture));
	return SendViscaPayload({
		0x81, 0x01, 0x04, 0x4b, 0x00, 0x00,
		static_cast<uint8>((Position >> 4) & 0x0f), static_cast<uint8>(Position & 0x0f), 0xff });
}

bool ATSAVCameraActor::SendViscaFocus()
{
	// Focus encoders are camera-specific; use the common four-nibble direct range
	// with a logarithmic distance mapping for useful near/far control.
	const float NormalizedDistance = FMath::GetMappedRangeValueClamped(
		FVector2D(FMath::Loge(10.0), FMath::Loge(100000.0)), FVector2D(0.0, 1.0),
		FMath::Loge(FMath::Clamp(FocusDistanceCm, 10.0f, 100000.0f)));
	const int32 Position = FMath::RoundToInt(FMath::Lerp(4096.0f, 57344.0f, NormalizedDistance));
	return SendViscaPayload({
		0x81, 0x01, 0x04, 0x48,
		static_cast<uint8>((Position >> 12) & 0x0f), static_cast<uint8>((Position >> 8) & 0x0f),
		static_cast<uint8>((Position >> 4) & 0x0f), static_cast<uint8>(Position & 0x0f), 0xff });
}

bool ATSAVCameraActor::SendViscaGain()
{
	const int32 Position = FMath::RoundToInt(FMath::GetMappedRangeValueClamped(
		FVector2D(-12.0, 36.0), FVector2D(0x00, 0x0f), GainDb));
	return SendViscaPayload({
		0x81, 0x01, 0x04, 0x4c, 0x00, 0x00, 0x00,
		static_cast<uint8>(Position & 0x0f), 0xff });
}

bool ATSAVCameraActor::SendViscaImageControls()
{
	if (!bEnableViscaOverIp)
	{
		return false;
	}
	const bool bIrisSent = SendViscaIris();
	const bool bFocusSent = SendViscaFocus();
	const bool bGainSent = SendViscaGain();
	return bIrisSent && bFocusSent && bGainSent;
}

bool ATSAVCameraActor::SendViscaPtzControls()
{
	if (!bEnableViscaOverIp)
	{
		return false;
	}
	const bool bPanTiltSent = SendViscaPanTilt();
	const bool bZoomSent = SendViscaZoom();
	return bPanTiltSent && bZoomSent;
}

bool ATSAVCameraActor::SendViscaHome()
{
	return bEnableViscaOverIp && SendViscaPayload({ 0x81, 0x01, 0x06, 0x04, 0xff });
}

bool ATSAVCameraActor::SendViscaStop()
{
	return bEnableViscaOverIp && SendViscaPayload({ 0x81, 0x01, 0x06, 0x01, 0x00, 0x00, 0x03, 0x03, 0xff });
}

bool ATSAVCameraActor::SendViscaPayload(const TArray<uint8>& Payload)
{
	FIPv4Address Address;
	if (Payload.IsEmpty() || !FIPv4Address::Parse(ViscaIpAddress, Address))
	{
		return false;
	}
	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!SocketSubsystem)
	{
		return false;
	}
	if (!ViscaSocket)
	{
		ViscaSocket = SocketSubsystem->CreateSocket(NAME_DGram, TEXT("TSAV VISCA over IP"), false);
		if (!ViscaSocket)
		{
			return false;
		}
		ViscaSocket->SetNonBlocking(true);
	}
	TArray<uint8> Packet;
	Packet.Reserve(Payload.Num() + 8);
	Packet.Add(0x01);
	Packet.Add(0x00);
	Packet.Add(static_cast<uint8>((Payload.Num() >> 8) & 0xff));
	Packet.Add(static_cast<uint8>(Payload.Num() & 0xff));
	Packet.Add(static_cast<uint8>((ViscaSequenceNumber >> 24) & 0xff));
	Packet.Add(static_cast<uint8>((ViscaSequenceNumber >> 16) & 0xff));
	Packet.Add(static_cast<uint8>((ViscaSequenceNumber >> 8) & 0xff));
	Packet.Add(static_cast<uint8>(ViscaSequenceNumber & 0xff));
	Packet.Append(Payload);
	++ViscaSequenceNumber;
	TSharedRef<FInternetAddr> Remote = SocketSubsystem->CreateInternetAddr();
	Remote->SetIp(Address.Value);
	Remote->SetPort(FMath::Clamp(ViscaPort, 1, 65535));
	int32 BytesSent = 0;
	return ViscaSocket->SendTo(Packet.GetData(), Packet.Num(), BytesSent, *Remote) && BytesSent == Packet.Num();
}

void ATSAVCameraActor::CloseViscaSocket()
{
	if (ViscaSocket)
	{
		if (ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
		{
			SocketSubsystem->DestroySocket(ViscaSocket);
		}
		ViscaSocket = nullptr;
	}
}

UTexture* ATSAVCameraActor::GetTSAVVideoTexture() const
{
	return bEnableVideoOutput ? VideoRenderTarget : nullptr;
}

FText ATSAVCameraActor::GetTSAVVideoSourceName() const
{
	if (const UTSAVSceneObjectComponent* SceneObject = FindComponentByClass<UTSAVSceneObjectComponent>())
	{
		if (!SceneObject->DisplayName.IsEmpty())
		{
			return SceneObject->DisplayName;
		}
	}
	return CameraLabel;
}

float ATSAVCameraActor::GetPresetFocalLength(const ETSAVLensPreset Preset)
{
	switch (Preset)
	{
	case ETSAVLensPreset::UltraWide12: return 12.0f;
	case ETSAVLensPreset::Wide18: return 18.0f;
	case ETSAVLensPreset::Wide24: return 24.0f;
	case ETSAVLensPreset::Standard35: return 35.0f;
	case ETSAVLensPreset::Standard50: return 50.0f;
	case ETSAVLensPreset::Portrait85: return 85.0f;
	case ETSAVLensPreset::Telephoto135: return 135.0f;
	case ETSAVLensPreset::BroadcastZoom: return 35.0f;
	case ETSAVLensPreset::PTZZoom: return 20.0f;
	case ETSAVLensPreset::Custom: return 35.0f;
	}
	return 35.0f;
}

FString ATSAVCameraActor::CaptureTSAVState() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("cameraId"), CameraId.ToString(EGuidFormats::DigitsWithHyphens));
	Root->SetStringField(TEXT("label"), CameraLabel.ToString());
	Root->SetNumberField(TEXT("type"), static_cast<uint8>(CameraType));
	Root->SetNumberField(TEXT("lensPreset"), static_cast<uint8>(LensPreset));
	Root->SetNumberField(TEXT("focalLength"), FocalLengthMm);
	Root->SetNumberField(TEXT("aperture"), Aperture);
	Root->SetNumberField(TEXT("focusDistance"), FocusDistanceCm);
	Root->SetNumberField(TEXT("gainDb"), GainDb);
	Root->SetNumberField(TEXT("outputWidth"), OutputResolution.X);
	Root->SetNumberField(TEXT("outputHeight"), OutputResolution.Y);
	Root->SetBoolField(TEXT("videoOutput"), bEnableVideoOutput);
	Root->SetNumberField(TEXT("pan"), PanDegrees);
	Root->SetNumberField(TEXT("tilt"), TiltDegrees);
	Root->SetNumberField(TEXT("zoom"), ZoomNormalized);
	Root->SetBoolField(TEXT("viscaEnabled"), bEnableViscaOverIp);
	Root->SetStringField(TEXT("viscaIp"), ViscaIpAddress);
	Root->SetNumberField(TEXT("viscaPort"), ViscaPort);
	Root->SetNumberField(TEXT("panSpeed"), ViscaPanSpeed);
	Root->SetNumberField(TEXT("tiltSpeed"), ViscaTiltSpeed);
	FString Result;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
	return Result;
}

bool ATSAVCameraActor::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (State.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State), Root) || !Root)
	{
		return false;
	}
	FGuid::Parse(Root->GetStringField(TEXT("cameraId")), CameraId);
	CameraLabel = FText::FromString(Root->GetStringField(TEXT("label")));
	CameraType = static_cast<ETSAVCameraType>(Root->GetIntegerField(TEXT("type")));
	LensPreset = static_cast<ETSAVLensPreset>(Root->GetIntegerField(TEXT("lensPreset")));
	FocalLengthMm = Root->GetNumberField(TEXT("focalLength"));
	Aperture = Root->GetNumberField(TEXT("aperture"));
	FocusDistanceCm = Root->GetNumberField(TEXT("focusDistance"));
	double RestoredGainDb = GainDb;
	if (Root->TryGetNumberField(TEXT("gainDb"), RestoredGainDb))
	{
		GainDb = RestoredGainDb;
	}
	OutputResolution.X = Root->GetIntegerField(TEXT("outputWidth"));
	OutputResolution.Y = Root->GetIntegerField(TEXT("outputHeight"));
	bEnableVideoOutput = Root->GetBoolField(TEXT("videoOutput"));
	PanDegrees = Root->GetNumberField(TEXT("pan"));
	TiltDegrees = Root->GetNumberField(TEXT("tilt"));
	ZoomNormalized = Root->GetNumberField(TEXT("zoom"));
	bEnableViscaOverIp = Root->GetBoolField(TEXT("viscaEnabled"));
	ViscaIpAddress = Root->GetStringField(TEXT("viscaIp"));
	ViscaPort = Root->GetIntegerField(TEXT("viscaPort"));
	ViscaPanSpeed = Root->GetIntegerField(TEXT("panSpeed"));
	ViscaTiltSpeed = Root->GetIntegerField(TEXT("tiltSpeed"));
	ApplyCameraConfiguration();
	return true;
}
