// Copyright TSAV. All Rights Reserved.

#include "TSAVVideoSwitcher.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/App.h"
#include "Components/SceneComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MediaSource.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StreamMediaSource.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVVideoSourceProvider.h"
#include "Misc/ComparisonUtility.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVVideoSwitcher)

namespace TSAVVideoSwitcher::Private
{
	// A camera-free first look for the stage. The center stays dark for IMAG
	// exposures and presenters. Generate once and share it across undo/redo.
	static UTexture2D* StageGraphic()
	{
		static TWeakObjectPtr<UTexture2D> Cached;
		if(Cached.IsValid())return Cached.Get();
		constexpr int32 W=1536,H=768;
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(W*H);
		const auto Glow=[](float D){return 1.f/(1.f+D*D);};
		const auto Byte=[](float V){return uint8(FMath::Clamp(V+.5f,0.f,255.f));};
		for(int32 X=0;X<W;++X)
		{
			const float U=(X+.5f)/W;
			const float Sweep=.68f+.23f*FMath::Sin(5.1f*U-.4f)-.21f*U;
			const float Arc=.13f+.48f*U+.17f*FMath::Sin(5.3f*U+.4f);
			const float Left=Glow(5.f*(U-.07f)), Right=Glow(4.f*(U-.89f));
			for(int32 Y=0;Y<H;++Y)
			{
				const float V=(Y+.5f)/H;
				const float A=V-Sweep,B=V-Arc;
				const float Blue=Glow(A*(A>0?4.f:13.f))*(.32f+Right)+Glow(5.f*B)*Left;
				const float Violet=Glow(4.f*(V-.18f))*Right+Glow(3.f*(V-.85f))*Left;
				const float Aqua=(.44f*Glow(A*34)+.38f*Glow(A*240)+.24f*Glow((A+.026f*U)*350))*Right
					+(.34f*Glow(B*21)+.48f*Glow(B*260))*Left;
				const float Gold=(.72f*Glow((A-.08f-.11f*U)*275)+.17f*Glow((A-.08f-.11f*U)*22))*Left;
				Pixels[Y*W+X]=FColor(Byte(6+27*Violet+60*Aqua+235*Gold),Byte(12+44*Blue+170*Aqua+118*Gold),
					Byte(37+110*Blue+80*Violet+114*Aqua+19*Gold));
			}
		}
		auto* Texture=UTexture2D::CreateTransient(W,H,PF_B8G8R8A8,NAME_None,
			TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Pixels.GetData()),Pixels.Num()*sizeof(FColor)));
		if(Texture)
		{
			Texture->SRGB=true;
			Texture->UpdateResource();
			Cached=Texture;
		}
		return Texture;
	}

	static bool IsStillPath(const FString& Path)
	{
		if(Path.IsEmpty() || Path.Len()>4095 || FPaths::IsRelative(Path) || Path.StartsWith(TEXT("//")) ||
			Path.StartsWith(TEXT("\\\\")) || Path.Contains(TEXT("://")))return false;
		const FString Extension=FPaths::GetExtension(Path).ToLower();
		return Extension==TEXT("png") || Extension==TEXT("jpg") || Extension==TEXT("jpeg");
	}

	static UTexture2D* ReadStill(const FString& Path,FString& Error)
	{
		Error=TEXT("Choose a readable PNG or JPEG on a local drive.");
		if(!IsStillPath(Path))return nullptr;
		TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path));
		if(!File || File->TotalSize()<16)return nullptr;
		if(File->TotalSize()>32*1024*1024){Error=TEXT("Choose an image no larger than 32 MB.");return nullptr;}
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(int32(File->TotalSize()));
		File->Serialize(Bytes.GetData(),Bytes.Num());
		if(File->IsError())return nullptr;
		// Inspect the actual header before asking the decoder to allocate pixels.
		auto& Images=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const EImageFormat Format=Images.DetectImageFormat(Bytes.GetData(),Bytes.Num());
		if(Format!=EImageFormat::PNG && Format!=EImageFormat::JPEG && Format!=EImageFormat::GrayscaleJPEG)return nullptr;
		auto Header=Images.CreateImageWrapper(Format);
		if(!Header || !Header->SetCompressed(Bytes.GetData(),Bytes.Num()))return nullptr;
		const int64 W=Header->GetWidth(),H=Header->GetHeight();
		if(W<1 || H<1 || W>8192 || H>8192 || W*H>4096*4096)
		{
			Error=TEXT("Choose an image up to 8,192 px per side and 16,777,216 pixels total.");
			return nullptr;
		}
		Header.Reset();
		auto* Texture=FImageUtils::ImportBufferAsTexture2D(Bytes);
		if(Texture)Error.Reset();
		return Texture;
	}

	// Keep the full console selectable as one device. The grouped keycaps and
	// encoders are cosmetic, with no additional collision, tick or saved state.
	static void AddControlSurface(ATSAVVideoSwitcher* Switcher,UStaticMesh* Cube)
	{
		if (!Switcher || !Cube || Switcher->GetNetMode()==NM_DedicatedServer) return;
		UMaterialInterface* Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
		if (!Surface) return;
		UStaticMesh* Round=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		auto Layer=[&](FColor Color,float Fill=.20f,bool bRound=false)
		{
			auto* Parts=NewObject<UInstancedStaticMeshComponent>(Switcher,NAME_None,RF_Transient);
			Parts->SetupAttachment(Switcher->GetRootComponent());
			Parts->SetMobility(EComponentMobility::Movable);
			Parts->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Parts->SetCanEverAffectNavigation(false);
			Parts->SetCastShadow(false);
			Parts->SetStaticMesh(bRound && Round ? Round : Cube);
			if (auto* Material=Parts->CreateDynamicMaterialInstance(0,Surface))
			{
				Material->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Color));
				Material->SetScalarParameterValue(TEXT("Fill"),Fill);
			}
			Parts->RegisterComponent();
			return Parts;
		};
		auto* Trim=Layer(FColor(108,120,134));
		auto* Slots=Layer(FColor(9,13,19));
		auto* Keys=Layer(FColor(212,220,226),.6f);
		auto* Red=Layer(FColor(250,46,44),1.f);
		auto* Green=Layer(FColor(46,235,145),1.f);
		auto* Blue=Layer(FColor(65,177,242),.85f);
		auto* Knobs=Layer(FColor(130,145,156),.3f,true);
		auto Piece=[](UInstancedStaticMeshComponent* LayerMesh,FVector Center,FVector Size)
		{
			LayerMesh->AddInstance(FTransform(FQuat::Identity,Center,Size*.01));
		};
		for (int32 Side : {-1,1}) Piece(Trim,FVector(0,Side*47,6.1),FVector(49,1.5,1));
		// Paired banks, source legends, multiview control area and transition bar.
		for (int32 Row=0;Row<2;++Row)
		{
			const double X=Row*17.-19;
			Piece(Slots,FVector(X+5,-10,6.1),FVector(15,70,.6));
			for (int32 Key=0;Key<16;++Key)
			{
				const double Y=Key*4.25-42;
				Piece(Keys,FVector(X,Y,6.8),FVector(3.5,3.4,1.2));
				Piece(Keys,FVector(X+5,Y,6.8),FVector(3.5,3.4,1.2));
				Piece(Blue,FVector(X+9.5,Y,6.5),FVector(1.4,3.5,.4));
			}
			Piece(Green,FVector(X,26,6.8),FVector(3.5,3.5,1.2));
			Piece(Red,FVector(X+5,26,6.8),FVector(3.5,3.5,1.2));
			Piece(Trim,FVector(X+8,32,6.6),FVector(13,.4,.4));
		}
		for (int32 I=0;I<8;++I)
		{
			const double Y=I*8.5-40;
			Piece(Knobs,FVector(18,Y,7.6),FVector(4.1,4.1,3.2));
			Piece(Keys,FVector(19,Y,9.3),FVector(1.4,.5,.3));
			Piece(Blue,FVector(13.5,Y,6.2),FVector(1.5,6,.4));
		}
		Piece(Slots,FVector(-1,39,6.3),FVector(30,2,.7));
		Piece(Trim,FVector(-9,39,10.6),FVector(1.5,1.5,8.6));
		Piece(Slots,FVector(-9,39,15),FVector(3.5,11.5,3.5));
		Piece(Red,FVector(-20,39,6.8),FVector(4.5,10,1.4));
		Piece(Blue,FVector(19,35,6.5),FVector(7,17,.8));
	}

	FGuid ParseGuid(const FString& Value)
	{
		FGuid Result;
		FGuid::Parse(Value, Result);
		return Result;
	}

	FString NormalizeStreamUrl(const FString& Value)
	{
		FString Result = Value.TrimStartAndEnd();
		if (!Result.IsEmpty() && !Result.Contains(TEXT("://")))
		{
			Result = FString::Printf(TEXT("ndi://%s"), *Result);
		}
		return Result;
	}
}

