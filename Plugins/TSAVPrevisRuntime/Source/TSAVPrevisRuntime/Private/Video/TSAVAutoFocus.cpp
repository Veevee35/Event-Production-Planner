// Copyright TSAV. All Rights Reserved.
#include "Video/TSAVCameraActor.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Misc/App.h"
#include "RenderingThread.h"
#include "RHIGPUReadback.h"
#include "TextureResource.h"
#include <atomic>

// A second, narrow field of view samples the rendered surface, including
// instanced furniture, perforated lecterns and performers without collision.
// Only the render thread touches the GPU readback. Commands retain their own
// shared reference so closing the desk never waits for the GPU.
struct FTSAVFocusReadback
{
	static constexpr int32 Width=64,Height=36;
	TUniquePtr<FRHIGPUTextureReadback> GPU;
	std::atomic<bool> Pending{false};
	std::atomic<float> Result{0};
	double NextCapture=0;
	uint64 LastPollFrame=0;
	bool bDiscardStale=false;

	void Submit(FRHICommandListImmediate& RHICmdList,FTextureRenderTargetResource* Resource)
	{
		FRHITexture* Texture=Resource->GetRenderTargetTexture();
		if(!Texture){Pending=false;return;}
		if(!GPU)GPU=MakeUnique<FRHIGPUTextureReadback>(TEXT("TSAVFocus"));
		RHICmdList.Transition(FRHITransitionInfo(Texture,ERHIAccess::Unknown,ERHIAccess::CopySrc));
		GPU->EnqueueCopy(RHICmdList,Texture,FResolveRect(0,0,Width,Height));
		RHICmdList.Transition(FRHITransitionInfo(Texture,ERHIAccess::CopySrc,ERHIAccess::SRVMask));
	}

	void Read()
	{
		if(!Pending || !GPU || !GPU->IsReady())return;
		int32 Pitch=0;
		auto* Data=static_cast<const float*>(GPU->Lock(Pitch));
		if(!Data){Pending=false;return;}
		// Look for a foreground surface near center, not the backdrop through
		// a narrow gap. A handful of stray pixels should not pull focus.
		TArray<float,TInlineAllocator<Width*Height>> Samples;
		for(int32 Y=0;Y<Height;++Y)
			for(int32 X=0;X<Width;++X)
			{
				const float Depth=Data[Y*Pitch+X];
				if(FMath::IsFinite(Depth) && Depth>5.f && Depth<1000000.f)Samples.Add(Depth);
			}
		GPU->Unlock();
		Samples.Sort();
		Result=Samples.Num()>=12?Samples[FMath::Clamp(Samples.Num()/10,5,96)]:0.f;
		Pending=false;
	}
};

bool ATSAVCameraActor::ResolveCenterFocus(float& DistanceCm)
{
	if(!SceneCapture || !SceneCapture->IsRegistered() || !FApp::CanEverRender() || GUsingNullRHI)return false;
	if(!FocusSensor)
	{
		FocusSensor=NewObject<USceneCaptureComponent2D>(this,NAME_None,RF_Transient);
		FocusSensor->SetupAttachment(SceneCapture);
		FocusSensor->bCaptureEveryFrame=false;
		FocusSensor->bCaptureOnMovement=false;
		FocusSensor->bRenderInMainRenderer=false;
		FocusSensor->CaptureSource=ESceneCaptureSource::SCS_SceneDepth;
		auto* RT=NewObject<UTextureRenderTarget2D>(this,NAME_None,RF_Transient);
		RT->InitCustomFormat(FTSAVFocusReadback::Width,FTSAVFocusReadback::Height,PF_R32_FLOAT,true);
		RT->UpdateResourceImmediate(true);
		FocusSensor->TextureTarget=RT;
		FocusSensor->RegisterComponent();
		FocusReadback=MakeShared<FTSAVFocusReadback,ESPMode::ThreadSafe>();
	}
	const auto Request=FocusReadback;
	const double Now=FPlatformTime::Seconds();
	// A slow GPU can take several frames to deliver a valid reading. Invalidate
	// the previous shot only after the operator actually stopped polling.
	if(GFrameCounter>Request->LastPollFrame+1 && Now-Request->NextCapture>.35)
		Request->bDiscardStale=true;
	Request->LastPollFrame=GFrameCounter;
	if(Request->Pending)
	{
		ENQUEUE_RENDER_COMMAND(TSAVReadFocus)([Request](FRHICommandListImmediate&){Request->Read();});
	}
	else if(Now>=Request->NextCapture)
	{
		if(Request->bDiscardStale)
		{
			Request->Result=0;
			Request->bDiscardStale=false;
		}
		Request->NextCapture=Now+.075;
		FocusSensor->HiddenActors=SceneCapture->HiddenActors;
		FocusSensor->HiddenComponents=SceneCapture->HiddenComponents;
		FocusSensor->ShowOnlyActors=SceneCapture->ShowOnlyActors;
		FocusSensor->ShowOnlyComponents=SceneCapture->ShowOnlyComponents;
		FocusSensor->PrimitiveRenderMode=SceneCapture->PrimitiveRenderMode;
		FocusSensor->ShowFlags=SceneCapture->ShowFlags;
		// Inspect the center 18% at long focal lengths, tighter on wide shots.
		const float HalfAngle=FMath::DegreesToRadians(SceneCapture->FOVAngle)*.5f;
		const float Span=FMath::Clamp(1.4f/SceneCapture->FOVAngle,.045f,.18f);
		FocusSensor->FOVAngle=FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(HalfAngle)*Span))*2.f;
		FocusSensor->CaptureScene();
		if(auto* Resource=FocusSensor->TextureTarget->GameThread_GetRenderTargetResource())
		{
			Request->Pending=true;
			ENQUEUE_RENDER_COMMAND(TSAVSubmitFocus)([Request,Resource](FRHICommandListImmediate& RHICmdList)
			{
				Request->Submit(RHICmdList,Resource);
			});
		}
	}
	if(Request->bDiscardStale)return false;
	const float Distance=Request->Result;
	if(!(Distance>0))return false;
	DistanceCm=Distance;
	return true;
}
