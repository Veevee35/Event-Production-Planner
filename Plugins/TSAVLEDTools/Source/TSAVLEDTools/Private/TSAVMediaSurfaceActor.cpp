// Copyright TSAV. All Rights Reserved.

#include "TSAVMediaSurfaceActor.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/CollisionProfile.h"
#include "Materials/Material.h"
#include "MediaComponent.h"
#include "MediaPlayer.h"
#include "MediaPlaylist.h"
#include "MediaSource.h"
#include "MediaTexture.h"
#include "Engine/World.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TSAVVideoMaterial.h"
#include "TSAVVideoSwitcher.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVMediaSurfaceActor)

namespace TSAVLEDTools::Private
{
	const TCHAR* DefaultDisplayMaterialPath = TEXT("/TSAVLEDTools/Materials/M_TSAV_LEDCanvasVideo.M_TSAV_LEDCanvasVideo");
	const TCHAR* DefaultFrameMaterialPath = TEXT("/TSAVLEDTools/Materials/M_TSAV_LEDCanvasFrame.M_TSAV_LEDCanvasFrame");
	const TCHAR* RectangleSubpixelTexturePath = TEXT("/TSAVLEDTools/Subpixels/T_TSAV_Subpixel_RectangleRGB.T_TSAV_Subpixel_RectangleRGB");
	const TCHAR* RoundSubpixelTexturePath = TEXT("/TSAVLEDTools/Subpixels/T_TSAV_Subpixel_RoundRGB.T_TSAV_Subpixel_RoundRGB");
	const TCHAR* RoundLinearSubpixelTexturePath = TEXT("/TSAVLEDTools/Subpixels/T_TSAV_Subpixel_RoundLinear.T_TSAV_Subpixel_RoundLinear");
}

ATSAVMediaSurfaceActor::ATSAVMediaSurfaceActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	DisplaySurface = CreateGeometryComponent(TEXT("Display Surface"), false);
	MediaComponent = CreateDefaultSubobject<UMediaComponent>(TEXT("Media"));
	// LEDCanvasVideo uses the same Texture2D sampler for routed feeds and
	// local playback. Choose the output before OnRegister builds its resource.
	if (UMediaTexture* Texture = MediaComponent->GetMediaTexture())
	{
		Texture->NewStyleOutput = true;
	}

	// Constructor helpers create native hard references that Unreal's cooker can
	// follow without forcing every asset in every enabled plugin into the build.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DisplayMaterialAsset(TSAVLEDTools::Private::DefaultDisplayMaterialPath);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FrameMaterialAsset(TSAVLEDTools::Private::DefaultFrameMaterialPath);
	static ConstructorHelpers::FObjectFinder<UTexture> RectangleSubpixelAsset(TSAVLEDTools::Private::RectangleSubpixelTexturePath);
	static ConstructorHelpers::FObjectFinder<UTexture> RoundSubpixelAsset(TSAVLEDTools::Private::RoundSubpixelTexturePath);
	static ConstructorHelpers::FObjectFinder<UTexture> RoundLinearSubpixelAsset(TSAVLEDTools::Private::RoundLinearSubpixelTexturePath);
	if (DisplayMaterialAsset.Succeeded()) { DisplayMaterial = DisplayMaterialAsset.Object; }
	if (FrameMaterialAsset.Succeeded()) { FrameMaterial = FrameMaterialAsset.Object; }
	if (RectangleSubpixelAsset.Succeeded()) { DefaultRectangleSubpixelTexture = RectangleSubpixelAsset.Object; }
	if (RoundSubpixelAsset.Succeeded()) { DefaultRoundSubpixelTexture = RoundSubpixelAsset.Object; }
	if (RoundLinearSubpixelAsset.Succeeded()) { DefaultRoundLinearSubpixelTexture = RoundLinearSubpixelAsset.Object; }
}

void ATSAVMediaSurfaceActor::BeginPlay()
{
	Super::BeginPlay();
	ResolveVideoSwitcher();
	ApplyDisplayMaterial();
	UpdatePlayback(true);
}

void ATSAVMediaSurfaceActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (VideoSwitcher)
	{
		VideoSwitcher->OnBusChanged.RemoveDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
		if (EndPlayReason==EEndPlayReason::Destroyed && IsValid(VideoSwitcher) && ATSAVVideoSwitcher::IsConfidenceBus(VideoBusName))
		{
			auto* Previous = VideoSwitcher.Get();
			VideoSwitcher = nullptr;
			Previous->UpdateRealtimeProviders();
		}
	}
	if (UMediaPlayer* Player = GetMediaPlayer())
	{
		Player->Close();
	}

	Super::EndPlay(EndPlayReason);
}

void ATSAVMediaSurfaceActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ResolveVideoSwitcher();
	ApplyDisplayMaterial();
	UpdatePlayback(false);
}

#if WITH_EDITOR
void ATSAVMediaSurfaceActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ApplyDisplayMaterial();
	UpdatePlayback(PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(ATSAVMediaSurfaceActor, MediaSource));
}
#endif

void ATSAVMediaSurfaceActor::RefreshMedia()
{
	ApplyDisplayMaterial();
	UpdatePlayback(true);
}

void ATSAVMediaSurfaceActor::PlayMedia()
{
	if (UMediaPlayer* Player = GetMediaPlayer())
	{
		Player->SetLooping(bLoop);
		Player->PlayOnOpen = true;

		UMediaSource* ActiveSource = ResolveActiveMediaSource();
		if (ActiveSource && ActiveSource->Validate() && Player->GetUrl() != ActiveSource->GetUrl())
		{
			Player->OpenSource(ActiveSource);
		}
		else
		{
			Player->Play();
		}
	}
}

void ATSAVMediaSurfaceActor::PauseMedia()
{
	if (UMediaPlayer* Player = GetMediaPlayer())
	{
		Player->Pause();
	}
}

void ATSAVMediaSurfaceActor::CloseMedia()
{
	if (UMediaPlayer* Player = GetMediaPlayer())
	{
		Player->Close();
	}
}

UMediaPlayer* ATSAVMediaSurfaceActor::GetMediaPlayer() const
{
	return MediaComponent ? MediaComponent->GetMediaPlayer() : nullptr;
}

UMediaTexture* ATSAVMediaSurfaceActor::GetMediaTexture() const
{
	return MediaComponent ? MediaComponent->GetMediaTexture() : nullptr;
}

void ATSAVMediaSurfaceActor::SetVideoRoute(ATSAVVideoSwitcher* Switcher, const FName BusName)
{
	auto* Previous = ATSAVVideoSwitcher::IsConfidenceBus(VideoBusName) ? VideoSwitcher.Get() : nullptr;
	if (VideoSwitcher && VideoSwitcher != Switcher)
	{
		VideoSwitcher->OnBusChanged.RemoveDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
	}
	VideoSwitcher = Switcher;
	VideoSwitcherId = Switcher ? Switcher->SwitcherId : FGuid();
	VideoBusName = BusName.IsNone() ? FName(TEXT("Program")) : BusName;
	bUseVideoSwitcher = Switcher != nullptr;
	if (VideoSwitcher)
	{
		VideoSwitcher->OnBusChanged.AddUniqueDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
		if (ATSAVVideoSwitcher::IsConfidenceBus(VideoBusName)) VideoSwitcher->UpdateRealtimeProviders();
	}
	if (IsValid(Previous) && (Previous!=Switcher || !ATSAVVideoSwitcher::IsConfidenceBus(VideoBusName)))
		Previous->UpdateRealtimeProviders();
	RefreshMedia();
}

void ATSAVMediaSurfaceActor::ClearVideoRoute()
{
	SetVideoRoute(nullptr,VideoBusName);
}

bool ATSAVMediaSurfaceActor::EnsureVideoRouteBinding(ATSAVVideoSwitcher* Switcher, const FName BusName)
{
	if (!bUseVideoSwitcher || !Switcher || !VideoBusName.IsEqual(BusName))
	{
		return false;
	}
	const bool bMatchesSwitcher = VideoSwitcher == Switcher
		|| (VideoSwitcherId.IsValid() && VideoSwitcherId == Switcher->SwitcherId);
	if (!bMatchesSwitcher)
	{
		return false;
	}
	if (VideoSwitcher && VideoSwitcher != Switcher)
	{
		VideoSwitcher->OnBusChanged.RemoveDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
	}
	VideoSwitcher = Switcher;
	VideoSwitcherId = Switcher->SwitcherId;
	Switcher->OnBusChanged.AddUniqueDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
	return true;
}

void ATSAVMediaSurfaceActor::HandleSwitcherBusChanged(const FName BusName)
{
	if (bUseVideoSwitcher && BusName.IsEqual(VideoBusName))
	{
		// Repeated bus cues repair stale texture bindings without restarting a playing,
		// paused or still-opening source. Explicit RefreshMedia still forces a reopen.
		ApplyDisplayMaterial(true);
		UMediaPlayer* Player = GetMediaPlayer();
		UMediaSource* Source = ResolveActiveMediaSource();
		if (Player && Source && !Player->HasError() && !Player->IsClosed()
			&& Player->GetPlaylist() && Player->GetPlaylist()->Get(Player->GetPlaylistIndex()) == Source
			&& Player->GetUrl() == Source->GetUrl())
		{
			return;
		}
		UpdatePlayback(true);
	}
}