ATSAVVideoSwitcher::ATSAVVideoSwitcher()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);
	ConsoleBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Switcher Console"));
	ConsoleBody->SetupAttachment(SceneRoot);
	ConsoleBody->SetMobility(EComponentMobility::Movable);
	ConsoleBody->SetRelativeScale3D(FVector(0.50f, 0.96f, 0.12f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		ConsoleBody->SetStaticMesh(CubeMesh.Object);
		static ConstructorHelpers::FObjectFinder<UMaterialInterface> Housing(
			TEXT("/TSAVLEDTools/Materials/M_TSAV_LEDCanvasFrame.M_TSAV_LEDCanvasFrame"));
		if (Housing.Succeeded()) ConsoleBody->SetMaterial(0, Housing.Object);
	}
	Buses = {
		{ TEXT("Program"), FGuid() },
		{ TEXT("Preview"), FGuid() },
		{ TEXT("Aux 1"), FGuid() },
		{ TEXT("Aux 2"), FGuid() },
	};
}

void ATSAVVideoSwitcher::BeginPlay()
{
	Super::BeginPlay();
	TSAVVideoSwitcher::Private::AddControlSurface(this,ConsoleBody->GetStaticMesh());
	NormalizeConfiguration();
	if (bAutoDiscoverSources)
	{
		DiscoverSources();
	}
}

void ATSAVVideoSwitcher::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopNDIProgram();
	UpdateRealtimeProviders(true);
	Super::EndPlay(EndPlayReason);
}

void ATSAVVideoSwitcher::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	NormalizeConfiguration();
	if (PruneUnavailableProviderInputs() > 0)
	{
		NormalizeBusSelections();
		OnInputsChanged.Broadcast();
	}
	RefreshOutputs();
}

void ATSAVVideoSwitcher::NormalizeConfiguration()
{
	if (!SwitcherId.IsValid() && !HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		SwitcherId = FGuid::NewGuid();
	}
	for (FTSAVVideoInput& Input : Inputs)
	{
		if (!Input.InputId.IsValid())
		{
			Input.InputId = FGuid::NewGuid();
		}
	}
	const FName RequiredBuses[] = { TEXT("Program"), TEXT("Preview"), TEXT("Aux 1"), TEXT("Aux 2") };
	for (const FName BusName : RequiredBuses)
	{
		if (!FindBus(BusName))
		{
			Buses.Add({ BusName, FGuid() });
		}
	}
}

// Keep display preferences independent of the switcher's routing order. Filter
// stale IDs on load or removal without discarding the remaining camera layout.
static void FilterMultiviewOrder(const TArray<FTSAVVideoInput>& Inputs,TArray<FGuid>& Order)
{
	if (Order.IsEmpty()) return;
	TSet<FGuid> Available;
	for (const auto& Input : Inputs)
		if (Input.Kind==ETSAVVideoInputKind::CameraFeed && Input.InputId.IsValid() && !Input.NotesOwnerId.IsValid())
			Available.Add(Input.InputId);
	Order.RemoveAll([&Available](FGuid Id){return Available.Remove(Id)==0;});
}

bool ATSAVVideoSwitcher::SetMultiviewOrder(const TArray<FGuid>& Order)
{
	if (Order.Num()>Inputs.Num()) return false;
	auto Valid=Order;
	FilterMultiviewOrder(Inputs,Valid);
	if (Valid.Num()!=Order.Num()) return false;
	if (MultiviewOrder==Order) return true;
	Modify();
	MultiviewOrder=MoveTemp(Valid);
	OnInputsChanged.Broadcast();
	return true;
}

