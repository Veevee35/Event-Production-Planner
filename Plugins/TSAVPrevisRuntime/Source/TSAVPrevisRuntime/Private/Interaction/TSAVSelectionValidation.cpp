// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Misc/App.h"
#include "TSAVPrevisRuntime.h"

namespace TSAVSelectionReview
{
	static bool Fail(const TCHAR* What)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_SELECTION_FAIL %s"),What);
		return false;
	}

	static bool Verify(UWorld* World,ATSAVPlayerController* Player)
	{
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		auto* Selection=Player->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
		if(!History || !Selection)return Fail(TEXT("Missing services"));
		auto Make=[&](float X,const TCHAR* Label)
		{
			return History->SpawnSceneObject(World,FTransform(FVector(X,0,50)),FText::FromString(Label));
		};
		AActor* Lead=Make(0,TEXT("Lead"));
		AActor* Peer=Make(100,TEXT("Peer"));
		AActor* Fixed=Make(200,TEXT("Locked"));
		if(!Lead || !Peer || !Fixed)return Fail(TEXT("Spawn"));
		const FTransform Start=Lead->GetActorTransform();
		const FTransform PeerStart=Peer->GetActorTransform();
		const FTransform FixedStart=Fixed->GetActorTransform();
		if(!Selection->SelectActor(Lead) || !Selection->SelectActor(Peer,true) || !Selection->IsSelected(Lead) ||
			Selection->GetPrimarySelection()!=Peer || Selection->NumSelected()!=2 ||
			!Selection->ActivateTab(Lead) || Selection->GetPrimarySelection()!=Lead || Selection->NumSelected()!=2)
			return Fail(TEXT("Selection and primary tab"));
		History->SetLocked(Fixed,true);
		Selection->ReplaceSelection({Fixed,Peer,Lead,Lead});
		if(Selection->NumSelected()!=3)return Fail(TEXT("Selection set must contain each actor once"));

		const FTransform Changed(FRotator(0,90,0), FVector(30,25,90), FVector(1.5,1.5,1.5));
		const auto PeerExpected=FVector(30,175,90);
		const FText Name=FText::FromString(TEXT("Test group"));
		History->BeginTransformTransaction(Lead);
		History->UpdateTransformTransaction(Lead,Changed);
		if(!Peer->GetActorLocation().Equals(PeerExpected,.001) || !Fixed->GetActorTransform().Equals(FixedStart))
			return Fail(TEXT("Live group transform"));
		History->UpdateTransformTransaction(Lead,Changed);
		History->CancelTransformTransaction();
		if(!Lead->GetActorTransform().Equals(Start) || !Peer->GetActorTransform().Equals(PeerStart))
			return Fail(TEXT("Cancel drag"));
		if(!History->SetSelectionTransform(Lead,Changed,Name) || !Peer->GetActorLocation().Equals(PeerExpected,.001) ||
			!History->Undo() || !Lead->GetActorTransform().Equals(Start) || !Peer->GetActorTransform().Equals(PeerStart) ||
			!History->Redo() || !Lead->GetActorTransform().Equals(Changed) || !Peer->GetActorLocation().Equals(PeerExpected,.001))
			return Fail(TEXT("Group transform history"));

		if(!Player->DuplicateSelected() || Selection->NumSelected()!=2)return Fail(TEXT("Group duplicate"));
		auto Copies=Selection->GetSelectedActors();
		const auto Identity=[](AActor* Actor){return Actor->FindComponentByClass<UTSAVSceneObjectComponent>()->ObjectId;};
		const FGuid A=Identity(Copies[0]),B=Identity(Copies[1]);
		auto CountCopies=[&]()
		{
			int32 N=0;
			for(TActorIterator<AActor> It(World);It;++It)
				if(auto* Tag=It->FindComponentByClass<UTSAVSceneObjectComponent>();Tag && (Tag->ObjectId==A || Tag->ObjectId==B))++N;
			return N;
		};
		if(A==B || A==Identity(Peer) || B==Identity(Lead) || CountCopies()!=2 ||
			!Copies[1]->GetActorLocation().Equals(Lead->GetActorLocation()+FVector(50,50,0),.001))
			return Fail(TEXT("Independent identities or offsets"));
		Selection->ReplaceSelection({Fixed,Copies[0],Copies[1]});
		if(!Player->DeleteSelected() || CountCopies()!=0 || !IsValid(Fixed) || Selection->NumSelected()!=1 ||
			!Selection->IsSelected(Fixed) || !History->Undo() || CountCopies()!=2 ||
			!History->Undo() || CountCopies()!=0 || !History->Redo() || CountCopies()!=2 ||
			!History->Redo() || CountCopies()!=0)
			return Fail(TEXT("Group delete, undo and redo"));
		Selection->ClearSelection();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SELECTION_PASS primary tab, locked exclusions, transforms, cancel, duplicate, delete and history"));
		return true;
	}

	static FAutoConsoleCommand Run(TEXT("tsav.ValidateSelectionAndQuit"),
		TEXT("Validate controller multiselect and reversible edit commands in an isolated scene."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if(GIsEditor || !FApp::IsUnattended())return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
			{
				if(!GEngine)return true;
				for(const auto& Context:GEngine->GetWorldContexts())
				{
					UWorld* World=Context.World();
					if(!World || !World->IsGameWorld() || !World->HasBegunPlay())continue;
					auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
					if(!PC || !PC->GetLocalPlayer())continue;
					Verify(World,PC);
					FPlatformMisc::RequestExit(false);
					return false;
				}
				return true;
			}));
		}));
}
#endif