ATSAVVideoSwitcher* ATSAVMediaSurfaceActor::ResolveVideoSwitcher()
{
	if (!bUseVideoSwitcher)
	{
		return nullptr;
	}
	if (!IsValid(VideoSwitcher) && VideoSwitcherId.IsValid() && GetWorld())
	{
		for (TActorIterator<ATSAVVideoSwitcher> It(GetWorld()); It; ++It)
		{
			if (It->SwitcherId == VideoSwitcherId)
			{
				VideoSwitcher = *It;
				break;
			}
		}
	}
	if (VideoSwitcher)
	{
		VideoSwitcherId = VideoSwitcher->SwitcherId;
		VideoSwitcher->OnBusChanged.AddUniqueDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
	}
	return VideoSwitcher;
}

UMediaSource* ATSAVMediaSurfaceActor::ResolveActiveMediaSource()
{
	if (bUseVideoSwitcher)
	{
		if (ATSAVVideoSwitcher* Switcher = ResolveVideoSwitcher())
		{
			return Switcher->GetOutputMediaSource(VideoBusName);
		}
		return nullptr;
	}
	return MediaSource;
}

UTexture* ATSAVMediaSurfaceActor::ResolveRoutedTexture()
{
	if (bUseVideoSwitcher)
	{
		if (ATSAVVideoSwitcher* Switcher = ResolveVideoSwitcher())
		{
			return Switcher->GetOutputTexture(VideoBusName);
		}
	}
	return nullptr;
}

FIntPoint ATSAVMediaSurfaceActor::GetSurfaceResolutionPixels() const
{
	const FIntPoint Resolution = GetNativePixelResolution();
	return FIntPoint(FMath::Max(Resolution.X, 1), FMath::Max(Resolution.Y, 1));
}

bool ATSAVMediaSurfaceActor::IsCanvasMappingValid() const
{
	if (!bUseCanvasMapping)
	{
		return true;
	}

	const FIntPoint SurfaceResolution = GetSurfaceResolutionPixels();
	return CanvasResolution.X > 0 && CanvasResolution.Y > 0 &&
		CanvasPosition.X >= 0 && CanvasPosition.Y >= 0 &&
		CanvasPosition.X + SurfaceResolution.X <= CanvasResolution.X &&
		CanvasPosition.Y + SurfaceResolution.Y <= CanvasResolution.Y;
}

void ATSAVMediaSurfaceActor::ApplyFrameMaterial(UStaticMeshComponent* MeshComponent) const
{
	if (MeshComponent)
	{
		MeshComponent->SetMaterial(0, ResolveFrameMaterial());
	}
}

