// Copyright TSAV. All Rights Reserved.

#include "TSAVVideoSwitcher.h"
#include "TSAVOutputPolicy.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "MediaCapture.h"
#include "MediaPlayer.h"
#include "MediaSource.h"
#include "MediaTexture.h"
#include "Misc/App.h"
#include "NDIMediaOutput.h"
#if __has_include("NDIMediaSubsystem.h")
#include "NDIMediaSubsystem.h"
#endif
#include "TSAVMediaSurfaceActor.h"
#include "UObject/StrongObjectPtr.h"

// The switcher panel and the sender share the same bus sample. Prefer the decoder
// already playing on a screen. If no screen uses that bus, decode it here once.
class FTSAVBusFeed
{
public:
	explicit FTSAVBusFeed(FName InBus) : Bus(InBus) {}
	~FTSAVBusFeed() { if (Player.IsValid()) Player->Close(); }

	const FName Bus;
	TWeakObjectPtr<ATSAVMediaSurfaceActor> Screen;
	TWeakObjectPtr<UMediaSource> ActiveSource;
	TStrongObjectPtr<UMediaPlayer> Player;
	TStrongObjectPtr<UMediaTexture> LocalTexture;
	double NextScan = 0.;
	bool bUsingLocal = false;
	bool bOpenFailed = false;
};

TSharedPtr<FTSAVBusFeed> ATSAVVideoSwitcher::AcquireBusFeed(FName BusName)
{
	auto& Weak = BusFeeds.FindOrAdd(BusName);
	if (auto Existing = Weak.Pin()) return Existing;
	auto Feed = MakeShared<FTSAVBusFeed>(BusName);
	Weak = Feed;
	return Feed;
}

UTexture* ATSAVVideoSwitcher::SampleBusFeed(const TSharedPtr<FTSAVBusFeed>& Feed, FString& Status)
{
	Status = TEXT("No signal");
	if (!Feed) return nullptr;

	const FName Bus = Feed->Bus;
	UTexture* Texture = GetOutputTexture(Bus);
	UMediaSource* Source = Texture ? nullptr : GetOutputMediaSource(Bus);
	UMediaPlayer* Decoder = nullptr;
	if (Source)
	{
		const double Time = FPlatformTime::Seconds();
		if (Time >= Feed->NextScan || Source != Feed->ActiveSource.Get())
		{
			Feed->NextScan = Time + .4;
			Feed->Screen.Reset();
			for (TActorIterator<ATSAVMediaSurfaceActor> It(GetWorld()); It; ++It)
			{
				if (It->bUseVideoSwitcher && It->GetVideoSwitcher() == this && It->VideoBusName == Bus && It->GetMediaPlayer())
				{
					Feed->Screen = *It;
					break;
				}
			}
		}
		if (auto* Screen = Feed->Screen.Get(); Screen && Screen->bUseVideoSwitcher &&
			Screen->GetVideoSwitcher() == this && Screen->VideoBusName == Bus)
		{
			Decoder = Screen->GetMediaPlayer();
			Texture = Screen->GetDisplayedVideoTexture();
		}
	}
	if (Source && !Decoder)
	{
		if (!Feed->Player.IsValid())
		{
			Feed->Player.Reset(NewObject<UMediaPlayer>());
			Feed->Player->PlayOnOpen = true;
			Feed->LocalTexture.Reset(NewObject<UMediaTexture>());
			Feed->LocalTexture->NewStyleOutput = true;
			Feed->LocalTexture->SetMediaPlayer(Feed->Player.Get());
			Feed->LocalTexture->UpdateResource();
		}
		if (Source != Feed->ActiveSource.Get() || !Feed->bUsingLocal)
		{
			Feed->Player->Close();
			Feed->Player->SetLooping(true);
			Feed->bOpenFailed = !Source->Validate() || !Feed->Player->OpenSource(Source);
		}
		Texture = Feed->LocalTexture.Get();
		Decoder = Feed->Player.Get();
		Feed->bUsingLocal = true;
	}
	else if (Feed->bUsingLocal)
	{
		Feed->Player->Close();
		Feed->bUsingLocal = false;
		Feed->bOpenFailed = false;
	}
	Feed->ActiveSource = Source;
	if (Texture) Status.Reset();
	else if (!Source && SpoutReceivers.Contains(GetBusInputId(Bus))) Status = GetExternalStatus(GetBusInputId(Bus));
	if (Decoder && !Decoder->IsPlaying())
	{
		if (Feed->bOpenFailed || Decoder->HasError()) Status = TEXT("Input unavailable");
		else if (Decoder->IsPreparing() || Decoder->IsConnecting()) Status = TEXT("Connecting");
		else Status = Decoder->IsPaused() ? TEXT("Paused") : TEXT("No signal");
	}
	return Texture;
}

