// Copyright TSAV. All Rights Reserved.
#include "UI/STSAVProduction.h"
#if !UE_BUILD_SHIPPING
#include "Lighting/TSAVBasicLights.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Timeline/TSAVTimeline.h"
#include "TSAVVideoSwitcher.h"
#include "EngineUtils.h"
#include "Video/TSAVCameraActor.h"
#include "Misc/App.h"

bool UTSAVMainWidget::ReviewProduction(int32 Step)
{
	if (!FApp::IsUnattended())return false;
	auto* W=GetWorld();
	auto* Policy=UTSAVOutputPolicy::Find(W);
	if(!Policy)return false;
	if(Step==10)
	{
		LightingAction(ETSAVMenuAction::FindTool);
		if(!ProductionOverlay || !ProductionOverlay->Search)return false;
		ProductionOverlay->Search->SetText(FText::FromString(TEXT("pixel map")));
		ProductionOverlay->Results(TEXT("pixel map"));
		UE_LOG(LogTemp,Display,TEXT("TSAV_FINDER_RESULTS count=%d"),ProductionOverlay->MatchCount);
		return ProductionOverlay->MatchCount>=2 && ProductionOverlay->MatchCount<20;
	}
	if(Step==11)
	{
		CloseProduction();
		LightingAction(ETSAVMenuAction::OutputReview);
		if(!ProductionOverlay)return false;
		ProductionOverlay->Lock();
		if(!Policy->All())return false;
		auto* Timeline=W->GetSubsystem<UTSAVTimeline>();
		Timeline->Arm(false,true);
		if(Timeline->Armed(false) || !Timeline->Status().Contains(TEXT("Private")))return false;
		for(TActorIterator<ATSAVVideoSwitcher> It(W);It;++It)
		{
			It->StartNDIProgram(TEXT("Offline check"));
			if(It->IsNDIProgramActive() || !It->GetNDIProgramStatus().Contains(TEXT("Private")))return false;
		}
		Policy->Permit(ETSAVOutput::Visca);
		if(Policy->All() || !Policy->Locked(ETSAVOutput::Midi) || !Policy->Locked(ETSAVOutput::NDI) ||
			Policy->Locked(ETSAVOutput::Visca))return false;
		ProductionOverlay->Lock();
		return Policy->All();
	}
	if(Step==12)
	{
		CloseProduction();
		auto* Show=ATSAVLightingShow::Find(W,true);
		auto* TestSpot=W->SpawnActor<ATSAVBasicSpot>(FVector(-240,280,420),FRotator::ZeroRotator);
		if(!Show || !TestSpot || !Show->StoreLightGroup(91,TEXT("Stage key"),{TestSpot}))return false;
		FTSAVFocusMark Example;
		Example.Id=FGuid::NewGuid();
		Example.Name=TEXT("Lectern");
		Example.Groups={91};
		Example.LastPosition=FVector(150,85,175);
		if(!Show->StoreFocusMark(Example))return false;
		const FString Snapshot=Show->CaptureTSAVState();
		if(!Show->RemoveFocusMark(Example.Id) || !Show->RestoreTSAVState(Snapshot) || Show->GetData().FocusMarks.IsEmpty())return false;
		LightingAction(ETSAVMenuAction::FocusMarks);
		if(!ProductionOverlay)return false;
		ProductionOverlay->Mark=Example;
		ProductionOverlay->Target=FVector(230,100,175);
		ProductionOverlay->Positions();
		ProductionOverlay->ReviewAim(false);
		return !ProductionOverlay->PreviewKey.IsEmpty() && TestSpot->GetActorRotation().IsNearlyZero();
	}
	if(!ProductionOverlay)return false;
	ProductionOverlay->ReviewAim(true);
	auto* Show=ATSAVLightingShow::Find(W);
	if(!Show || !Show->GetData().FocusMarks.Last().LastPosition.Equals(FVector(230,100,175),.01))return false;
	CloseProduction();
	UE_LOG(LogTemp,Display,TEXT("TSAV_PRODUCTION_TOOLS_PASS finder=1 locks=5 marks=1"));
	return !IsModalOpen();
}
#endif