void ATSAVVideoSwitcher::RegisterCameraInput(AActor* Actor)
{
	if (!bAutoDiscoverSources || !IsValid(Actor) || Actor->GetWorld()!=GetWorld()) return;
	auto* Provider = Cast<ITSAVVideoSourceProvider>(Actor);
	if (!Provider || !Provider->GetTSAVVideoSourceId().IsValid()) return;
	const FGuid ProviderId = Provider->GetTSAVVideoSourceId();
	for (auto& Input : Inputs)
	{
		if (Input.Kind!=ETSAVVideoInputKind::CameraFeed || Input.ProviderId!=ProviderId) continue;
		Input.ProviderActor = Actor;
		Input.Label = Provider->GetTSAVVideoSourceName();
		RefreshOutputsForProvider(ProviderId);
		return;
	}
	const FGuid OldProgram = GetBusInputId(TEXT("Program"));
	const FGuid OldPreview = GetBusInputId(TEXT("Preview"));
	const bool bSolo = OldProgram.IsValid() && OldPreview==OldProgram &&
		!Inputs.ContainsByPredicate([&](const auto& I){return !I.NotesOwnerId.IsValid() && I.InputId!=OldProgram;});
	FTSAVVideoInput& Input = Inputs.AddDefaulted_GetRef();
	Input.InputId = FGuid::NewGuid();
	Input.Kind = ETSAVVideoInputKind::CameraFeed;
	Input.ProviderId = ProviderId;
	Input.ProviderActor = Actor;
	Input.Label = Provider->GetTSAVVideoSourceName();
	const FGuid AddedId = Input.InputId;
	NormalizeBusSelections();
	if (auto* Preview = FindBus(TEXT("Preview")); bSolo && Preview) Preview->SelectedInputId = AddedId;
	OnInputsChanged.Broadcast();
	if (OldProgram != GetBusInputId(TEXT("Program"))) BroadcastBusChanged(TEXT("Program"));
	if (OldPreview != GetBusInputId(TEXT("Preview"))) BroadcastBusChanged(TEXT("Preview"));
}

int32 ATSAVVideoSwitcher::DiscoverSources()
{
	NormalizeConfiguration();
	int32 Added = 0;
	bool bInputsChanged = false;
	// Reconnect missing stills after the operator restores the original file.
	for(auto& Input:Inputs)
	{
		if(Input.Kind!=ETSAVVideoInputKind::StillImage || !Input.bStillUnavailable)continue;
		Input.bStillUnavailable=false;
		if(ResolveStill(Input))bInputsChanged=true;
	}
	TSet<FGuid> VisibleProviderIds;
	const bool bCanValidateProviders = GetWorld() != nullptr;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			ITSAVVideoSourceProvider* Provider = Cast<ITSAVVideoSourceProvider>(Actor);
			if (!Provider || Actor == this)
			{
				continue;
			}
			const FGuid ProviderId = Provider->GetTSAVVideoSourceId();
			if (!ProviderId.IsValid())
			{
				continue;
			}
			VisibleProviderIds.Add(ProviderId);
			FTSAVVideoInput* Existing = Inputs.FindByPredicate([&](const FTSAVVideoInput& Input)
			{
				return Input.Kind == ETSAVVideoInputKind::CameraFeed && Input.ProviderId == ProviderId;
			});
			if (Existing)
			{
				bInputsChanged |= !Existing->Label.EqualTo(Provider->GetTSAVVideoSourceName());
				Existing->ProviderActor = Actor;
				Existing->Label = Provider->GetTSAVVideoSourceName();
				continue;
			}
			FTSAVVideoInput& Input = Inputs.AddDefaulted_GetRef();
			Input.InputId = FGuid::NewGuid();
			Input.Label = Provider->GetTSAVVideoSourceName();
			Input.Kind = ETSAVVideoInputKind::CameraFeed;
			Input.ProviderId = ProviderId;
			Input.ProviderActor = Actor;
			++Added;
			bInputsChanged = true;
		}
	}

	// Camera inputs refer to live provider actors. Keeping them after an actor is
	// deleted leaves a bus pointing at an input that can never produce a texture.
	const int32 RemovedProviders = bCanValidateProviders
		? Inputs.RemoveAll([&VisibleProviderIds](const FTSAVVideoInput& Input)
		{
			return Input.Kind == ETSAVVideoInputKind::CameraFeed && !VisibleProviderIds.Contains(Input.ProviderId);
		})
		: 0;
	bInputsChanged |= RemovedProviders > 0;

	FAssetRegistryModule& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> Assets;
	AssetRegistry.Get().GetAssetsByClass(UMediaSource::StaticClass()->GetClassPathName(), Assets, true);
	for (const FAssetData& Asset : Assets)
	{
		UMediaSource* Source = Cast<UMediaSource>(Asset.GetAsset());
		// Unbound media proxies are registered assets with no playable endpoint.
		// Skip them until a profile supplies a real input.
		if (!Source || !Source->Validate() || Source->GetUrl().StartsWith(TEXT("ndi://")) ||
			Source->GetUrl().StartsWith(TEXT("spout://")) || Inputs.ContainsByPredicate([Source](const FTSAVVideoInput& Input) { return Input.MediaSource == Source; }))
		{
			continue;
		}
		FTSAVVideoInput& Input = Inputs.AddDefaulted_GetRef();
		Input.InputId = FGuid::NewGuid();
		Input.Label = FText::FromName(Asset.AssetName);
		Input.Kind = ETSAVVideoInputKind::MediaAsset;
		Input.MediaSource = Source;
		++Added;
		bInputsChanged = true;
	}

	NormalizeBusSelections();
	if (bInputsChanged)
	{
		OnInputsChanged.Broadcast();
	}
	// Refresh even when the list did not change. This makes the editor's Refresh
	// Inputs button repair wall bindings after a level reload.
	RefreshOutputs();
	return Added;
}