// One stable render target keeps the sender alive across CUTs, even when the
// next input is a different type or size. Never sample the editor viewport.
class FTSAVNDIProgram
{
public:
	TSharedPtr<FTSAVBusFeed> Feed;
	TStrongObjectPtr<UNDIMediaOutput> Output;
	TStrongObjectPtr<UMediaCapture> Capture;
	TStrongObjectPtr<UTextureRenderTarget2D> Target;
	FString Signal;

	bool Prepare(ATSAVVideoSwitcher& Router, const FString& Name)
	{
		Feed = Router.AcquireBusFeed(TEXT("Program"));
		Output.Reset(NewObject<UNDIMediaOutput>(GetTransientPackage(), NAME_None, RF_Transient));
		Output->SourceName = Name;
		Output->FrameRate = FFrameRate(30, 1);
		Output->bOutputAudio = false;
		Output->OutputType = EMediaIOOutputType::Fill;
		Output->bOverrideDesiredSize = true;
		Output->DesiredSize = FIntPoint(1920, 1080);
		Output->bOverridePixelFormat = true;
		FString Reason;
		if (!Output->Validate(Reason)) return false;
		Capture.Reset(Output->CreateMediaCapture());
		if (!Capture.IsValid()) return false;
		Target.Reset(NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient));
		Target->RenderTargetFormat = RTF_RGBA8;
		Target->ClearColor = FLinearColor::Black;
		Target->InitAutoFormat(Output->DesiredSize.X, Output->DesiredSize.Y);
		Target->UpdateResourceImmediate(true);
		return Draw(Router);
	}

	bool Draw(ATSAVVideoSwitcher& Router)
	{
		UTexture* Texture = Router.SampleBusFeed(Feed, Signal);
		// Silence an unavailable source instead of freezing the previous shot.
		if (!Texture || !Texture->GetResource() || (!Signal.IsEmpty() && Signal != TEXT("Paused")) ||
			Texture->GetSurfaceWidth() <= 0 || Texture->GetSurfaceHeight() <= 0)
		{
			if (Signal.IsEmpty()) Signal = TEXT("No signal");
			UKismetRenderingLibrary::ClearRenderTarget2D(&Router, Target.Get(), FLinearColor::Black);
			return true;
		}

		UCanvas* Canvas = nullptr;
		FVector2D Size;
		FDrawToRenderTargetContext Context;
		UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(&Router, Target.Get(), Canvas, Size, Context);
		if (!Canvas) return false;
		const FVector2D SourceSize(Texture->GetSurfaceWidth(), Texture->GetSurfaceHeight());
		const FVector2D Fit = SourceSize * FMath::Min(Size.X / SourceSize.X, Size.Y / SourceSize.Y);
		if (!Fit.Equals(Size, .01))
		{
			Canvas->K2_DrawTexture(nullptr, FVector2D::ZeroVector, Size, FVector2D::ZeroVector,
				FVector2D::UnitVector, FLinearColor::Black, BLEND_Opaque);
		}
		Canvas->K2_DrawTexture(Texture, (Size - Fit) * .5, Fit, FVector2D::ZeroVector,
			FVector2D::UnitVector, FLinearColor::White, BLEND_Opaque);
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(&Router, Context);
		return true;
	}
};

void ATSAVVideoSwitcher::StartNDIProgram(const FString& Name)
{
	if (UTSAVOutputPolicy::Blocked(this,ETSAVOutput::NDI)) { NDIError=TEXT("Private rehearsal locks NDI. Review Outputs first."); return; }
	if (NDIProgram) return;
	const FString Clean = Name.TrimStartAndEnd();
	if (Clean.IsEmpty() || Clean.Len() > 64 || Clean.Contains(TEXT("\n")) || Clean.Contains(TEXT("\r")))
	{
		NDIError = TEXT("Use a sender name of 1 to 64 characters.");
		return;
	}
	if (!GetBusInputId(TEXT("Program")).IsValid() || !FApp::CanEverRender() || !GetWorld())
	{
		NDIError = TEXT("Choose a Program input before starting NDI.");
		return;
	}
	NDIProgramName = Clean;
	NDIProgram = MakeShared<FTSAVNDIProgram>();
	FMediaCaptureOptions Options;
	Options.OverrunAction = EMediaCaptureOverrunAction::Skip;
	Options.bApplyLinearToSRGBConversion = true;
	if (!NDIProgram->Prepare(*this, Clean) ||
		!NDIProgram->Capture->CaptureTextureRenderTarget2D(NDIProgram->Target.Get(), Options))
	{
		StopNDIProgram();
		NDIError = TEXT("NDI failed to start. Check the NDI runtime and sender name.");
		return;
	}
	NDIError.Reset();
	SetActorTickEnabled(true);
}

