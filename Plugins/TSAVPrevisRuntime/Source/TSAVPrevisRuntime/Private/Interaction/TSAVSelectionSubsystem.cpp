// Copyright TSAV. All Rights Reserved.

#include "Interaction/TSAVSelectionSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Interaction/TSAVTransformGizmoActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectable.h"
#include "TSAVDMXFixture.h"
#include "Lighting/TSAVBasicLights.h"
#include "Components/MeshComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVSelectionSubsystem)

bool UTSAVSelectionSubsystem::SelectFromScreenPosition(
	APlayerController* PlayerController,
	const FVector2D ScreenPosition,
	const float TraceDistance,
	const bool bAddToSelection)
{
	AActor* Candidate=nullptr;
	FVector Point;
	Pick(PlayerController,ScreenPosition,Candidate,Point,TraceDistance);
	if (bAddToSelection && Candidate && Selection.Actors.Remove(Candidate) > 0)
	{
		NotifySelectionState(Candidate, false);
		OnSelectionChanged.Broadcast(GetPrimarySelection());
		return true;
	}
	// Keep the rest of a group available when grabbing an already selected item.
	if (!bAddToSelection && IsSelected(Candidate) && IsActorSelectable(Candidate) && Selection.Actors.Num()>1)
	{
		Selection.Actors.Remove(Candidate);
		Selection.Actors.Add(Candidate);
		OnSelectionChanged.Broadcast(Candidate);
		return true;
	}
	return SelectActor(Candidate, bAddToSelection);
}

bool UTSAVSelectionSubsystem::Pick(APlayerController* PlayerController,FVector2D ScreenPosition,
	AActor*& OutActor,FVector& OutPoint,float TraceDistance,bool bAllowLocked)
{
	OutActor=nullptr;
	OutPoint=FVector::ZeroVector;
	if (!PlayerController || !PlayerController->GetWorld())
	{
		return false;
	}

	FVector WorldOrigin;
	FVector WorldDirection;
	if (!PlayerController->DeprojectScreenPositionToWorld(ScreenPosition.X, ScreenPosition.Y, WorldOrigin, WorldDirection))
	{
		return false;
	}

	FHitResult Hit;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TSAVSelection), true);
	UWorld* World = PlayerController->GetWorld();
	const FVector End = WorldOrigin + WorldDirection * FMath::Max(TraceDistance, 100.0f);
	AActor* Candidate = nullptr;
	while (World->LineTraceSingleByChannel(Hit, WorldOrigin, End, ECC_Visibility, QueryParams))
	{
		Candidate = Hit.GetActor();
		if (!Candidate || (!Candidate->IsHidden() && !Candidate->IsA<ATSAVTransformGizmoActor>()))
		{
			break;
		}
		// SetActorHiddenInGame does not disable collision.
		QueryParams.AddIgnoredActor(Candidate);
		Candidate = nullptr;
	}

	// Some imported GDTF parts have no physics bodies. Pick those by their individual
	// mesh bounds, without reaching through the nearest visible surface or using beam volumes.
	const FVector Limit = Candidate ? Hit.ImpactPoint : End;
	float Nearest = 1.0f;
	for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
	{
		if (*It == Candidate || It->IsHidden() || (!bAllowLocked && !IsActorSelectable(*It)))
		{
			continue;
		}
		TInlineComponentArray<UStaticMeshComponent*> Parts(*It);
		for (const UStaticMeshComponent* Part : Parts)
		{
			if (!Part->IsRegistered() || !Part->IsVisible() || Part->bHiddenInGame || !Part->GetStaticMesh())
			{
				continue;
			}
			FVector Location, Normal;
			float Time;
			if (FMath::LineExtentBoxIntersection(Part->GetBounds().GetBox(), WorldOrigin, Limit, FVector::ZeroVector, Location, Normal, Time) && Time < Nearest)
			{
				Candidate = *It;
				Nearest = Time;
			}
		}
	}
	if (Candidate)
	{
		OutActor=Candidate->FindComponentByClass<UTSAVSceneObjectComponent>() ? Candidate : nullptr;
		OutPoint=WorldOrigin+(Limit-WorldOrigin)*Nearest;
		return true;
	}
	// Bends are allowed on the ground plane even outside a modeled venue.
	if (FMath::Abs(WorldDirection.Z) > UE_SMALL_NUMBER)
	{
		const double T=-WorldOrigin.Z/WorldDirection.Z;
		if (T>0 && T<=TraceDistance)
		{
			OutPoint=WorldOrigin+T*WorldDirection;
			return true;
		}
	}
	return false;
}