FGuid ATSAVVideoSwitcher::AddStreamInput(const FText& Label, const FString& StreamUrl)
{
	const FString ResolvedUrl = TSAVVideoSwitcher::Private::NormalizeStreamUrl(StreamUrl);
	if (ResolvedUrl.IsEmpty())
	{
		return FGuid();
	}
	if (ResolvedUrl.StartsWith(TEXT("ndi://")) || ResolvedUrl.StartsWith(TEXT("spout://")))
		return AddExternalInput(ResolvedUrl,Label);
	FTSAVVideoInput& Input = Inputs.AddDefaulted_GetRef();
	Input.InputId = FGuid::NewGuid();
	Input.Label = Label.IsEmpty() ? FText::FromString(ResolvedUrl) : Label;
	Input.Kind = ETSAVVideoInputKind::StreamUrl;
	Input.StreamUrl = ResolvedUrl;
	ResolveMediaSource(Input);
	const FGuid Added = Input.InputId;
	const FGuid OldProgram = GetBusInputId(TEXT("Program"));
	const FGuid OldPreview = GetBusInputId(TEXT("Preview"));
	NormalizeBusSelections();
	OnInputsChanged.Broadcast();
	if (OldProgram != GetBusInputId(TEXT("Program"))) BroadcastBusChanged(TEXT("Program"));
	if (OldPreview != GetBusInputId(TEXT("Preview"))) BroadcastBusChanged(TEXT("Preview"));
	return Added;
}

FGuid ATSAVVideoSwitcher::EnsureBackdropInput()
{
	for(auto& Input:Inputs)
		if(Input.Kind==ETSAVVideoInputKind::StillImage && Input.StillPath.IsEmpty())
			return Input.InputId;
	auto& Input=Inputs.AddDefaulted_GetRef();
	const FGuid Id=Input.InputId=FGuid::NewGuid();
	Input.Kind=ETSAVVideoInputKind::StillImage;
	Input.Label=FText::FromString(TEXT("Stage background"));
	OnInputsChanged.Broadcast();
	return Id;
}

FGuid ATSAVVideoSwitcher::AddStillInput(const FString& Path,FString& Error,FGuid NotesOwnerId)
{
	FString LocalPath=Path;
	FPaths::NormalizeFilename(LocalPath);
	auto* Texture=TSAVVideoSwitcher::Private::ReadStill(LocalPath,Error);
	if(!Texture)return FGuid();
	auto* Input=Inputs.FindByPredicate([&](const FTSAVVideoInput& I)
	{
		return I.Kind==ETSAVVideoInputKind::StillImage && I.NotesOwnerId==NotesOwnerId && FPaths::IsSamePath(I.StillPath,LocalPath);
	});
	if(!Input)
	{
		Input=&Inputs.AddDefaulted_GetRef();
		Input->InputId=FGuid::NewGuid();
		Input->Kind=ETSAVVideoInputKind::StillImage;
		Input->StillPath=LocalPath;
		Input->NotesOwnerId=NotesOwnerId;
		const auto Filename=FPaths::GetCleanFilename(LocalPath);
		Input->Label=FText::FromString(NotesOwnerId.IsValid()?TEXT("Notes / ")+Filename:Filename);
	}
	const FGuid Id=Input->InputId;
	Input->StillTexture=Texture;
	Input->bStillUnavailable=false;
	OnInputsChanged.Broadcast();
	for(const auto& Bus:Buses)
		if(Bus.SelectedInputId==Id)BroadcastBusChanged(Bus.Name);
	return Id;
}

UTexture* ATSAVVideoSwitcher::ResolveStill(FTSAVVideoInput& Input)
{
	if(Input.bStillUnavailable || Input.StillTexture)return Input.StillTexture;
	FString Error;
	Input.StillTexture=Input.StillPath.IsEmpty()?TSAVVideoSwitcher::Private::StageGraphic():
		TSAVVideoSwitcher::Private::ReadStill(Input.StillPath,Error);
	Input.bStillUnavailable=!Input.StillTexture;
	return Input.StillTexture;
}

bool ATSAVVideoSwitcher::RemoveInput(const FGuid InputId)
{
	const int32 Removed = Inputs.RemoveAll([InputId](const FTSAVVideoInput& Input) { return Input.InputId == InputId; });
	if (Removed == 0)
	{
		return false;
	}
	RuntimeStreamSources.Remove(InputId);
	NormalizeBusSelections();
	OnInputsChanged.Broadcast();
	RefreshOutputs();
	return true;
}

int32 ATSAVVideoSwitcher::RemoveProviderInputs(const FGuid ProviderId)
{
	if (!ProviderId.IsValid())
	{
		return 0;
	}
	TArray<FGuid> RemovedInputIds;
	for (const FTSAVVideoInput& Input : Inputs)
	{
		if (Input.Kind == ETSAVVideoInputKind::CameraFeed && Input.ProviderId == ProviderId)
		{
			RemovedInputIds.Add(Input.InputId);
		}
	}
	if (RemovedInputIds.IsEmpty())
	{
		return 0;
	}
	const int32 Removed = Inputs.RemoveAll([ProviderId](const FTSAVVideoInput& Input)
	{
		return Input.Kind == ETSAVVideoInputKind::CameraFeed && Input.ProviderId == ProviderId;
	});
	for (const FGuid InputId : RemovedInputIds)
	{
		RuntimeStreamSources.Remove(InputId);
	}
	NormalizeBusSelections();
	OnInputsChanged.Broadcast();
	RefreshOutputs();
	return Removed;
}

bool ATSAVVideoSwitcher::IsConfidenceBus(FName BusName)
{
	return BusName.ToString().StartsWith(TEXT("Confidence_"));
}

static FName ConfidenceBusFor(FGuid MonitorId)
{
	return FName(*(TEXT("Confidence_")+MonitorId.ToString(EGuidFormats::Digits)));
}

FName ATSAVVideoSwitcher::SetConfidenceInput(FGuid MonitorId, FGuid InputId)
{
	if (!MonitorId.IsValid() || !FindInput(InputId)) return NAME_None;
	const FName Name=ConfidenceBusFor(MonitorId);
	const bool bNew = !FindBus(Name);
	if (bNew) Buses.Add({ Name, FGuid() });
	if (SetBusInput(Name,InputId)) return Name;
	if (bNew) Buses.RemoveAll([Name](const FTSAVVideoBus& Bus){return Bus.Name==Name;});
	return NAME_None;
}

