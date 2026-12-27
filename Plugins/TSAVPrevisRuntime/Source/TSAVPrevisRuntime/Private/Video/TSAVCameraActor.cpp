// Copyright TSAV. All Rights Reserved.

#include "Video/TSAVCameraActor.h"
#include "TSAVOutputPolicy.h"
#include "Timeline/TSAVTimeline.h"
#include "Scene/TSAVPreviewExposure.h"
#include "Scene/TSAVScenerySurface.h"
#include "Stage/TSAVStage.h"

#include "Camera/CameraComponent.h"
#include "CineCameraComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/LineBatchComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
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
	BaseVisual->SetMobility(EComponentMobility::Movable);
	BaseVisual->SetupAttachment(SceneRoot);
	PanPivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pan Pivot"));
	PanPivot->SetupAttachment(SceneRoot);
	TiltPivot = CreateDefaultSubobject<USceneComponent>(TEXT("Tilt Pivot"));
	TiltPivot->SetupAttachment(PanPivot);
	BodyVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Camera Body"));
	BodyVisual->SetMobility(EComponentMobility::Movable);
	BodyVisual->SetupAttachment(TiltPivot);
	LensVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Camera Lens"));
	LensVisual->SetMobility(EComponentMobility::Movable);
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
	SetBroadcastDimensions();
	SceneCapture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	SceneCapture->bCaptureEveryFrame = false;
	SceneCapture->bCaptureOnMovement = false;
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

void ATSAVCameraActor::SetPTZ(bool bEnabled)
{
	if (IsPTZ()!=bEnabled)
		SetCameraType(bEnabled ? ETSAVCameraType::PTZ : ETSAVCameraType::Broadcast);
}

void ATSAVCameraActor::CaptureCameraKey(FTSAVCameraKey& Key) const
{
	// The timeline supplies Seconds and bCut.
	Key.Pan = PanDegrees;
	Key.Tilt = TiltDegrees;
	Key.Focal = FocalLengthMm;
	Key.Zoom = ZoomNormalized;
	Key.Aperture = FMath::Clamp(double(Aperture), 0.7, 64.);
	Key.Focus = FMath::Clamp(double(FocusDistanceCm), 1., 1000000.);
}

void ATSAVCameraActor::ApplyCameraKey(const FTSAVCameraKey& Key)
{
	if (!FMath::IsFinite(Key.Pan) || !FMath::IsFinite(Key.Tilt) || !FMath::IsFinite(Key.Focal) ||
		!FMath::IsFinite(Key.Zoom) || !FMath::IsFinite(Key.Aperture) || !FMath::IsFinite(Key.Focus)) return;
	const bool bPtz = IsPTZ();
	const float Pan = bPtz ? FMath::Clamp(Key.Pan,-170.,170.) : FRotator::NormalizeAxis(Key.Pan);
	const float Tilt = FMath::Clamp(Key.Tilt,bPtz?-30.:-90.,90.);
	const float Focal = bPtz ? FMath::Clamp(Key.Focal,4.,80.) : FMath::Clamp(Key.Focal,1.,2000.);
	const float Iris = FMath::Clamp(Key.Aperture,.7,64.);
	const float Focus = FMath::Clamp(Key.Focus,1.,1000000.);

	// Focal length is authoritative. Preserve an existing zoom lens while it
	// covers the shot, including a broadcast head with an 8-120 mm lens.
	const bool bShortLens = bPtz || LensPreset==ETSAVLensPreset::PTZZoom;
	const float Min = bShortLens?4.f:8.f, Max = bShortLens?80.f:120.f;
	const bool bZoomLens = (bShortLens || LensPreset==ETSAVLensPreset::BroadcastZoom) && Focal>=Min && Focal<=Max;
	const float Zoom = bZoomLens ? (Focal-Min)/(Max-Min) : FMath::Clamp(float(Key.Zoom),0.f,1.f);
	const bool bLensChanged = !FMath::IsNearlyEqual(FocalLengthMm,Focal) ||
		!FMath::IsNearlyEqual(ZoomNormalized,Zoom) || Aperture!=Iris || FocusDistanceCm!=Focus;
	if (!bLensChanged && PanDegrees==Pan && TiltDegrees==Tilt) return;
	PanDegrees = Pan;
	TiltDegrees = Tilt;
	if (bLensChanged)
	{
		if (!bZoomLens && FocalLengthMm!=Focal) LensPreset=ETSAVLensPreset::Custom;
		FocalLengthMm = Focal;
		ZoomNormalized = Zoom;
		Aperture = Iris;
		FocusDistanceCm = Focus;
		ApplyCameraConfiguration();
	}
	else
	{
		// Pan and tilt animate just the head pivots, including on non-PTZ rigs.
		ApplyPTZPreview();
	}
}

