// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Rigging/TSAVCeilingChains.h"
#include "Audio/TSAVAudio.h"
#include "Drape/TSAVDrape.h"
#include "Engine/World.h"
#include "Imports/TSAVRoomBounds.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"
#include "Rigging/TSAVF34.h"
#include "TSAVLEDWall.h"
#include "TSAVPrevisRuntime.h"

bool UTSAVCeilingChains::Check(UWorld* World)
{
	auto* Service=World ? World->GetSubsystem<UTSAVCeilingChains>() : nullptr;
	FTransform Room;
	FBox Bounds(ForceInit);
	if (!Service || !TSAVRoomBounds::Get(World,Room,Bounds)) return false;
	Service->Refresh();
	const int32 Before=Service->Drops.Num();
	const FVector Center=Room.TransformPosition(Bounds.GetCenter());
	auto* Rig=World->SpawnActor<ATSAVF34Rig>(Center,FRotator(0,23,0));
	auto* Drape=World->SpawnActor<ATSAVDrape>(Center-FVector(0,0,125),FRotator::ZeroRotator);
	auto* PA=World->SpawnActor<ATSAVAudioActor>(Center,FRotator(0,91,0));
	auto* Wall=World->SpawnActor<ATSAVLEDWall>(Center,FRotator(0,127,0));
	ON_SCOPE_EXIT
	{
		if (Rig) Rig->Destroy();
		if (Drape) Drape->Destroy();
		if (PA) PA->Destroy();
		if (Wall) Wall->Destroy();
		Service->Refresh();
	};
	if (!Rig || !Drape || !PA || !Wall) return false;
	FTSAVDrapeSpec Curtain;
	Curtain.bFlown=true;
	Curtain.Width=235;
	Curtain.Height=180;
	if (!Rig->Configure(Curtain.HeaderRig,200) || !Drape->Configure(Curtain) ||
		!PA->Configure(TEXT("la-kara"),2,4,true)) return false;
	Wall->Columns=2;
	Wall->Rows=1;
	Wall->bUseFantekTowers=false;
	Wall->bFlown=true;
	Wall->RebuildPanelLayout();
	const FString Original=Rig->CaptureTSAVState();
	auto Verify=[&]()
	{
		Service->Refresh();
		if (!Service->Geometry || !Service->Geometry->IsRegistered() || Service->Geometry->GetOwner() ||
			Service->Geometry->GetCollisionEnabled()!=ECollisionEnabled::NoCollision || Service->Drops.Num()!=Before+6+PA->GetMotorCount()) return false;
		const auto* Section=Service->Geometry->GetProcMeshSection(0);
		if (!Section || Section->ProcIndexBuffer.IsEmpty()) return false;
		TArray<FVector> Eyes;
		Rig->AppendCeilingPicks(Eyes);
		Drape->AppendCeilingPicks(Eyes);
		PA->AppendCeilingPicks(Eyes);
		Wall->AppendCeilingPicks(Eyes);
		if (Eyes.Num()!=6+PA->GetMotorCount()) return false;
		for (const FVector& Eye:Eyes)
		{
			double Height=0.;
			if (!TSAVRoomBounds::CeilingAt(World,Eye,Height) || Height<=Eye.Z) return false;
			if (!Service->Drops.ContainsByPredicate([&](const auto& Drop)
				{return Drop.Eye.Equals(Eye,.001) && FMath::IsNearlyEqual(Drop.CeilingZ,Height,.001);})) return false;
			// Check the actual mesh, not just the cached chain lengths.
			if (!Section->ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& V)
				{return FMath::IsNearlyEqual(V.Position.Z,Height,.001) && FVector::DistSquaredXY(V.Position,Eye)<1.1;}))
				return false;
		}
		return Original==Rig->CaptureTSAVState();
	};
	if (PA->GetMotorCount()!=1 || !Verify()) return false;
	if (!PA->Configure(TEXT("la-kara"),2,4,true,0,{},2) || PA->GetMotorCount()!=2 || !Verify()) return false;
	Rig->AddActorWorldOffset(FVector(-45,3,48));
	Drape->SetActorRotation(FRotator(0,75,0));
	if (!Verify()) return false;
	PA->SetActorHiddenInGame(true);
	Wall->bFlown=false;
	Wall->RebuildPanelLayout();
	Curtain.bFlown=false;
	if (!Rig->Configure(FTSAVF34Settings{},200) || !Drape->Configure(Curtain)) return false;
	Service->Refresh();
	if (Service->Drops.Num()!=Before) return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CEILING_CHAINS_PASS truss=2 drape=2 led=2 pa=1,2 move=1 rotate=1 hidden=1 grounded=1"));
	return true;
}
#endif