FGuid ATSAVVideoSwitcher::GetStandby(FGuid Primary) const
{
	const auto* From=FindInput(Primary);
	const auto* To=From && From->StandbyId.IsValid()?FindInput(From->StandbyId):nullptr;
	if (From==To || !To || From->NotesOwnerId.IsValid() || To->NotesOwnerId.IsValid()) return {};
	return To->InputId;
}

bool ATSAVVideoSwitcher::SetStandby(FGuid Primary,FGuid Standby)
{
	auto* From=FindInput(Primary);
	const auto* To=Standby.IsValid()?FindInput(Standby):nullptr;
	if (!From || From->NotesOwnerId.IsValid() || Primary==Standby ||
		(Standby.IsValid() && (!To || To->NotesOwnerId.IsValid()))) return false;
	From->StandbyId=Standby;
	return true;
}

bool ATSAVVideoSwitcher::CueStandby(FGuid Primary)
{
	// Avoid SetBusInput's stale-camera cleanup path during a drill. A loss
	// simulation must never delete an input or change Program.
	if (GetBusInputId(TEXT("Program"))!=Primary) return false;
	const FGuid Standby=GetStandby(Primary);
	auto* To=Standby.IsValid()?FindInput(Standby):nullptr;
	if (!To || (To->Kind==ETSAVVideoInputKind::CameraFeed && !ResolveProvider(*To))) return false;
	return SetBusInput(TEXT("Preview"),Standby);
}

bool ATSAVVideoSwitcher::SetBusInput(const FName BusName, const FGuid InputId)
{
	FTSAVVideoBus* Bus = FindBus(BusName);
	FTSAVVideoInput* Input = FindInput(InputId);
	if (!Bus || !Input || (Input->NotesOwnerId.IsValid() && BusName!=ConfidenceBusFor(Input->NotesOwnerId)))
	{
		return false;
	}
	if (Input->Kind == ETSAVVideoInputKind::CameraFeed && !ResolveProvider(*Input))
	{
		// Do not allow an old camera row to become a dead crosspoint. Removing it
		// also selects a valid Program fallback and republishes the wall output.
		RemoveInput(InputId);
		return false;
	}
	if(Input->Kind==ETSAVVideoInputKind::StillImage && !ResolveStill(*Input))return false;
	Bus->SelectedInputId = InputId;
	// Re-broadcasting an already selected input is intentional: it repairs a
	// stale material/player binding without forcing the user through another bus.
	BroadcastBusChanged(BusName);
	return true;
}

void ATSAVVideoSwitcher::Cut()
{
	FTSAVVideoBus* Program = FindBus(TEXT("Program"));
	FTSAVVideoBus* Preview = FindBus(TEXT("Preview"));
	// A cut must never clear a working Program when Preview is empty.
	if (!Program || !Preview || Program->SelectedInputId == Preview->SelectedInputId ||
		!FindInput(Preview->SelectedInputId))
	{
		return;
	}
	auto* Source=FindInput(Preview->SelectedInputId);
	if(Source->Kind==ETSAVVideoInputKind::StillImage && !ResolveStill(*Source))return;
	Swap(Program->SelectedInputId, Preview->SelectedInputId);
	BroadcastBusChanged(Program->Name);
	BroadcastBusChanged(Preview->Name);
}

void ATSAVVideoSwitcher::AutoTransition()
{
	// The routing model is transition-ready; Phase 1 performs a clean cut.
	Cut();
}

FGuid ATSAVVideoSwitcher::GetBusInputId(const FName BusName) const
{
	const FTSAVVideoBus* Bus = FindBus(BusName);
	return Bus ? Bus->SelectedInputId : FGuid();
}

FText ATSAVVideoSwitcher::GetBusInputLabel(const FName BusName) const
{
	const FTSAVVideoInput* Input = FindInput(GetBusInputId(BusName));
	if(Input && Input->bStillUnavailable)return FText::FromString(TEXT("Missing  /  ")+Input->Label.ToString());
	return Input ? Input->Label : NSLOCTEXT("TSAVVideo", "NoVideoInput", "None");
}

void ATSAVVideoSwitcher::RefreshOutputs()
{
	// The camera desk and Multiview need every saved input, even when no bus
	// is watching it. Rebind by stable ID after load/undo without discovering
	// extra sources or asking off-air cameras to start capturing.
	for (FTSAVVideoInput& Input : Inputs)
	{
		if (Input.Kind == ETSAVVideoInputKind::CameraFeed && Input.ProviderId.IsValid())
		{
			Input.ProviderActor = ResolveProvider(Input);
		}
	}
	for (const FTSAVVideoBus& Bus : Buses)
	{
		BroadcastBusChanged(Bus.Name);
	}
}

void ATSAVVideoSwitcher::RefreshOutputsForProvider(const FGuid ProviderId)
{
	if (!ProviderId.IsValid())
	{
		return;
	}
	for (const FTSAVVideoBus& Bus : Buses)
	{
		const FTSAVVideoInput* Input = FindInput(Bus.SelectedInputId);
		if (Input && Input->Kind == ETSAVVideoInputKind::CameraFeed && Input->ProviderId == ProviderId)
		{
			BroadcastBusChanged(Bus.Name);
		}
	}
}

UMediaSource* ATSAVVideoSwitcher::GetOutputMediaSource(const FName BusName)
{
	FTSAVVideoInput* Input = FindInput(GetBusInputId(BusName));
	return Input ? ResolveMediaSource(*Input) : nullptr;
}

UTexture* ATSAVVideoSwitcher::GetOutputTexture(const FName BusName)
{
	FTSAVVideoInput* Input = FindInput(GetBusInputId(BusName));
	if(Input && Input->Kind==ETSAVVideoInputKind::StillImage)return ResolveStill(*Input);
	if (Input && Input->Kind==ETSAVVideoInputKind::StreamUrl && Input->StreamUrl.StartsWith(TEXT("spout://")))
		return GetSpoutTexture(Input->InputId);
	if (!Input || Input->Kind != ETSAVVideoInputKind::CameraFeed)
	{
		return nullptr;
	}
	AActor* ProviderActor = ResolveProvider(*Input);
	ITSAVVideoSourceProvider* Provider = Cast<ITSAVVideoSourceProvider>(ProviderActor);
	return Provider ? Provider->GetTSAVVideoTexture() : nullptr;
}