bool ATSAVCameraActor::FrameStageForOperator()
{
	FTransform Stage;
	FVector Size;
	if (!CineCamera || !PanPivot || !FTSAVStagePlan::FindLargest(GetWorld(),Stage,Size)) return false;

	// Match the show builder's wide-shot height, measured above the finished deck.
	const FVector Up=Stage.GetUnitAxis(EAxis::Z);
	const FVector Target=Stage.TransformPosition(FVector(0.,0.,Size.Z))+Up*135.;
	const FVector Pivot=PanPivot->GetComponentLocation();
	const FQuat Mount=SceneRoot->GetComponentQuat();
	const FRotator Aim=Mount.UnrotateVector(Target-Pivot).Rotation();
	FTSAVCameraKey Shot;
	Shot.Pan=IsPTZ()?FMath::Clamp(Aim.Yaw,-170.,170.):Aim.Yaw;
	Shot.Tilt=IsPTZ()?FMath::Clamp(Aim.Pitch,-30.,90.):Aim.Pitch;
	const FQuat View=Mount*FRotator(Shot.Tilt,Shot.Pan,0.).Quaternion();
	const double LensOffset=FVector::Distance(Pivot,CineCamera->GetComponentLocation());
	const FVector Eye=Pivot+View.GetForwardVector()*LensOffset;

	// Fit the deck and standing performers to the actual output aspect ratio.
	// Project all corners so a side camera also accounts for perspective.
	const double Aspect=double(FMath::Clamp(OutputResolution.X,160,3840))/FMath::Clamp(OutputResolution.Y,90,2160);
	double HalfWidthRatio=0.;
	for (double X : {-.5,.5})
		for (double Y : {-.5,.5})
			for (double Height : {0.,210.})
			{
				const FVector Corner=Stage.TransformPosition(FVector(X*Size.X,Y*Size.Y,Size.Z))+Up*Height;
				const FVector Point=View.UnrotateVector(Corner-Eye);
				const double Radius=FMath::Max(FMath::Abs(Point.Y),FMath::Abs(Point.Z)*Aspect);
				HalfWidthRatio=FMath::Max(HalfWidthRatio,Radius/FMath::Max(1.,Point.X));
			}
	// Leave 4% on each side. ApplyCameraKey enforces the physical lens limits.
	Shot.Focal=.46*CineCamera->Filmback.SensorWidth/FMath::Max(.0001,HalfWidthRatio);
	Shot.Aperture=2.8;
	Shot.Focus=FVector::Distance(Eye,Target);
	ApplyCameraKey(Shot);
	return true;
}

void ATSAVCameraActor::SetCameraType(const ETSAVCameraType NewType)
{
	if (IsPTZ() && NewType!=ETSAVCameraType::PTZ && LensPreset==ETSAVLensPreset::PTZZoom)
		LensPreset=ETSAVLensPreset::BroadcastZoom;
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
		if (IsPTZ() && NewPreset!=ETSAVLensPreset::PTZZoom)
			ZoomNormalized = FMath::Clamp((FocalLengthMm-4.f)/76.f, 0.f, 1.f);
	}
	ApplyCameraConfiguration();
}