UStaticMeshComponent* ATSAVMediaSurfaceActor::CreateGeometryComponent(FName ComponentName, bool bEnableCollision)
{
	UStaticMeshComponent* Component = CreateDefaultSubobject<UStaticMeshComponent>(ComponentName);
	Component->SetupAttachment(SceneRoot);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCollisionEnabled(bEnableCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Component->SetCollisionProfileName(bEnableCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Component->SetStaticMesh(CubeMesh.Object);
	}

	return Component;
}

UMaterialInterface* ATSAVMediaSurfaceActor::ResolveFrameMaterial() const
{
	if (FrameMaterial)
	{
		return FrameMaterial;
	}

	if (UMaterialInterface* BundledMaterial = LoadObject<UMaterialInterface>(nullptr, TSAVLEDTools::Private::DefaultFrameMaterialPath))
	{
		return BundledMaterial;
	}

	return UMaterial::GetDefaultMaterial(MD_Surface);
}

void ATSAVMediaSurfaceActor::OnDisplayMaterialUpdated(UMaterialInterface* AppliedMaterial)
{
}

void ATSAVMediaSurfaceActor::SetDiagnosticTexture(UTexture* Texture)
{
	if (DiagnosticTexture == Texture) return;
	DiagnosticTexture = Texture;
	ApplyDisplayMaterial(true);
}

void ATSAVMediaSurfaceActor::ApplyDisplayMaterial(bool bReuseInstance)
{
	if (!DisplaySurface)
	{
		return;
	}

	UMaterialInterface* BaseMaterial = ResolveDisplayMaterial();
	if (!bReuseInstance || !IsValid(DisplayMaterialInstance.Get())
		|| DisplayMaterialInstance->GetOuter() != this || DisplayMaterialInstance->Parent != BaseMaterial)
	{
		DisplayMaterialInstance = UTSAVVideoMaterial::CreateForSurface(BaseMaterial, this);
	}
	if (!DisplayMaterialInstance)
	{
		DisplaySurface->SetMaterial(0, BaseMaterial);
		OnDisplayMaterialUpdated(BaseMaterial);
		return;
	}

	// The standalone stage cameras use a fixed low exposure for high-output fixtures.
	// Keep saved LED controls and imported wall settings in their existing units.
	const bool bStageView = GetWorld() && GetWorld()->IsGameWorld() && GetWorld()->GetMapName().Contains(TEXT("L_TSAV_App"));
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("EmissiveStrength"), EmissiveStrength * (bStageView ? 14.f : 1.f));
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("SubpixelStrength"), SubpixelLayout == ETSAVLEDSubpixelLayout::None ? 0.0f : FMath::Clamp(SubpixelStrength, 0.0f, 1.0f));

	const FIntPoint SurfaceResolution = GetSurfaceResolutionPixels();
	const float SafeCanvasWidth = static_cast<float>(FMath::Max(CanvasResolution.X, 1));
	const float SafeCanvasHeight = static_cast<float>(FMath::Max(CanvasResolution.Y, 1));
	const bool bUseCanvas = bUseCanvasMapping && !HasDiagnosticTexture();
	const float ScaleX = bUseCanvas ? SurfaceResolution.X / SafeCanvasWidth : 1.0f;
	const float ScaleY = bUseCanvas ? SurfaceResolution.Y / SafeCanvasHeight : 1.0f;
	const float OffsetX = bUseCanvas ? CanvasPosition.X / SafeCanvasWidth : 0.0f;
	const float OffsetY = bUseCanvas ? CanvasPosition.Y / SafeCanvasHeight : 0.0f;

	DisplayMaterialInstance->SetScalarParameterValue(TEXT("CanvasScaleX"), ScaleX);
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("CanvasScaleY"), ScaleY);
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("CanvasOffsetX"), OffsetX);
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("CanvasOffsetY"), OffsetY);
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("CanvasVisible"), (HasDiagnosticTexture() || IsCanvasMappingValid()) ? 1.0f : 0.0f);
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("SurfaceResolutionX"), static_cast<float>(SurfaceResolution.X));
	DisplayMaterialInstance->SetScalarParameterValue(TEXT("SurfaceResolutionY"), static_cast<float>(SurfaceResolution.Y));

	UTexture* SubpixelTexture = DefaultRectangleSubpixelTexture.Get();
	if (SubpixelLayout == ETSAVLEDSubpixelLayout::RoundRGB)
	{
		SubpixelTexture = DefaultRoundSubpixelTexture.Get();
	}
	else if (SubpixelLayout == ETSAVLEDSubpixelLayout::RoundLinear)
	{
		SubpixelTexture = DefaultRoundLinearSubpixelTexture.Get();
	}
	if (SubpixelTexture)
	{
		DisplayMaterialInstance->SetTextureParameterValue(TEXT("SubpixelTexture"), SubpixelTexture);
	}
	UTexture* ActiveTexture = HasDiagnosticTexture() ? DiagnosticTexture.Get() : ResolveRoutedTexture();
	if (!ActiveTexture)
	{
		ActiveTexture = GetMediaTexture();
	}
	DisplayedVideoTexture = ActiveTexture;
	if (ActiveTexture)
	{
		DisplayMaterialInstance->SetTextureParameterValue(TEXT("MediaTexture"), ActiveTexture);
	}

	DisplaySurface->SetMaterial(0, DisplayMaterialInstance);
	OnDisplayMaterialUpdated(DisplayMaterialInstance);
}

void ATSAVMediaSurfaceActor::UpdatePlayback(bool bForceReopen)
{
	UMediaPlayer* Player = GetMediaPlayer();
	if (!Player)
	{
		return;
	}

	Player->SetLooping(bLoop);
	Player->PlayOnOpen = bAutoPlay;

	UMediaSource* ActiveSource = ResolveActiveMediaSource();
	if (!ActiveSource || !ActiveSource->Validate())
	{
		if (!Player->GetUrl().IsEmpty())
		{
			Player->Close();
		}
		return;
	}

	const UWorld* World = GetWorld();
	const bool bIsGameWorld = World && World->IsGameWorld();
	if (!bIsGameWorld && !bPlayInEditor)
	{
		return;
	}

	if (bForceReopen || Player->GetUrl() != ActiveSource->GetUrl())
	{
		Player->OpenSource(ActiveSource);
	}
	else if (bAutoPlay && !Player->IsPlaying())
	{
		Player->Play();
	}
}

