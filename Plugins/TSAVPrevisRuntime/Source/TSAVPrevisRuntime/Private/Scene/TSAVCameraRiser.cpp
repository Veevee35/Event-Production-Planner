// Copyright TSAV. All Rights Reserved.
#include "TSAVCameraRiser.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlacement.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Scene/TSAVEventBuilder.h"
#include "Video/TSAVCameraActor.h"

namespace TSAVRiser
{
	static FGuid Id(AActor* Actor)
	{
		const auto* Info=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		return Info ? Info->ObjectId : FGuid();
	}

	static bool BelongsTo(ATSAVEventScenery* Riser,AActor* Part,FVector Expected)
	{
		const auto& Links=Riser->GetSettings().CameraParts;
		if (!Links.IsEmpty()) return Links.Contains(Id(Part));
		// Older shows have no links. Only accept the original mount point in the
		// platform's coordinate system, never the nearest camera in the room.
		return Riser->GetActorTransform().TransformPosition(Expected).Equals(Part->GetActorLocation(),.1);
	}
}

FTSAVCameraRiser FTSAVCameraRiser::Find(AActor* Selected)
{
	using E=ETSAVEventPiece;
	using V=FTSAVEventVideo;
	using TSAVRiser::BelongsTo;
	auto* Piece=Cast<ATSAVEventScenery>(Selected);
	if (!IsValid(Piece)) return {};
	FTSAVCameraRiser Rig;
	const FVector Behind(-V::RiserSide,0,0);
	if (Piece->GetSettings().Kind==E::CameraRiser) Rig.Riser=Piece;
	else if (Piece->GetSettings().Kind==E::OperatorDeck)
	{
		for (TActorIterator<ATSAVEventScenery> It(Piece->GetWorld());It;++It)
			if (It->GetSettings().Kind==E::CameraRiser && BelongsTo(*It,Piece,Behind))
			{
				if (Rig.Riser) return {};
				Rig.Riser=*It;
			}
	}
	if (!Rig.Riser) return {};
	const double Height=Rig.Riser->GetSettings().Height;
	bool bDual=false;
	for (TActorIterator<ATSAVEventScenery> It(Piece->GetWorld());It;++It)
	{
		const auto& Settings=It->GetSettings();
		if (Settings.Kind==E::OperatorDeck && BelongsTo(Rig.Riser,*It,Behind))
		{
			if (Rig.Deck) return {};
			Rig.Deck=*It;
		}
		if ((Settings.Kind==E::CameraStand || Settings.Kind==E::CameraPole) && BelongsTo(Rig.Riser,*It,FVector(0,0,Height)))
		{
			if (!Rig.Equipment.IsEmpty()) return {};
			Rig.Equipment.Add(*It);
			bDual=Settings.Kind==E::CameraPole && Settings.Count==2;
		}
	}
	for (TActorIterator<ATSAVCameraActor> It(Piece->GetWorld());It;++It)
	{
		const FVector Mount(0,0,Height+V::CameraHeight);
		if (BelongsTo(Rig.Riser,*It,Mount+FVector(0,bDual ? -19. : 0.,0)) ||
			(bDual && BelongsTo(Rig.Riser,*It,Mount+FVector(0,19,0))))
			Rig.Equipment.Add(*It);
	}
	return Rig;
}

int32 FTSAVCameraRiser::StairSide() const
{
	return IsValid(Deck) ? Deck->GetSettings().Columns-1 : INDEX_NONE;
}

