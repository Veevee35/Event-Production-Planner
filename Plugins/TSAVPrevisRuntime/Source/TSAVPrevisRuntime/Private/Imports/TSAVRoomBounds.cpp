// Copyright TSAV. All Rights Reserved.
#include "Imports/TSAVRoomBounds.h"
#include "Imports/TSAVModel.h"
#include "Engine/GameInstance.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlacement.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "EngineUtils.h"

namespace TSAVRoomBounds
{
	ATSAVModel* Find(const UWorld* World, bool bIncludeUncalibrated, const AActor* Ignore)
	{
		if(!World) return nullptr;
		ATSAVModel* Fallback=nullptr;
		for(TActorIterator<ATSAVModel> It(World);It;++It)
		{
			if(*It==Ignore || It->IsActorBeingDestroyed() || It->GetSpec().bStage) continue;
			if(It->GetSpec().HasRoomBounds())return *It;
			if(bIncludeUncalibrated && !It->GetSpec().Empty() && !Fallback)Fallback=*It;
		}
		return Fallback;
	}

	static bool FrameFor(const ATSAVModel& Room,FTransform& Frame,FBox& Interior)
	{
		if (!Room.GetSpec().HasRoomBounds())return false;
		const FVector Size=Room.GetSpec().InteriorSizeCm();
		Frame=Room.GetActorTransform();
		if (Frame.ContainsNaN() || Frame.GetScale3D().GetAbs().GetMin()<KINDA_SMALL_NUMBER ||
			Size.ContainsNaN() || Size.GetMin()<=0) return false;
		Interior=FBox(FVector(-Size.X*.5,-Size.Y*.5,0),FVector(Size.X*.5,Size.Y*.5,Size.Z));
		return true;
	}

	bool Get(const UWorld* World,FTransform& LocalToWorld,FBox& LocalBounds)
	{
		const ATSAVModel* Room=Find(World);
		return Room && FrameFor(*Room,LocalToWorld,LocalBounds);
	}

	bool CeilingAt(const UWorld* World,const FVector& WorldPoint,double& OutWorldZ)
	{
		FTransform Frame;
		FBox Bounds(ForceInit);
		return Get(World,Frame,Bounds) && CeilingAt(Frame,Bounds,WorldPoint,OutWorldZ);
	}

	bool CeilingAt(const FTransform& Frame,const FBox& Bounds,const FVector& WorldPoint,double& OutWorldZ)
	{
		if(WorldPoint.ContainsNaN() || !Bounds.IsValid) return false;
		const FVector P=Frame.InverseTransformPosition(WorldPoint);
		const FVector Up=Frame.InverseTransformVector(FVector::UpVector);
		if (Up.Z<=SMALL_NUMBER) return false;
		const double Rise=(Bounds.Max.Z-P.Z)/Up.Z;
		const FVector End=P+Up*Rise;
		if (Rise<0 || End.X<Bounds.Min.X || End.X>Bounds.Max.X || End.Y<Bounds.Min.Y || End.Y>Bounds.Max.Y) return false;
		OutWorldZ=WorldPoint.Z+Rise;
		return true;
	}

	bool Commit(ATSAVModel& Room,const FTSAVModelSpec& Model,bool bNew,FString& Message)
	{
		auto* History=Room.GetGameInstance()?Room.GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>():nullptr;
		if (!History || Model.bStage || !Model.Valid()) { Message=TEXT("Check the room model and its dimensions.");return false; }
		if (Model.HasRoomBounds() && Find(Room.GetWorld(),false,&Room))
		{
			Message=TEXT("This show already has room limits. Use Build > Room surface bounds to edit or reset them first.");
			return false;
		}
		const FString State=bNew?FString():Room.CaptureTSAVState();
		if (!Room.Configure(Model)) { Message=TEXT("Could not load this venue. Check the model and scale.");return false; }
		auto* Meta=Room.FindComponentByClass<UTSAVSceneObjectComponent>();
		if (bNew) Meta->DisplayName=FText::FromString(Model.Name);
		TArray<AActor*> Moved;
		TArray<FTransform> Before;
		if(Model.HasRoomBounds())
		{
			TArray<AActor*> Objects;
			for(TActorIterator<AActor> It(Room.GetWorld()); It; ++It)
				if(*It!=&Room && It->FindComponentByClass<UTSAVSceneObjectComponent>()) Objects.Add(*It);
			if (!FitContents(Room,Objects,Moved,Before,Message))
			{
				if(!bNew) Room.RestoreTSAVState(State);
				return false;
			}
		}
		const int32 Count=Moved.Num();
		bool bOK=false;
		if (bNew)
			bOK=History->CommitRoomPlacement(&Room,Moved,Before,FText::FromString(TEXT("Place room model")));
		else
		{
			if(!Count && Room.CaptureTSAVState()==State) {Message=TEXT("Room surfaces unchanged."); return true;}
			TArray<FString> States;
			States.SetNum(Count);
			States.Add(State);
			Moved.Add(&Room);
			Before.Add(Room.GetActorTransform());
			bOK=History->CommitAppliedActorStates(Moved,States,FText::FromString(TEXT("Edit room and fit equipment")),Before);
		}
		if(!bOK)
		{
			for(int32 I=0; I<Count; ++I)Moved[I]->SetActorTransform(Before[I]);
			if(!bNew) Room.RestoreTSAVState(State);
			Message=TEXT("Could not record room changes. Original placement restored.");
			return false;
		}
		Message=Model.HasRoomBounds()?FString::Printf(TEXT("Room surfaces applied. Adjusted %d objects. Undo restores the previous layout."),Count):
			TEXT("Room model uses its outer dimensions.");
		return true;
	}

	bool FitContents(const ATSAVModel& Room,const TArray<AActor*>& Actors,
		TArray<AActor*>& Moved,TArray<FTransform>& Before,FString& Message)
	{
		Moved.Reset();
		Before.Reset();
		FTransform Frame;
		FBox Bounds(ForceInit);
		if (!FrameFor(Room,Frame,Bounds)){Message=TEXT("Check room dimensions and scene scale."); return false;}
		TArray<FVector> Changes;
		for (AActor* Actor:Actors)
		{
			if(!IsValid(Actor) || Actor==&Room)continue;
			const auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (!Meta || Meta->ObjectType==ETSAVObjectType::Venue)continue;
			FVector Delta;
			if(!TSAVPlacement::Fit({Actor},Frame,Bounds,Delta))
			{
				Message=FString::Printf(TEXT("Room bounds  |  %s does not fit. Reduce its size or adjust the selected room surfaces."),*Meta->DisplayName.ToString());
				return false;
			}
			if (Delta.IsNearlyZero(.001))continue;
			if (Meta->bLocked)
			{
				Message=FString::Printf(TEXT("%s is outside the selected room. Unlock it before fitting the room."),*Meta->DisplayName.ToString());
				return false;
			}
			Moved.Add(Actor);
			Before.Add(Actor->GetActorTransform());
			Changes.Add(Delta);
		}
		for(int32 Index=0; Index<Moved.Num(); ++Index)
			Moved[Index]->AddActorWorldOffset(Changes[Index],false,nullptr,ETeleportType::TeleportPhysics);
		return true;
	}
}
