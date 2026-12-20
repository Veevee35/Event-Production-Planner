// Copyright TSAV. All Rights Reserved.
#include "Interaction/TSAVPlacement.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Actor.h"
#include "Imports/TSAVRoomBounds.h"
#include "Interaction/TSAVSceneObjectComponent.h"

namespace TSAVPlacement
{
	FBox PhysicalBounds(const AActor* Actor,const FTransform& LocalToWorld)
	{
		FBox Result(ForceInit);
		if (!IsValid(Actor)) return Result;
		const auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (Meta && Meta->ObjectType==ETSAVObjectType::Venue) return Result;
		// Compute in the room axes before applying reciprocal scales. Transforming an
		// existing world AABB a second time would leave gaps in rotated venues.
		const auto Scale=LocalToWorld.GetScale3D();
		if (Scale.GetAbs().GetMin()<UE_SMALL_NUMBER) return Result;
		const FTransform Frame(LocalToWorld.GetRotation(),LocalToWorld.GetLocation());
		TInlineComponentArray<UMeshComponent*> Meshes(Actor);
		for (const UMeshComponent* Part:Meshes)
		{
			if (!Part->IsRegistered() || !Part->IsVisible() || Part->bHiddenInGame ||
				Part->ComponentHasTag(TEXT("TSAVCeilingChain")) || Part->GetFName()==TEXT("Laser paths")) continue;
			// Meshes only. Light attenuation, beam guides, collision proxies and framing
			// helpers do not represent equipment. Empty instance arrays have zero extent.
			const auto Shape=Part->CalcBounds(Part->GetComponentTransform().GetRelativeTransform(Frame));
			if (Shape.SphereRadius<=UE_SMALL_NUMBER || Shape.ContainsNaN()) continue;
			Result+=Shape.GetBox();
		}
		if (Result.IsValid && !Scale.Equals(FVector::OneVector,UE_SMALL_NUMBER))
		{
			FBox Local(ForceInit);
			Local+=Result.Min/Scale;
			Local+=Result.Max/Scale;
			return Local;
		}
		return Result;
	}

	bool Fit(const TArray<AActor*>& Actors,const FTransform& LocalToWorld,const FBox& LocalBounds,FVector& WorldCorrection)
	{
		WorldCorrection=FVector::ZeroVector;
		if (!LocalBounds.IsValid || !LocalToWorld.IsValid() || LocalToWorld.GetScale3D().GetAbs().GetMin()<UE_SMALL_NUMBER) return false;
		FBox Occupied(ForceInit);
		for (const auto* Actor:Actors) Occupied+=PhysicalBounds(Actor,LocalToWorld);
		if (!Occupied.IsValid) return true;
		FVector Offset=FVector::ZeroVector;
		for (int32 Axis=0;Axis<3;++Axis)
		{
			const double Min=LocalBounds.Min[Axis]-Occupied.Min[Axis];
			const double Max=LocalBounds.Max[Axis]-Occupied.Max[Axis];
			// Ignore submillimetre differences in contact plates and imported vertex data.
			const double Epsilon=.05/FMath::Abs(LocalToWorld.GetScale3D()[Axis]);
			if (Min>Max+Epsilon) return false;
			if (Min>Epsilon) Offset[Axis]=Min;
			else if (Max<-Epsilon) Offset[Axis]=Max;
		}
		WorldCorrection=LocalToWorld.TransformVector(Offset);
		return !WorldCorrection.ContainsNaN();
	}

	bool Fit(const TArray<AActor*>& Actors,FVector& WorldCorrection)
	{
		WorldCorrection=FVector::ZeroVector;
		FTransform Frame;
		FBox Bounds(ForceInit);
		for (const AActor* Actor:Actors)
			if (IsValid(Actor))
				return !TSAVRoomBounds::Get(Actor->GetWorld(),Frame,Bounds) || Fit(Actors,Frame,Bounds,WorldCorrection);
		return true;
	}
}