TArray<AActor*> UTSAVSelectionSubsystem::LightsInBox(APlayerController* Player, FVector2D A, FVector2D B)
{
	TArray<AActor*> Hits;
	if (!Player || !Player->GetWorld()) return Hits;
	const FVector2D Min(FMath::Min(A.X,B.X)-3.,FMath::Min(A.Y,B.Y)-3.);
	const FVector2D Max(FMath::Max(A.X,B.X)+3.,FMath::Max(A.Y,B.Y)+3.);
	auto CheckLight=[&](AActor* Light)
	{
		if (Light->IsHidden() || !IsActorSelectable(Light)) return;
		FBox Housing(ForceInit);
		TInlineComponentArray<UMeshComponent*> Components(Light);
		for (const UMeshComponent* Mesh:Components)
			if (Mesh->IsRegistered() && Mesh->IsVisible() && !Mesh->bHiddenInGame &&
				Mesh->GetBounds().SphereRadius>0 && !Mesh->GetBounds().ContainsNaN())
				Housing+=Mesh->GetBounds().GetBox();
		FVector2D Center;
		if (Player->ProjectWorldLocationToScreen(Housing.IsValid?Housing.GetCenter():Light->GetActorLocation(),Center) &&
			Center.X>=Min.X && Center.Y>=Min.Y && Center.X<=Max.X && Center.Y<=Max.Y)
			Hits.Add(Light);
	};
	for (TActorIterator<ATSAVDMXFixture> It(Player->GetWorld());It;++It) if(!It->IsShowAccessory())CheckLight(*It);
	for (TActorIterator<ATSAVBasicLight> It(Player->GetWorld());It;++It) CheckLight(*It);
	return Hits;
}

void UTSAVSelectionSubsystem::SelectLights(const TArray<AActor*>& Hits, bool bAdd, bool bToggle)
{
	TArray<AActor*> Next=(bAdd || bToggle)?GetSelectedActors():TArray<AActor*>();
	AActor* LastDirectional=nullptr;
	for (AActor* Light:Hits)
	{
		if (!IsActorSelectable(Light) || Light->IsHidden() || (!Light->IsA<ATSAVDMXFixture>() && !Light->IsA<ATSAVBasicLight>())) continue;
		const bool bExisting=Next.RemoveSingle(Light)>0;
		if (bExisting && bToggle) continue;
		Next.Add(Light);
		if (!Light->IsA<ATSAVBasicPoint>()) LastDirectional=Light;
	}
	// When a mix includes omni lights, lead with an aimable fixture.
	if (LastDirectional && Next.Last()!=LastDirectional) { Next.RemoveSingle(LastDirectional);Next.Add(LastDirectional); }
	ReplaceSelection(Next);
}

bool UTSAVSelectionSubsystem::SelectActor(AActor* Actor, const bool bAddToSelection)
{
	if (!IsActorSelectable(Actor))
	{
		if (!bAddToSelection)
		{
			ClearSelection();
		}
		return false;
	}

	if (!bAddToSelection)
	{
		for (AActor* SelectedActor : Selection.Actors)
		{
			if (SelectedActor != Actor)
			{
				NotifySelectionState(SelectedActor, false);
			}
		}
		Selection.Actors.Reset();
	}

	if (!Selection.Actors.Contains(Actor))
	{
		Selection.Actors.Add(Actor);
		NotifySelectionState(Actor, true);
	}

	OnSelectionChanged.Broadcast(GetPrimarySelection());
	return true;
}

bool UTSAVSelectionSubsystem::SelectActorFromOutliner(AActor* Actor)
{
	return Inspect(Actor,false);
}