FString ATSAVMediaSurfaceActor::CaptureTSAVState() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("mediaSource"), MediaSource ? MediaSource->GetPathName() : FString());
	Root->SetBoolField(TEXT("useSwitcher"), bUseVideoSwitcher);
	Root->SetStringField(TEXT("switcherId"), VideoSwitcherId.ToString(EGuidFormats::DigitsWithHyphens));
	Root->SetStringField(TEXT("bus"), VideoBusName.ToString());
	Root->SetBoolField(TEXT("autoPlay"), bAutoPlay);
	Root->SetBoolField(TEXT("loop"), bLoop);
	Root->SetNumberField(TEXT("emissive"), EmissiveStrength);
	Root->SetNumberField(TEXT("subpixelLayout"), static_cast<uint8>(SubpixelLayout));
	Root->SetNumberField(TEXT("subpixelStrength"), SubpixelStrength);
	Root->SetNumberField(TEXT("canvasWidth"), CanvasResolution.X);
	Root->SetNumberField(TEXT("canvasHeight"), CanvasResolution.Y);
	Root->SetNumberField(TEXT("canvasX"), CanvasPosition.X);
	Root->SetNumberField(TEXT("canvasY"), CanvasPosition.Y);
	Root->SetBoolField(TEXT("canvasMapping"), bUseCanvasMapping);
	FString Result;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
	return Result;
}

bool ATSAVMediaSurfaceActor::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (State.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State), Root) || !Root)
	{
		return false;
	}
	auto* Previous = ATSAVVideoSwitcher::IsConfidenceBus(VideoBusName) ? VideoSwitcher.Get() : nullptr;
	if (IsValid(VideoSwitcher))
		VideoSwitcher->OnBusChanged.RemoveDynamic(this, &ATSAVMediaSurfaceActor::HandleSwitcherBusChanged);
	const FString SourcePath = Root->GetStringField(TEXT("mediaSource"));
	MediaSource = SourcePath.IsEmpty() ? nullptr : LoadObject<UMediaSource>(nullptr, *SourcePath);
	bUseVideoSwitcher = Root->GetBoolField(TEXT("useSwitcher"));
	FGuid::Parse(Root->GetStringField(TEXT("switcherId")), VideoSwitcherId);
	VideoBusName = FName(*Root->GetStringField(TEXT("bus")));
	bAutoPlay = Root->GetBoolField(TEXT("autoPlay"));
	bLoop = Root->GetBoolField(TEXT("loop"));
	EmissiveStrength = Root->GetNumberField(TEXT("emissive"));
	double SubpixelLayoutValue = static_cast<uint8>(SubpixelLayout);
	if (Root->TryGetNumberField(TEXT("subpixelLayout"), SubpixelLayoutValue))
	{
		SubpixelLayout = static_cast<ETSAVLEDSubpixelLayout>(FMath::Clamp(
			FMath::RoundToInt(SubpixelLayoutValue), 0, static_cast<int32>(ETSAVLEDSubpixelLayout::RoundLinear)));
	}
	double SubpixelStrengthValue = SubpixelStrength;
	if (Root->TryGetNumberField(TEXT("subpixelStrength"), SubpixelStrengthValue))
	{
		SubpixelStrength = FMath::Clamp(static_cast<float>(SubpixelStrengthValue), 0.0f, 1.0f);
	}
	CanvasResolution.X = Root->GetIntegerField(TEXT("canvasWidth"));
	CanvasResolution.Y = Root->GetIntegerField(TEXT("canvasHeight"));
	CanvasPosition.X = Root->GetIntegerField(TEXT("canvasX"));
	CanvasPosition.Y = Root->GetIntegerField(TEXT("canvasY"));
	bUseCanvasMapping = Root->GetBoolField(TEXT("canvasMapping"));
	VideoSwitcher = nullptr;
	ResolveVideoSwitcher();
	if (IsValid(Previous)) Previous->UpdateRealtimeProviders();
	if (VideoSwitcher && VideoSwitcher!=Previous && ATSAVVideoSwitcher::IsConfidenceBus(VideoBusName))
		VideoSwitcher->UpdateRealtimeProviders();
	RefreshMedia();
	return true;
}

UMaterialInterface* ATSAVMediaSurfaceActor::ResolveDisplayMaterial() const
{
	if (DisplayMaterial)
	{
		return DisplayMaterial;
	}

	if (UMaterialInterface* BundledMaterial = LoadObject<UMaterialInterface>(nullptr, TSAVLEDTools::Private::DefaultDisplayMaterialPath))
	{
		return BundledMaterial;
	}

	return UMaterial::GetDefaultMaterial(MD_Surface);
}
