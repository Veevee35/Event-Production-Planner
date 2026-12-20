// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightPanel.h"
#include "Components/LineBatchComponent.h"
#include "Engine/World.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVPlayerController.h"
#include "Lighting/TSAVBasicLights.h"
#include "Lighting/TSAVLightAim.h"
#include "Lighting/TSAVLightTools.h"
#include "TSAVDMXFixture.h"

namespace TSAVLightPanelAim
{
	static bool CanAim(AActor* Actor)
	{
		if (!UTSAVLightPanel::CanControl(Actor) || Actor->IsA<ATSAVBasicPoint>()) return false;
		const auto* Head=Cast<ATSAVDMXFixture>(Actor);
		return !Head || Head->ProjectsBeam();
	}

	static TArray<FVector> Locations(const TArray<AActor*>& Lights)
	{
		TArray<FVector> Points;
		Points.Reserve(Lights.Num());
		for(auto* Light:Lights) Points.Add(Light->GetActorLocation());
		return Points;
	}
}

TArray<AActor*> UTSAVLightPanel::AimTargets() const
{
	TArray<AActor*> Lights;
	for (const auto& Member:Members)
		if(TSAVLightPanelAim::CanAim(Member.Get())) Lights.Add(Member.Get());
	return Lights;
}

void UTSAVLightPanel::ResetAim()
{
	const bool bWasAiming=bAiming;
	bAiming=bLineArmed=bDrawingLine=false;
	AimQueue.Reset();
	AimIndex=AimedCount=0;
	if (bWasAiming && OnAimChanged) OnAimChanged(false);
}

void UTSAVLightPanel::ToggleAim(bool bMoveMount,bool bStep,bool bLine)
{
	if (bAiming && bRotate==bMoveMount) { CancelAim(); return; }
	ResetAim();
	if (!Editable()) return;
	Finish();
	RefreshGroup();
	const auto Lights=AimTargets();
	if (Lights.IsEmpty()) { Message=TEXT("Select a visible unlocked directional light.");return; }
	bAiming=true;
	bRotate=bMoveMount;
	if (bStep)
	{
		const auto Locations=TSAVLightPanelAim::Locations(Lights);
		for (const int32 Index:TSAVLightAim::StageOrder(Locations)) AimQueue.Add(Lights[Index]);
	}
	bLineArmed=bLine && !bStep;
	Message=AimHint().ToString();
	if (auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer())) PC->SetAimPanel(this);
	if (OnAimChanged) OnAimChanged(true);
}

AActor* UTSAVLightPanel::ActiveAimLight() const
{
	AActor* Actor=AimQueue.IsValidIndex(AimIndex) ? AimQueue[AimIndex].Get() : nullptr;
	return Actor && TSAVLightPanelAim::CanAim(Actor) ? Actor : nullptr;
}

FText UTSAVLightPanel::AimHint() const
{
	if (auto* Actor=ActiveAimLight())
	{
		const auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		return FText::FromString(FString::Printf(TEXT("Aim %d of %d   /   %s   /   Click a target or Esc to stop"),
			AimIndex+1,AimQueue.Num(),*Meta->DisplayName.ToString()));
	}
	if (bDrawingLine || bLineArmed)
		return FText::FromString(FString::Printf(TEXT("%s   /   %s   /   Esc cancels"),
			bCrossShoot?TEXT("Cross-shoot"):TEXT("Even spread"),bDrawingLine?TEXT("Release to aim"):TEXT("Drag a line in the room")));
	if (bRotate) return FText::FromString(TEXT("Click to rotate mounts or Shift-drag a line. Esc cancels."));
	return FText::FromString(TargetCount>1 ? TEXT("Click one target or Shift-drag a line. Esc cancels.") :
		TEXT("Click a target surface. Esc cancels."));
}

void UTSAVLightPanel::AdvanceAim(bool bPlaced)
{
	if (AimQueue.IsEmpty()) return;
	if (bPlaced) ++AimedCount;
	do { ++AimIndex; } while (AimIndex<AimQueue.Num() && !ActiveAimLight());
	if (AimIndex<AimQueue.Num()) Message=AimHint().ToString();
	else
	{
		Message=FString::Printf(TEXT("Aimed %d of %d lights."),AimedCount,AimQueue.Num());
		ResetAim();
	}
}

void UTSAVLightPanel::CancelAim()
{
	Message=AimQueue.IsEmpty()?TEXT("Aim cancelled."):FString::Printf(TEXT("Stopped. Kept %d placements."),AimedCount);
	ResetAim();
}

void UTSAVLightPanel::AimAtCursor(const FVector& Eye, const FVector& Direction, bool bShift)
{
	if (!bAiming || !Editable() || bDrawingLine) return;
	FVector Target;
	const auto Lights=AimTargets();
	if (!TSAVLightTools::TraceTarget(GetWorld(),Selected.Get(),Eye,Direction,Target,Lights))
	{
		Message=TEXT("No surface found. Click the stage, wall or floor.");
		return;
	}
	if (!AimQueue.IsEmpty())
	{
		// Each accepted placement is undoable independently. Failed picks stay on this head.
		if (auto* Head=ActiveAimLight())
		{
			if (TSAVLightTools::Aim(Head,Target,Message,bRotate)) AdvanceAim(true);
		}
		else AdvanceAim(false);
		return;
	}
	if (bShift || bLineArmed)
	{
		LineStart=LineEnd=Target;
		bDrawingLine=true;
		Message=AimHint().ToString();
		return;
	}
	TSAVLightTools::AimGroup(Lights,Target,Message,bRotate);
	ResetAim();
}

bool UTSAVLightPanel::UpdateAimLine(const FVector& Eye,const FVector& Direction,bool bRelease)
{
	if (!bAiming || !bDrawingLine || !Editable()) return false;
	const auto Lights=AimTargets();
	FVector Target;
	if (!TSAVLightTools::TraceTarget(GetWorld(),Selected.Get(),Eye,Direction,Target,Lights))
	{
		if (bRelease)
		{
			bDrawingLine=false;
			Message=TEXT("No surface at the end. Draw the line again.");
		}
		return false;
	}
	LineEnd=Target;
	if (!bRelease) return true;
	const auto Positions=TSAVLightPanelAim::Locations(Lights);
	const auto Targets=TSAVLightAim::LineTargets(Positions,LineStart,LineEnd,bCrossShoot);
	const int32 Count=TSAVLightTools::AimEach(Lights,Targets,Message,bRotate);
	ResetAim();
	return Count>0;
}

void UTSAVLightPanel::DrawAimPreview() const
{
	if (!IsDrawingLine() || !GetWorld()) return;
	auto* Lines=GetWorld()->GetLineBatcher(UWorld::ELineBatcherType::Foreground);
	if (!Lines) return;
	const auto Lights=AimTargets();
	const auto Positions=TSAVLightPanelAim::Locations(Lights);
	const auto Targets=TSAVLightAim::LineTargets(Positions,LineStart,LineEnd,bCrossShoot);
	const FLinearColor Accent(.1f,.98f,.83f);
	Lines->DrawLine(LineStart,LineEnd,Accent,SDPG_Foreground,3.f);
	for (int32 Index=0; Index<Targets.Num(); ++Index)
	{
		const FLinearColor Beam=Index%2 ? FLinearColor(.25f,.68f,1.f) : FLinearColor(1.f,.6f,.14f);
		Lines->DrawLine(Positions[Index],Targets[Index],Beam,SDPG_Foreground,1.35f);
		Lines->DrawPoint(Targets[Index],Beam,10.f,SDPG_Foreground);
	}
}