void ATSAVCameraActor::SetLens(const float NewFocalLengthMm, const float NewAperture, const float NewFocusDistanceCm)
{
	// A PTZ has an integral 4–80 mm lens. Initial framing, manual focal length
	// and subsequent zoom commands must all drive its same normalized encoder.
	LensPreset = IsPTZ() ? ETSAVLensPreset::PTZZoom : ETSAVLensPreset::Custom;
	FocalLengthMm = FMath::Clamp(NewFocalLengthMm, 1.0f, 2000.0f);
	if (IsPTZ()) ZoomNormalized = FMath::Clamp((FocalLengthMm-4.f)/76.f, 0.f, 1.f);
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

void ATSAVCameraActor::SetBroadcastDimensions()
{
	BaseVisual->SetRelativeScale3D(FVector(.35,.35,.08));
	BaseVisual->SetRelativeLocation(FVector(0,0,-22));
	BodyVisual->SetRelativeScale3D(FVector(.32,.22,.20));
	LensVisual->SetRelativeScale3D(FVector(.15,.15,.31));
	LensVisual->SetRelativeLocation(FVector(30,0,0));
	CineCamera->SetRelativeLocation(FVector(50,0,0));
	SceneCapture->SetRelativeLocation(FVector(50,0,0));
}

void ATSAVCameraActor::UpdateHousing()
{
	// Rebuild only on a type transition. Pan, tilt, zoom and iris changes move
	// the existing pivots, never the shared pole or the other head.
	const bool bHasPTZHousing=!PTZDetails.IsEmpty();
	if (IsPTZ()==bHasPTZHousing) return;
	if (!IsPTZ())
	{
		for (auto& Detail:PTZDetails) if (IsValid(Detail.Get())) Detail->DestroyComponent();
		PTZDetails.Reset();
		auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
		BaseVisual->SetStaticMesh(Cube);
		BodyVisual->SetStaticMesh(Cube);
		SetBroadcastDimensions();
		return;
	}
	auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder=LensVisual->GetStaticMesh();
	auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!Cube || !Cylinder || !Sphere) return;
	// Dimensions are in cm. The stationary foot sits exactly 20 cm below
	// the tilt axis. The complete moving envelope fits a 38 cm dual bar.
	BaseVisual->SetStaticMesh(Cylinder);
	BaseVisual->SetRelativeScale3D(FVector(.205,.205,.034));
	BaseVisual->SetRelativeLocation(FVector(0,0,-18.3));
	BodyVisual->SetStaticMesh(Sphere);
	BodyVisual->SetRelativeScale3D(FVector(.177,.159,.172));
	LensVisual->SetRelativeScale3D(FVector(.105,.105,.060));
	LensVisual->SetRelativeLocation(FVector(9.2,0,0));
	CineCamera->SetRelativeLocation(FVector(14,0,0));
	SceneCapture->SetRelativeLocation(FVector(14,0,0));

	auto Part=[this](USceneComponent* Parent,UStaticMesh* Shape,FVector Center,FVector Size,FColor Color,FRotator Rotation=FRotator::ZeroRotator)
	{
		auto* Piece=NewObject<UStaticMeshComponent>(this,NAME_None,RF_Transient);
		PTZDetails.Add(Piece);
		Piece->SetupAttachment(Parent);
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetStaticMesh(Shape);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetRelativeTransform(FTransform(Rotation,Center,Size*.01));
		TSAVScenery::Tint(Piece,Color);
		Piece->RegisterComponent();
	};
	const FColor Graphite(37,44,54), Rim(81,91,103), Black(14,18,23);
	Part(SceneRoot,Cylinder,FVector(0,0,-16.35),FVector(18.4,18.4,.5),Black);
	Part(PanPivot,Cylinder,FVector(0,0,-14.8),FVector(21.4,21.4,2.6),Graphite);
	Part(PanPivot,Cylinder,FVector(0,0,-13.45),FVector(18.8,18.8,.45),Rim);
	const FRotator Axle(0,0,90);
	for (int32 Side : {-1,1})
	{
		Part(PanPivot,Cube,FVector(0,Side*9.3,-7.5),FVector(8.4,2.7,15),Graphite);
		Part(PanPivot,Cylinder,FVector(0,Side*9.1,0),FVector(8.4,8.4,3.7),Graphite,Axle);
		Part(PanPivot,Cylinder,FVector(0,Side*11.05,0),FVector(5.8,5.8,.45),Rim,Axle);
		Part(PanPivot,Cylinder,FVector(0,Side*11.35,0),FVector(5.2,5.2,.3),Black,Axle);
	}
	const FRotator Glass(90,0,0);
	Part(TiltPivot,Cylinder,FVector(11.75,0,0),FVector(10.9,10.9,.6),Rim,Glass);
	Part(TiltPivot,Cylinder,FVector(12.45,0,0),FVector(9.9,9.9,.8),Black,Glass);
	Part(TiltPivot,Sphere,FVector(12.6,0,0),FVector(1.1,7.7,7.7),FColor(33,73,93));
	Part(SceneRoot,Cube,FVector(10.25,0,-18.2),FVector(.2,1.35,.6),FColor(42,191,166));
}

