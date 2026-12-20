// Copyright TSAV. All Rights Reserved.
#include "Stage/TSAVStageSupport.h"
#include "Stage/TSAVStage.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVSceneGenerator.h"
#include "Audio/TSAVAudio.h"
#include "Drape/TSAVDrape.h"
#include "Imports/TSAVModel.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "TSAVVideoSwitcher.h"
#include "TSAVLEDWall.h"
#include "Rigging/TSAVF34.h"
#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonSerializer.h"

namespace TSAVPlatform
{
	// The viewport grid, nominal pivots and the feet of modeled cabinets can
	// differ slightly. A floor item beside a low platform must stay on the floor.
	constexpr double ContactCm = 2.54;

	struct FSurface
	{
		FTransform Frame;
		FVector Center;
		double Depth;
		double Width;

		bool Contains(const FVector& P) const
		{
			const FVector Local = Frame.InverseTransformPosition(P) - Center;
			return FMath::Abs(Local.X)<=Depth*.5+.1 && FMath::Abs(Local.Y)<=Width*.5+.1 &&
				FMath::Abs(Local.Z*Frame.GetScale3D().Z)<=ContactCm;
		}
	};

	struct FPlatform
	{
		TArray<FSurface> Faces;
		double Top = 0;

		bool Get(AActor* Base, const FString* Old=nullptr)
		{
			if (!IsValid(Base)) return false;
			const FTransform T=Base->GetActorTransform();
			if (T.GetScale3D().GetAbs().GetMin()<.0001) return false;
			if (const auto* Deck=Cast<ATSAVStage>(Base))
			{
				auto D=Deck->GetSpec();
				if (Old && !FJsonObjectConverter::JsonObjectStringToUStruct(*Old,&D)) return false;
				Top=D.Height;
				Faces.Add({T,FVector(0,0,Top),D.Depth,D.Width});
			}
			else if (const auto* Legacy=Cast<ATSAVSceneGenerator>(Base))
			{
				auto D=Legacy->Settings;
				if (Old && !FJsonObjectConverter::JsonObjectStringToUStruct(*Old,&D)) return false;
				if (D.Kind!=ETSAVScenicKind::Stage) return false;
				Top=D.Height;
				Faces.Add({T,FVector(0,0,Top),D.Width,D.Depth});
			}
			else if (const auto* Import=Cast<ATSAVModel>(Base))
			{
				FTSAVModelSpec Previous;
				if (Old && !FJsonObjectConverter::JsonObjectStringToUStruct(*Old,&Previous)) return false;
				const auto& Spec=Old ? Previous : Import->GetSpec();
				if (!Spec.bStage) return false;
				const FVector Size=Spec.SizeCm();
				Top=Size.Z;
				Faces.Add({T,FVector(0,0,Top),Size.X,Size.Y});
			}
			else if (const auto* Desk=Cast<ATSAVEventScenery>(Base))
			{
				if (Desk->GetSettings().Kind!=ETSAVEventPiece::ControlDesk) return false;
				auto D=Desk->GetFOHSpec();
				if (Old)
				{
					TSharedPtr<FJsonObject> State;
					const TSharedPtr<FJsonObject>* Riser=nullptr;
					if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Old),State) || !State ||
						!State->TryGetObjectField(TEXT("riser"),Riser) ||
						!FJsonObjectConverter::JsonObjectToUStruct(Riser->ToSharedRef(),&D)) return false;
				}
				// Retain the old worktop span when the count and riser height
				// change together. Only the deck below it takes the new footprint.
				const double WorktopWidth=D.TableSpan();
				Top=D.Top();
				// When enabling a riser, use its new footprint at floor height.
				if (!D.bEnabled && Desk->GetFOHSpec().bEnabled) D=Desk->GetFOHSpec();
				if (D.bEnabled)
					Faces.Add({T,FVector(FTSAVFOHStage::FrontX-D.Depth*.5,0,Top),D.Depth,D.Width});
				Faces.Add({T,FVector(0,0,Top+76.),90.,WorktopWidth});
			}
			return !Faces.IsEmpty();
		}
	};

	struct FLoad
	{
		AActor* Object;
		FBox Bounds;
		bool Touches(const FSurface& Surface) const
		{
			const FVector Pivot=Object->GetActorLocation();
			if (Surface.Contains(Pivot)) return true;
			if (Bounds.IsValid)
			{
				const FVector Mid=Bounds.GetCenter();
				if (Surface.Contains(FVector(Mid.X,Mid.Y,Bounds.Min.Z))) return true;
			}
			// Switcher insertion point is six centimeters above its base plate.
			return Object->IsA<ATSAVVideoSwitcher>() &&
				Surface.Contains(Pivot-Surface.Frame.TransformVector(FVector(0,0,6.)));
		}
	};

	static void Gather(AActor* Deck, FPlatform& Surface, const TSet<AActor*>& Ignore, TArray<FTSAVStageSupport>& Out)
	{
		if (!Deck->GetWorld()) return;
		TArray<FLoad> Candidates;
		TSet<AActor*> Seen=Ignore;
		Seen.Add(Deck);
		for (const auto& Item:Out) Seen.Add(Item.Object.Get());
		for (TActorIterator<AActor> It(Deck->GetWorld()); It; ++It)
		{
			AActor* A=*It;
			if (Seen.Contains(A) || A->GetAttachParentActor()) continue;
			const auto* Tag=A->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (!Tag || Tag->ObjectType==ETSAVObjectType::Venue) continue;
			if (const auto* PA=Cast<ATSAVAudioActor>(A); PA && PA->IsFlown()) continue;
			if (const auto* Fabric=Cast<ATSAVDrape>(A); Fabric && Fabric->GetSpec().bFlown) continue;
			if (const auto* Wall=Cast<ATSAVLEDWall>(A); Wall && (Wall->bFlown||Wall->bUseFantekTowers)) continue;
			if (const auto* Rig=Cast<ATSAVF34Rig>(A); Rig && Rig->GetSettings().Motor!=TEXT("None")) continue;
			// Only geometry contributes to the foot and the upper stacking surface.
			// Lights, frusta and selection boxes often extend across an entire room.
			FBox Bounds(ForceInit);
			TInlineComponentArray<UMeshComponent*> Parts(A);
			for (auto* Part:Parts)
				if (Part->IsRegistered() && !Part->bHiddenInGame && Part->GetBounds().SphereRadius>0 &&
					!Part->GetBounds().ContainsNaN()) Bounds+=Part->GetBounds().GetBox();
			Candidates.Add({A,Bounds});
		}

		// Append a support plane for each accepted load. This visits nested risers
		// and boxes in any spawn order. A tagged actor is added at most once.
		for (int32 I=0; I<Surface.Faces.Num(); ++I)
		{
			const FSurface Face=Surface.Faces[I];
			for (int32 N=Candidates.Num()-1; N>=0; --N)
			{
				const FLoad& Item=Candidates[N];
				if (!Item.Touches(Face)) continue;
				AActor* A=Item.Object;
				Out.Add({Deck,A,Deck->GetActorTransform(),A->GetActorTransform(),Surface.Top});
				FPlatform Nested;
				if (Nested.Get(A)) Surface.Faces.Append(Nested.Faces);
				else if (Item.Bounds.IsValid && Item.Bounds.GetSize().Z>ContactCm)
				{
					const FVector Mid=Item.Bounds.GetCenter(), Size=Item.Bounds.GetSize();
					Surface.Faces.Add({FTransform::Identity,FVector(Mid.X,Mid.Y,Item.Bounds.Max.Z),Size.X,Size.Y});
				}
				Candidates.RemoveAtSwap(N);
			}
		}
	}
}

FTransform FTSAVStageSupport::AtHeight(const FTransform& NewBase) const
{
	const FVector LocalTop(0,0,Top);
	const double Travel=NewBase.TransformPosition(LocalTop).Z-BaseBefore.TransformPosition(LocalTop).Z;
	FTransform Result=Before;
	Result.AddToTranslation(FVector(0,0,Travel));
	return Result;
}

void FTSAVStageSupport::Capture(AActor* Deck,const TSet<AActor*>& Selected,TArray<FTSAVStageSupport>& Result)
{
	TSAVPlatform::FPlatform Surface;
	if (Surface.Get(Deck)) TSAVPlatform::Gather(Deck,Surface,Selected,Result);
}

FVector FTSAVStageSupport::Resize(AActor* Deck,const FString& PreviousState,TArray<FTSAVStageSupport>& Result)
{
	TSAVPlatform::FPlatform Current,Original;
	if (!Current.Get(Deck) || !Original.Get(Deck,&PreviousState) ||
		FMath::IsNearlyEqual(Current.Top,Original.Top,.0001)) return FVector::ZeroVector;
	TSAVPlatform::Gather(Deck,Original,{},Result);
	return Deck->GetActorTransform().TransformVector(FVector(0,0,Current.Top-Original.Top));
}