void ATSAVVideoSwitcher::UpdateRealtimeProviders(bool bReleaseAll)
{
	// A single camera can be live on several buses. Take the union before
	// releasing any feed so a cut between two active shots never drops a frame.
	TArray<TWeakObjectPtr<AActor>> Next;
	TSet<FGuid> Spout;
	if (!bReleaseAll)
	{
		for (const auto& Bus : Buses)
		{
			auto* Input = FindInput(Bus.SelectedInputId);
			if (!Input) continue;
			const bool bSpout=Input->Kind==ETSAVVideoInputKind::StreamUrl && Input->StreamUrl.StartsWith(TEXT("spout://"));
			if (!bSpout && Input->Kind != ETSAVVideoInputKind::CameraFeed) continue;
			// Keep a saved monitor route for undo, but stop rendering the feed
			// when the last display leaves it for a shared bus or is deleted.
			if (IsConfidenceBus(Bus.Name))
			{
				bool bWatching = false;
				if (GetWorld()) for (TActorIterator<ATSAVMediaSurfaceActor> It(GetWorld()); It; ++It)
				{
					if (It->GetVideoSwitcher()==this && It->bUseVideoSwitcher && It->VideoBusName==Bus.Name)
					{
						bWatching = true;
						break;
					}
				}
				if (!bWatching) continue;
			}
			if (bSpout) Spout.Add(Input->InputId);
			else if (AActor* Source = ResolveProvider(*Input)) Next.AddUnique(Source);
		}
	}
	for (const auto& Source : RealtimeProviders)
		if (!Next.Contains(Source))
			if (auto* Provider = Cast<ITSAVVideoSourceProvider>(Source.Get())) Provider->SetTSAVRealtimeCapture(this,false);
	for (const auto& Source : Next)
		if (!RealtimeProviders.Contains(Source))
			if (auto* Provider = Cast<ITSAVVideoSourceProvider>(Source.Get())) Provider->SetTSAVRealtimeCapture(this,true);
	RealtimeProviders = MoveTemp(Next);
	UpdateSpoutReceivers(Spout);
}

void ATSAVVideoSwitcher::BroadcastBusChanged(const FName BusName)
{
	if (UWorld* World = GetWorld())
	{
		// Editor construction and level loading do not guarantee actor order. Make
		// sure every routed wall is listening before publishing the new crosspoint.
		for (TActorIterator<ATSAVMediaSurfaceActor> It(World); It; ++It)
		{
			It->EnsureVideoRouteBinding(this, BusName);
		}
	}
	UpdateRealtimeProviders();
	OnBusChanged.Broadcast(BusName);
}

void ATSAVVideoSwitcher::NormalizeBusSelections()
{
	FilterMultiviewOrder(Inputs,MultiviewOrder);
	// Actor discovery order can change on reload. Keep CAM 10 after CAM 9
	// in both routing panels, without disturbing the order of media and stills.
	Inputs.StableSort([](const FTSAVVideoInput& A, const FTSAVVideoInput& B)
	{
		if (A.Kind != ETSAVVideoInputKind::CameraFeed) return false;
		if (B.Kind != ETSAVVideoInputKind::CameraFeed) return true;
		return UE::ComparisonUtility::CompareNaturalOrder(A.Label.ToString(),B.Label.ToString()) < 0;
	});
	for (FTSAVVideoBus& Bus : Buses)
	{
		const auto* Input = FindInput(Bus.SelectedInputId);
		if (!Input || (Input->NotesOwnerId.IsValid() && Bus.Name!=ConfidenceBusFor(Input->NotesOwnerId)))
		{
			Bus.SelectedInputId.Invalidate();
		}
	}
	FTSAVVideoBus* Program = FindBus(TEXT("Program"));
	FTSAVVideoBus* Preview = FindBus(TEXT("Preview"));
	// Never take external media or speaker notes live just because another
	// source disappeared or a show was reopened with an intentionally empty bus.
	auto CanDefault=[](const FTSAVVideoInput& I)
	{
		return !I.NotesOwnerId.IsValid() && !(I.Kind==ETSAVVideoInputKind::StreamUrl &&
			(I.StreamUrl.StartsWith(TEXT("ndi://")) || I.StreamUrl.StartsWith(TEXT("spout://"))));
	};
	const auto* First = Inputs.FindByPredicate(CanDefault);
	if (!First) return;
	const auto* Second = Inputs.FindByPredicate([First,CanDefault](const auto& I){return &I!=First && CanDefault(I);});
	if (Program && !Program->SelectedInputId.IsValid())
		Program->SelectedInputId = Second && Preview && Preview->SelectedInputId==First->InputId ? Second->InputId : First->InputId;
	if (Preview && !Preview->SelectedInputId.IsValid() && Second)
		Preview->SelectedInputId = Program && Program->SelectedInputId==First->InputId ? Second->InputId : First->InputId;
}

int32 ATSAVVideoSwitcher::PruneUnavailableProviderInputs()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}
	TSet<FGuid> VisibleProviderIds;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		ITSAVVideoSourceProvider* Provider = Cast<ITSAVVideoSourceProvider>(Actor);
		if (!Provider || Actor == this)
		{
			continue;
		}
		const FGuid ProviderId = Provider->GetTSAVVideoSourceId();
		if (!ProviderId.IsValid())
		{
			continue;
		}
		VisibleProviderIds.Add(ProviderId);
		for (FTSAVVideoInput& Input : Inputs)
		{
			if (Input.Kind == ETSAVVideoInputKind::CameraFeed && Input.ProviderId == ProviderId)
			{
				Input.ProviderActor = Actor;
				Input.Label = Provider->GetTSAVVideoSourceName();
			}
		}
	}
	return Inputs.RemoveAll([&VisibleProviderIds](const FTSAVVideoInput& Input)
	{
		return Input.Kind == ETSAVVideoInputKind::CameraFeed && !VisibleProviderIds.Contains(Input.ProviderId);
	});
}