void ATSAVCameraActor::SetOperatorVideoEnabled(bool bEnable)
{
	bEnableVideoOutput=bEnable;
	ApplyCameraConfiguration();
}

bool ATSAVCameraActor::StoreShot(const FString& Name)
{
	const FString Clean=Name.TrimStartAndEnd();
	if (Clean.IsEmpty() || Clean.Len()>80 || Shots.Num()>=100 ||
		Shots.ContainsByPredicate([&](const auto& Shot){return Shot.Name.Equals(Clean,ESearchCase::IgnoreCase);})) return false;
	auto& Shot=Shots.AddDefaulted_GetRef();
	Shot.Name=Clean;
	CaptureCameraKey(Shot.Pose);
	return true;
}

UTexture* ATSAVCameraActor::SampleMonitor(int32 WidthLimit,int32 FramesPerSecond,double Now)
{
	if (!bEnableVideoOutput || !SceneCapture || !SceneCapture->IsRegistered() || !VideoRenderTarget) return nullptr;
	// A real bus, private monitor or another full-rate consumer always wins.
	if (SceneCapture->bCaptureEveryFrame || WidthLimit<=0 || FramesPerSecond<=0) return VideoRenderTarget;
	if (!MonitorSensor)
	{
		MonitorSensor=NewObject<USceneCaptureComponent2D>(this,NAME_None,RF_Transient);
		MonitorSensor->SetupAttachment(SceneCapture);
		MonitorSensor->bCaptureEveryFrame=false;
		MonitorSensor->bCaptureOnMovement=false;
		MonitorSensor->bRenderInMainRenderer=false;
		MonitorSensor->CaptureSource=SceneCapture->CaptureSource;
		MonitorSensor->ShowFlags=SceneCapture->ShowFlags;
		MonitorSensor->HiddenComponents=SceneCapture->HiddenComponents;
		MonitorSensor->RegisterComponent();
	}
	const int32 Width=FMath::Min(VideoRenderTarget->SizeX,FMath::Max(160,WidthLimit));
	const int32 Height=FMath::Max(1,FMath::RoundToInt(double(Width)*VideoRenderTarget->SizeY/VideoRenderTarget->SizeX));
	UTextureRenderTarget2D* RT=MonitorSensor->TextureTarget;
	if (!RT || RT->SizeX!=Width || RT->SizeY!=Height)
	{
		RT=NewObject<UTextureRenderTarget2D>(this,NAME_None,RF_Transient);
		RT->RenderTargetFormat=RTF_RGBA8;
		RT->ClearColor=FLinearColor::Black;
		RT->InitAutoFormat(Width,Height);
		MonitorSensor->TextureTarget=RT;
		NextMonitor=0.;
	}
	if (Now>=NextMonitor)
	{
		// Keep fractional frame time between updates; never queue catch-up renders.
		const double Period=1./FramesPerSecond;
		NextMonitor=NextMonitor<=Now-Period ? Now+Period : NextMonitor+Period;
		MonitorSensor->FOVAngle=SceneCapture->FOVAngle;
		MonitorSensor->PostProcessSettings=SceneCapture->PostProcessSettings;
		MonitorSensor->PostProcessBlendWeight=SceneCapture->PostProcessBlendWeight;
		MonitorSensor->CaptureSceneDeferred();
	}
	return RT;
}

void ATSAVCameraActor::SetTSAVRealtimeCapture(AActor* Router, bool bActive)
{
	if (bActive) RealtimeRouters.Add(Router);
	else RealtimeRouters.Remove(Router);
	UpdateCaptureMode();
}

