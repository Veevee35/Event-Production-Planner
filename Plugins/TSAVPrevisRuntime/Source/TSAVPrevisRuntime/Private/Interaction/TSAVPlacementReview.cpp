// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Interaction/TSAVPlacement.h"
#include "Imports/TSAVRoomBounds.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TSAVPrevisRuntime.h"

namespace TSAVPlacement
{
	bool Review(UWorld* World,FString& Error)
	{
		auto Fail=[&](const TCHAR* Detail) { Error=FString(TEXT("Room placement: "))+Detail;return false; };
		FTransform Frame;
		FBox Interior(ForceInit);
		if (!World || !TSAVRoomBounds::Get(World,Frame,Interior)) return Fail(TEXT("missing reference room"));
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		auto* Player=World->GetFirstLocalPlayerFromController();
		auto* Selection=Player?Player->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
		if (!History || !Selection) return Fail(TEXT("no history or selection"));
		const auto Previous=Selection->GetSelectedActors();
		const auto Label=FText::FromString(TEXT("Test room placement"));
		const double Side=FMath::Min(50.,Interior.GetSize().GetMin()*.1);
		auto Pose=[&](FVector P)
		{
			return FTransform(Frame.GetRotation(),Frame.TransformPosition(P),Frame.GetScale3D().GetAbs()*(Side/100.));
		};
		auto* A=History->SpawnSceneObject(World,Pose(Interior.Min-FVector(325000.,155000.,90000.)),Label);
		if (!A || !PhysicalBounds(A,Frame).Min.Equals(Interior.Min,.02)) return Fail(TEXT("spawn past floor or walls"));
		// A room well outside the scene origin, yawed and scaled on each axis.
		const FTransform Far(FRotator(0,37,0),FVector(475000.,-318000.,25050.),FVector(1.35,1.75,1.2));
		FVector Shift;
		if (!Fit({A},Far,Interior,Shift)) return Fail(TEXT("offset room fit"));
		const auto FarBox=PhysicalBounds(A,Far).ShiftBy(Far.InverseTransformVector(Shift));
		if (!Interior.ExpandBy(.02).IsInside(FarBox)) return Fail(TEXT("offset room correction"));
		const FVector StartPoint=Interior.GetCenter();
		const FTransform Start=Pose(StartPoint);
		if (!History->SetActorTransform(A,Start,Label)) return Fail(TEXT("direct transform"));
		auto* B=History->SpawnSceneObject(World,Pose(StartPoint+FVector(0,Side*2.,0)),Label);
		if (!B) return Fail(TEXT("second object"));
		Selection->ReplaceSelection({B,A});
		const auto Gap=B->GetActorLocation()-A->GetActorLocation();
		const FTransform Drag=Pose(Interior.Max+FVector(1.e5));
		History->BeginTransformTransaction(A);
		History->UpdateTransformTransaction(A,Drag);
		if (!FMath::IsNearlyEqual(PhysicalBounds(A,Frame).Max.X,Interior.Max.X,.02) ||
			!FMath::IsNearlyEqual(PhysicalBounds(B,Frame).Max.Y,Interior.Max.Y,.02) ||
			!FMath::IsNearlyEqual(PhysicalBounds(B,Frame).Max.Z,Interior.Max.Z,.02) ||
			!(B->GetActorLocation()-A->GetActorLocation()).Equals(Gap,.01)) return Fail(TEXT("group clip or offset"));
		History->CancelTransformTransaction();
		if (!A->GetActorTransform().Equals(Start,.001)) return Fail(TEXT("cancel drag"));
		if (!History->SetSelectionTransform(A,Drag,Label)) return Fail(TEXT("inspector move"));
		const FTransform Corrected=A->GetActorTransform();
		if (!History->Undo() || !A->GetActorTransform().Equals(Start,.001) ||
			!History->Redo() || !A->GetActorTransform().Equals(Corrected,.001)) return Fail(TEXT("undo or redo group"));
		FTransform Oversize=Corrected;
		Oversize.SetScale3D(FVector(Interior.GetSize().GetMax()));
		if (History->SetSelectionTransform(A,Oversize,Label) || !A->GetActorTransform().Equals(Corrected,.001))
			return Fail(TEXT("oversized resize"));
		TArray<AActor*> Copies;
		if (!History->DuplicateActors({A,B},Copies,Frame.TransformVector(FVector(4500,6000,-50000))) ||
			Copies.Num()!=2 || !(Copies[1]->GetActorLocation()-Copies[0]->GetActorLocation()).Equals(Gap,.01) ||
			!Fit(Copies,Shift) || !Shift.IsNearlyZero(.01)) return Fail(TEXT("duplicate fit"));
		Selection->ReplaceSelection(Previous);
		// Undo the duplicates, grouped move, second cube, first cube move and first cube.
		for (int32 I=0;I<5;++I) if(!History->Undo()) return Fail(TEXT("unexpected history entry count"));
		if (IsValid(A) || IsValid(B)) return Fail(TEXT("temporary objects not removed"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ROOM_PLACEMENT_PASS floor=1 walls=4 ceiling=1 group=1 offset=1 oversize=1 duplicate=1 undo=1"));
		Error.Reset();
		return true;
	}
}
#endif