FTSAVVideoInput* ATSAVVideoSwitcher::FindInput(const FGuid InputId)
{
	return Inputs.FindByPredicate([InputId](const FTSAVVideoInput& Input) { return Input.InputId == InputId; });
}

const FTSAVVideoInput* ATSAVVideoSwitcher::FindInput(const FGuid InputId) const
{
	return Inputs.FindByPredicate([InputId](const FTSAVVideoInput& Input) { return Input.InputId == InputId; });
}

FTSAVVideoBus* ATSAVVideoSwitcher::FindBus(const FName BusName)
{
	return Buses.FindByPredicate([BusName](const FTSAVVideoBus& Bus) { return Bus.Name.IsEqual(BusName); });
}

const FTSAVVideoBus* ATSAVVideoSwitcher::FindBus(const FName BusName) const
{
	return Buses.FindByPredicate([BusName](const FTSAVVideoBus& Bus) { return Bus.Name.IsEqual(BusName); });
}

AActor* ATSAVVideoSwitcher::ResolveProvider(FTSAVVideoInput& Input)
{
	if (IsValid(Input.ProviderActor) && !Input.ProviderActor->IsActorBeingDestroyed())
	{
		// Staged load/undo can replace the camera behind a cached object pointer.
		const auto* Provider = Cast<ITSAVVideoSourceProvider>(Input.ProviderActor.Get());
		if (Provider && Provider->GetTSAVVideoSourceId() == Input.ProviderId) return Input.ProviderActor;
	}
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->IsActorBeingDestroyed()) continue;
			if (ITSAVVideoSourceProvider* Provider = Cast<ITSAVVideoSourceProvider>(*It))
			{
				if (Provider->GetTSAVVideoSourceId() == Input.ProviderId)
				{
					Input.ProviderActor = *It;
					return *It;
				}
			}
		}
	}
	return nullptr;
}

UMediaSource* ATSAVVideoSwitcher::ResolveMediaSource(FTSAVVideoInput& Input)
{
	if (Input.Kind == ETSAVVideoInputKind::MediaAsset)
	{
		return Input.MediaSource;
	}
	if (Input.Kind != ETSAVVideoInputKind::StreamUrl || Input.StreamUrl.IsEmpty() || Input.StreamUrl.StartsWith(TEXT("spout://")))
	{
		return nullptr;
	}
	if (TObjectPtr<UStreamMediaSource>* Existing = RuntimeStreamSources.Find(Input.InputId))
	{
		(*Existing)->StreamUrl = Input.StreamUrl;
		return *Existing;
	}
	UStreamMediaSource* Source = NewObject<UStreamMediaSource>(this);
	Source->StreamUrl = Input.StreamUrl;
	RuntimeStreamSources.Add(Input.InputId, Source);
	return Source;
}

FString ATSAVVideoSwitcher::CaptureTSAVState() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("switcherId"), SwitcherId.ToString(EGuidFormats::DigitsWithHyphens));
	Root->SetBoolField(TEXT("autoDiscover"), bAutoDiscoverSources);
	Root->SetNumberField(TEXT("tileWidth"),TileWidth);
	Root->SetNumberField(TEXT("tileRate"),TileRate);
	TArray<TSharedPtr<FJsonValue>> InputValues;
	for (const FTSAVVideoInput& Input : Inputs)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("id"), Input.InputId.ToString(EGuidFormats::DigitsWithHyphens));
		if (Input.StandbyId.IsValid() && GetStandby(Input.InputId).IsValid())
			Json->SetStringField(TEXT("standby"),Input.StandbyId.ToString(EGuidFormats::DigitsWithHyphens));
		Json->SetStringField(TEXT("label"), Input.Label.ToString());
		Json->SetNumberField(TEXT("kind"), static_cast<uint8>(Input.Kind));
		Json->SetStringField(TEXT("mediaSource"), Input.MediaSource ? Input.MediaSource->GetPathName() : FString());
		Json->SetStringField(TEXT("streamUrl"), Input.StreamUrl);
		if(Input.Kind==ETSAVVideoInputKind::StillImage)Json->SetStringField(TEXT("stillPath"),Input.StillPath);
		if(Input.NotesOwnerId.IsValid())Json->SetStringField(TEXT("notesOwner"),Input.NotesOwnerId.ToString(EGuidFormats::DigitsWithHyphens));
		Json->SetStringField(TEXT("providerId"), Input.ProviderId.ToString(EGuidFormats::DigitsWithHyphens));
		InputValues.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("inputs"), InputValues);
	if (!MultiviewOrder.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> Tiles;
		for (const FGuid Id : MultiviewOrder)
			Tiles.Add(MakeShared<FJsonValueString>(Id.ToString(EGuidFormats::DigitsWithHyphens)));
		Root->SetArrayField(TEXT("multiviewOrder"),Tiles);
	}
	TArray<TSharedPtr<FJsonValue>> BusValues;
	for (const FTSAVVideoBus& Bus : Buses)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Bus.Name.ToString());
		Json->SetStringField(TEXT("inputId"), Bus.SelectedInputId.ToString(EGuidFormats::DigitsWithHyphens));
		BusValues.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("buses"), BusValues);
	FString Result;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
	return Result;
}