void ATSAVVideoSwitcher::StopNDIProgram()
{
	SetActorTickEnabled(!SpoutReceivers.IsEmpty());
	if (NDIProgram && NDIProgram->Capture.IsValid()) NDIProgram->Capture->StopCapture(false);
	NDIProgram.Reset();
	NDIError.Reset();
}

void ATSAVVideoSwitcher::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickSpoutReceivers();
	if (!NDIProgram) return;
	const auto State = NDIProgram->Capture->GetState();
	if ((State != EMediaCaptureState::Capturing && State != EMediaCaptureState::Preparing) ||
		!NDIProgram->Draw(*this))
	{
		StopNDIProgram();
		NDIError = TEXT("NDI stopped unexpectedly. Check the output and try again.");
	}
}

FString ATSAVVideoSwitcher::GetNDIProgramStatus() const
{
	if (!NDIProgram) return NDIError.IsEmpty() ? TEXT("Off   /   1080p30 video only") : NDIError;
	if (NDIProgram->Capture->GetState() != EMediaCaptureState::Capturing) return TEXT("Starting NDI...");
	FString Status = TEXT("Live");
#if __has_include("NDIMediaSubsystem.h")
	const auto* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr;
	if (Subsystem)
	{
		const int32 Count = Subsystem->GetNumberOfConnections(NDIProgram->Output.Get());
		Status += FString::Printf(TEXT("   /   %d receiver%s"), Count, Count == 1 ? TEXT("") : TEXT("s"));
	}
#else
	// The UE 5.8 NDI output supports sending but cannot report connected receivers.
	Status += TEXT("   /   Receiver count unavailable");
#endif
	if (!NDIProgram->Signal.IsEmpty()) Status += TEXT("   /   ") + NDIProgram->Signal;
	return Status;
}

#if !UE_BUILD_SHIPPING
bool ATSAVVideoSwitcher::ValidateNDIProgramOffline()
{
	if (!FApp::CanEverRender()) return true;
	if (!ValidateExternalInputsOffline() || !ValidateSpoutReceiverOffline()) return false;
	// Ask the installed media factory about NDI support without making a connection.
	const bool bNDIReceiver=NewObject<UMediaPlayer>()->CanPlayUrl(TEXT("ndi://localhost (TSAV QA)"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_NDI_RECEIVE_SUPPORT available=%d opened=0"),bNDIReceiver);
	if (NDIProgram) return false;
	// Run the exact Program compositing path, including both cuts, but never
	// call CaptureTextureRenderTarget2D. No network sender is advertised by QA.
	FTSAVNDIProgram Test;
	const FName Program(TEXT("Program")), Preview(TEXT("Preview"));
	const FGuid Before = GetBusInputId(Program), Cued = GetBusInputId(Preview);
	if (Before == Cued || !Test.Prepare(*this, NDIProgramName) || Test.Feed != AcquireBusFeed(Program) ||
		Test.Target->GetFormat() != Test.Output->GetRequestedPixelFormat() ||
		Test.Capture->GetState() != EMediaCaptureState::Stopped) return false;
	Cut();
	const bool bCut = GetBusInputId(Program) == Cued && Test.Draw(*this) && Test.Signal.IsEmpty();
	Cut();
	const bool bRestored = GetBusInputId(Program) == Before && Test.Draw(*this) && Test.Signal.IsEmpty();
	const bool bOk = bCut && bRestored && !IsNDIProgramActive();
	if (bOk) UE_LOG(LogTemp, Display, TEXT("TSAV_NDI_PROGRAM_OFFLINE_PASS 1920x1080p30 capture=off cuts=2"));
	return bOk;
}
#endif