bool FTSAVCameraRiser::Apply(float Height,int32 Side,FString& Error) const
{
	using V=FTSAVEventVideo;
	Error.Reset();
	auto Fail=[&Error](const TCHAR* Message) { Error=Message; return false; };
	auto* Game=IsValid(Riser) ? Riser->GetWorld()->GetGameInstance() : nullptr;
	auto* History=Game ? Game->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
	if (!History || !FMath::IsFinite(Height) || Height<15.24f || Height>V::MaxRise || Side<INDEX_NONE || Side>2)
		return Fail(TEXT("Select a valid riser and height."));
	auto Settings=Riser->GetSettings();
	if (FMath::IsNearlyEqual(Height,Settings.Height) && Side==StairSide()) return true;
	TArray<AActor*> Changed={Riser};
	if (Deck) Changed.Add(Deck);
	Changed.Append(Equipment);
	for (AActor* Part:Changed)
	{
		const auto* Info=IsValid(Part) ? Part->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
		if (!Info || Info->bLocked) return Fail(TEXT("Unlock the riser, operator deck and camera equipment before editing."));
	}
	const bool bOperator=Side!=INDEX_NONE;
	if (Deck && !bOperator) Changed.Remove(Deck);
	TArray<FTransform> Before;
	TArray<FString> States;
	for (auto* Part:Changed)
	{
		Before.Add(Part->GetActorTransform());
		if (Part==Riser || Part==Deck) States.Add(CastChecked<ATSAVEventScenery>(Part)->CaptureTSAVState());
		else States.AddDefaulted(); // Only the pose changes for the camera and its support.
	}
	ATSAVEventScenery* Added=nullptr;
	auto Rollback=[&](const TCHAR* Message)
	{
		if (Added) Added->Destroy();
		for (int32 I=0;I<Changed.Num();++I)
		{
			if (!States[I].IsEmpty()) CastChecked<ATSAVEventScenery>(Changed[I])->RestoreTSAVState(States[I]);
			Changed[I]->SetActorTransform(Before[I],false,nullptr,ETeleportType::TeleportPhysics);
		}
		return Fail(Message);
	};
	const FTransform Frame=Riser->GetActorTransform();
	const FVector Travel=Frame.TransformVector(FVector(0,0,Height-Settings.Height));
	Settings.Height=Height;
	Settings.CameraParts.Reset();
	for (auto* Part:Equipment) Settings.CameraParts.Add(TSAVRiser::Id(Part));
	if (bOperator)
	{
		FTransform Pose=Frame;
		Pose.SetLocation(Frame.TransformPosition(FVector(-V::RiserSide,0,0)));
		if (!Deck)
		{
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Added=Riser->GetWorld()->SpawnActor<ATSAVEventScenery>(ATSAVEventScenery::StaticClass(),Pose,Spawn);
			auto* Info=Added ? UTSAVSceneObjectComponent::EnsureForActor(Added) : nullptr;
			if (!Info) return Rollback(TEXT("Could not create the operator deck."));
			auto Name=Riser->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString();
			Name.RemoveFromEnd(TEXT(" riser"));
			Info->DisplayName=FText::FromString(Name+TEXT(" operator deck & stairs"));
			Info->ObjectType=ETSAVObjectType::Scenic;
		}
		auto* Operator=Deck ? Deck : Added;
		auto Spec=Operator->GetSettings();
		Spec.Kind=ETSAVEventPiece::OperatorDeck;
		Spec.Height=Height;
		Spec.Width=Spec.Depth=V::RiserSide;
		Spec.Columns=Side+1;
		Operator->SetActorTransform(Pose,false,nullptr,ETeleportType::TeleportPhysics);
		if (!Operator->Configure(Spec)) return Rollback(TEXT("Could not build the operator deck and stairs."));
		Settings.CameraParts.Add(TSAVRiser::Id(Operator));
	}
	if (!Riser->Configure(Settings)) return Rollback(TEXT("Could not update the camera riser."));
	for (auto* Part:Equipment) Part->AddActorWorldOffset(Travel,false,nullptr,ETeleportType::TeleportPhysics);
	auto Group=Changed;
	if (Added) Group.Add(Added);
	FVector Shift;
	if (!TSAVPlacement::Fit(Group,Shift) || !Shift.IsNearlyZero())
		return Rollback(TEXT("The camera or stairs would cross a room surface. Try another height or stair side."));
	if (!History->CommitAppliedActorStates(Changed,States,FText::FromString(TEXT("Configure camera riser")),Before,
		Added,bOperator ? nullptr : Deck)) return Rollback(TEXT("Could not save the camera riser changes."));
	return true;
}