bool ATSAVVideoSwitcher::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (State.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State), Root) || !Root)
	{
		return false;
	}
	SwitcherId = TSAVVideoSwitcher::Private::ParseGuid(Root->GetStringField(TEXT("switcherId")));
	bAutoDiscoverSources = Root->GetBoolField(TEXT("autoDiscover"));
	TileWidth=640;
	TileRate=15;
	Root->TryGetNumberField(TEXT("tileWidth"),TileWidth);
	Root->TryGetNumberField(TEXT("tileRate"),TileRate);
	if (TileWidth!=320 && TileWidth!=960 && TileWidth!=0) TileWidth=640;
	if (TileRate!=5 && TileRate!=10 && TileRate!=30) TileRate=15;
	Inputs.Reset();
	RuntimeStreamSources.Reset();
	SpoutReceivers.Reset();
	const TArray<TSharedPtr<FJsonValue>>* InputValues = nullptr;
	if (Root->TryGetArrayField(TEXT("inputs"), InputValues) && InputValues)
	{
		for (const TSharedPtr<FJsonValue>& Value : *InputValues)
		{
			const TSharedPtr<FJsonObject> Json = Value ? Value->AsObject() : nullptr;
			if (!Json) { continue; }
			FTSAVVideoInput& Input = Inputs.AddDefaulted_GetRef();
			Input.InputId = TSAVVideoSwitcher::Private::ParseGuid(Json->GetStringField(TEXT("id")));
			FString Standby;
			if (Json->TryGetStringField(TEXT("standby"),Standby)) FGuid::Parse(Standby,Input.StandbyId);
			Input.Label = FText::FromString(Json->GetStringField(TEXT("label")));
			Input.Kind = static_cast<ETSAVVideoInputKind>(Json->GetIntegerField(TEXT("kind")));
			if(Input.Kind==ETSAVVideoInputKind::StillImage)
			{
				Json->TryGetStringField(TEXT("stillPath"),Input.StillPath);
				FString NotesOwner;
				if(Json->TryGetStringField(TEXT("notesOwner"),NotesOwner))FGuid::Parse(NotesOwner,Input.NotesOwnerId);
				Input.bStillUnavailable=!Input.StillPath.IsEmpty() && (!TSAVVideoSwitcher::Private::IsStillPath(Input.StillPath)
					|| !IFileManager::Get().FileExists(*Input.StillPath));
			}
			const FString SourcePath = Json->GetStringField(TEXT("mediaSource"));
			Input.MediaSource = SourcePath.IsEmpty() ? nullptr : LoadObject<UMediaSource>(nullptr, *SourcePath);
			Input.StreamUrl = Input.Kind == ETSAVVideoInputKind::StreamUrl
				? TSAVVideoSwitcher::Private::NormalizeStreamUrl(Json->GetStringField(TEXT("streamUrl")))
				: Json->GetStringField(TEXT("streamUrl"));
			Input.ProviderId = TSAVVideoSwitcher::Private::ParseGuid(Json->GetStringField(TEXT("providerId")));
		}
	}
	MultiviewOrder.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Tiles=nullptr;
	if (Root->TryGetArrayField(TEXT("multiviewOrder"),Tiles) && Tiles)
	{
		for (const auto& Tile : *Tiles)
		{
			FString Text;
			FGuid Id;
			if (Tile && Tile->TryGetString(Text) && FGuid::Parse(Text,Id)) MultiviewOrder.Add(Id);
		}
	}
	Buses.Reset();
	const TArray<TSharedPtr<FJsonValue>>* BusValues = nullptr;
	if (Root->TryGetArrayField(TEXT("buses"), BusValues) && BusValues)
	{
		for (const TSharedPtr<FJsonValue>& Value : *BusValues)
		{
			const TSharedPtr<FJsonObject> Json = Value ? Value->AsObject() : nullptr;
			if (!Json) { continue; }
			FTSAVVideoBus& Bus = Buses.AddDefaulted_GetRef();
			Bus.Name = FName(*Json->GetStringField(TEXT("name")));
			Bus.SelectedInputId = TSAVVideoSwitcher::Private::ParseGuid(Json->GetStringField(TEXT("inputId")));
		}
	}
	NormalizeConfiguration();
	NormalizeBusSelections();
	RefreshOutputs();
	OnInputsChanged.Broadcast();
	return true;
}

#if !UE_BUILD_SHIPPING
bool ATSAVVideoSwitcher::ValidateMultiviewOrderOffline()
{
	if (!FApp::IsUnattended() || IsNDIProgramActive()) return false;
	TArray<FGuid> Cameras;
	for (const auto& Input : Inputs)
		if (Input.Kind==ETSAVVideoInputKind::CameraFeed && !Input.NotesOwnerId.IsValid())
			Cameras.Insert(Input.InputId,0);
	if (Cameras.Num()<2) return false;
	const auto Original=CaptureTSAVState();
	const auto Routes=Buses;
	const auto SameRoutes=[this,&Routes]{
		for (const auto& Bus : Routes)
			if (GetBusInputId(Bus.Name)!=Bus.SelectedInputId) return false;
		return Buses.Num()==Routes.Num();
	};
	const bool bSet=SetMultiviewOrder(Cameras) && MultiviewOrder==Cameras && SameRoutes() &&
		!SetMultiviewOrder({Cameras[0],Cameras[0]}) && !SetMultiviewOrder({FGuid()}) && MultiviewOrder==Cameras;
	const auto Custom=CaptureTSAVState();
	const bool bReset=SetMultiviewOrder({}) && MultiviewOrder.IsEmpty() && SameRoutes();
	const auto Legacy=CaptureTSAVState();
	const bool bRoundTrip=RestoreTSAVState(Custom) && MultiviewOrder==Cameras && SameRoutes() &&
		RestoreTSAVState(Legacy) && MultiviewOrder.IsEmpty() && SameRoutes();
	TileWidth=320;
	TileRate=5;
	const bool bPaired=!SetStandby(Cameras[0],Cameras[0]) && SetStandby(Cameras[0],Cameras[1]) && SameRoutes();
	const auto Drill=CaptureTSAVState();
	const bool bDrill=bPaired && RestoreTSAVState(Drill) && TileWidth==320 && TileRate==5 &&
		GetStandby(Cameras[0])==Cameras[1] && SetBusInput(TEXT("Program"),Cameras[0]) &&
		SetBusInput(TEXT("Preview"),Cameras[0]) && !CueStandby(Cameras[1]) && CueStandby(Cameras[0]) &&
		GetBusInputId(TEXT("Program"))==Cameras[0] && GetBusInputId(TEXT("Preview"))==Cameras[1];
	const bool bRestored=RestoreTSAVState(Original) && SameRoutes();
	if (!bSet || !bReset || !bRoundTrip || !bRestored || !bDrill) return false;
	UE_LOG(LogTemp,Display,TEXT("TSAV_STANDBY_PASS preview=1 pgm=1 saved=1 budget=1"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_MULTIVIEW_ORDER_PASS cameras=%d reset=1 routes=1 reload=1"),Cameras.Num());
	return true;
}
#endif