void ATSAVCameraActor::UpdateCaptureMode()
{
	// Timeline keys still move off-air heads. Movement would enqueue a render
	// even with ticking disabled. Only the editor previews every camera.
	const bool bEditorMonitor = GetWorld() && !GetWorld()->IsGameWorld();
	const bool bLive = bEnableVideoOutput && (bEditorMonitor || !RealtimeRouters.IsEmpty());
	const bool bStarting = bLive && !SceneCapture->bCaptureEveryFrame;
	SceneCapture->bCaptureOnMovement = bEditorMonitor;
	SceneCapture->bCaptureEveryFrame = bLive;
	SceneCapture->SetComponentTickEnabled(bLive);
	// A cut may occur after the capture tick. Queue the current shot immediately.
	if (bStarting && SceneCapture->IsRegistered()) SceneCapture->CaptureSceneDeferred();
}

void ATSAVCameraActor::ApplyCameraConfiguration()
{
	if (!CineCamera || !SceneCapture)
	{
		return;
	}
	UpdateHousing();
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
	SceneCapture->ShowFlags.SetTemporalAA(false);
	SceneCapture->ShowFlags.SetMotionBlur(false);
	ApplyOpticalPostProcess(SceneCapture->PostProcessSettings);
	SceneCapture->PostProcessBlendWeight = 1.0f;
	SceneCapture->SetVisibility(bEnableVideoOutput);
	UpdateRenderTarget();
	ApplyPTZPreview();
	UpdateCaptureMode();
	// Refresh lens edits in non-realtime editor viewports, too.
	if (bEnableVideoOutput && SceneCapture->bCaptureOnMovement && SceneCapture->IsRegistered())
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
	if (UTSAVOutputPolicy::Blocked(this,ETSAVOutput::Visca)) return false;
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
	if (bBankB) Root->SetBoolField(TEXT("operatorB"),true);
	if (!Shots.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const auto& Shot:Shots)
		{
			const auto Value=MakeShared<FJsonObject>();
			Value->SetStringField(TEXT("name"),Shot.Name);
			Value->SetNumberField(TEXT("pan"),Shot.Pose.Pan);
			Value->SetNumberField(TEXT("tilt"),Shot.Pose.Tilt);
			Value->SetNumberField(TEXT("focal"),Shot.Pose.Focal);
			Value->SetNumberField(TEXT("iris"),Shot.Pose.Aperture);
			Value->SetNumberField(TEXT("focus"),Shot.Pose.Focus);
			Value->SetNumberField(TEXT("zoom"),Shot.Pose.Zoom);
			Values.Add(MakeShared<FJsonValueObject>(Value));
		}
		Root->SetArrayField(TEXT("shots"),Values);
	}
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
	bBankB=false;
	Root->TryGetBoolField(TEXT("operatorB"),bBankB);
	Shots.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
	if (Root->TryGetArrayField(TEXT("shots"),Values))
		for (const auto& Value:*Values)
		{
			const TSharedPtr<FJsonObject>* Json=nullptr;
			FTSAVNamedCameraShot Shot;
			auto& K=Shot.Pose;
			if (Shots.Num()>=100) break;
			if (!Value || !Value->TryGetObject(Json) || !Json || !*Json ||
				!(*Json)->TryGetStringField(TEXT("name"),Shot.Name) || Shot.Name.Len()>80 || Shot.Name.TrimStartAndEnd().IsEmpty() ||
				!(*Json)->TryGetNumberField(TEXT("pan"),K.Pan) || !(*Json)->TryGetNumberField(TEXT("tilt"),K.Tilt) ||
				!(*Json)->TryGetNumberField(TEXT("focal"),K.Focal) || !(*Json)->TryGetNumberField(TEXT("iris"),K.Aperture) ||
				!(*Json)->TryGetNumberField(TEXT("focus"),K.Focus) || !(*Json)->TryGetNumberField(TEXT("zoom"),K.Zoom)) continue;
			if (FMath::Abs(K.Pan)<=180. && FMath::Abs(K.Tilt)<=90. && K.Focal>=1. && K.Focal<=2000. &&
				K.Aperture>=.7 && K.Aperture<=64. && K.Focus>=1. && K.Focus<=1000000. && K.Zoom>=0. && K.Zoom<=1.)
				Shots.Add(MoveTemp(Shot));
		}
	ApplyCameraConfiguration();
	return true;
}