bool UTSAVSelectionSubsystem::ActivateTab(AActor* Actor)
{
	return Inspect(Actor,true);
}

bool UTSAVSelectionSubsystem::Inspect(AActor* Actor,bool bKeepGroup)
{
	if (!IsValid(Actor) || !Actor->FindComponentByClass<UTSAVSceneObjectComponent>()) return false;
	const bool bModifier=FSlateApplication::IsInitialized() &&
		(FSlateApplication::Get().GetModifierKeys().IsShiftDown() || FSlateApplication::Get().GetModifierKeys().IsControlDown());
	const bool bAlready=IsSelected(Actor);
	TArray<AActor*> Set=(bModifier || (bKeepGroup && bAlready)) ? GetSelectedActors() : TArray<AActor*>();
	Set.Remove(Actor);
	if (!bModifier || !bAlready) Set.Add(Actor);
	ReplaceSelection(Set);
	return true;
}

void UTSAVSelectionSubsystem::ReplaceSelection(const TArray<AActor*>& Actors)
{
	TArray<TObjectPtr<AActor>> Next;
	for (auto* Actor:Actors)
		if(IsValid(Actor) && Actor->FindComponentByClass<UTSAVSceneObjectComponent>()) Next.AddUnique(Actor);
	for (AActor* Actor:Selection.Actors)
		if(!Next.Contains(Actor)) NotifySelectionState(Actor,false);
	for (AActor* Actor:Next)
		if(!Selection.Actors.Contains(Actor)) NotifySelectionState(Actor,true);
	Selection.Actors=MoveTemp(Next);
	OnSelectionChanged.Broadcast(GetPrimarySelection());
}

int32 UTSAVSelectionSubsystem::NumSelected() const
{
	int32 Count=0;
	for(AActor* Actor:Selection.Actors) if(IsValid(Actor)) ++Count;
	return Count;
}

TArray<AActor*> UTSAVSelectionSubsystem::GetSelectedActors() const
{
	TArray<AActor*> Live;
	Live.Reserve(Selection.Actors.Num());
	for(AActor* Actor:Selection.Actors) if(IsValid(Actor)) Live.Add(Actor);
	return Live;
}

void UTSAVSelectionSubsystem::PruneInvalid()
{
	if (Selection.Actors.RemoveAll([](const TObjectPtr<AActor>& Actor){return !IsValid(Actor.Get());})>0)
		OnSelectionChanged.Broadcast(GetPrimarySelection());
}

void UTSAVSelectionSubsystem::ClearSelection()
{
	if (Selection.Actors.IsEmpty())
	{
		return;
	}

	for (AActor* Actor : Selection.Actors)
	{
		NotifySelectionState(Actor, false);
	}
	Selection.Actors.Reset();
	OnSelectionChanged.Broadcast(nullptr);
}

AActor* UTSAVSelectionSubsystem::GetPrimarySelection() const
{
	for (int32 I=Selection.Actors.Num()-1;I>=0;--I)
		if(IsValid(Selection.Actors[I])) return Selection.Actors[I];
	return nullptr;
}

bool UTSAVSelectionSubsystem::IsActorSelectable(const AActor* Actor)
{
	if (!IsValid(Actor))
	{
		return false;
	}

	if (Actor->Implements<UTSAVSelectable>())
	{
		return ITSAVSelectable::Execute_CanSelect(Actor);
	}

	const UTSAVSceneObjectComponent* SceneObject = Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
	return SceneObject && !SceneObject->bLocked && SceneObject->bVisible;
}

void UTSAVSelectionSubsystem::NotifySelectionState(AActor* Actor, const bool bSelected)
{
	if (!IsValid(Actor))
	{
		return;
	}

	if (Actor->Implements<UTSAVSelectable>())
	{
		ITSAVSelectable::Execute_OnSelectionChanged(Actor, bSelected);
		return;
	}

	if (UTSAVSceneObjectComponent* SceneObject = Actor->FindComponentByClass<UTSAVSceneObjectComponent>())
	{
		SceneObject->SetSelected(bSelected);
	}
}
