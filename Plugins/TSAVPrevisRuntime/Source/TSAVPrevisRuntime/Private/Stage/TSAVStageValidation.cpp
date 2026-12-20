// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Stage/TSAVStage.h"
#include "Scene/TSAVEventBuilder.h"
#include "Misc/ScopeExit.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Scene/TSAVScenerySurface.h"
#include "TSAVPrevisRuntime.h"
#include "UI/TSAVStageWidget.h"
#include "UnrealClient.h"

namespace TSAVStageReview
{
	static ATSAVStage* Fail(const FString& Reason)
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("TSAV_STAGE_FAIL %s"),*Reason);
		return nullptr;
	}
	static bool CheckCarriedItems(UWorld* World,ATSAVStage* Deck,UTSAVCommandSubsystem* History)
	{
		const FTransform Saved=Deck->GetActorTransform();
		const auto Original=Deck->GetSpec();
		const FTransform Initial(FRotator(0,37,0),FVector(32,-18,25),FVector(.9,1.05,1.25));
		Deck->SetActorTransform(Initial);
		TArray<AActor*> Scratch;
		ON_SCOPE_EXIT
		{
			for (auto* Item:Scratch) if (IsValid(Item)) Item->Destroy();
			Deck->SetActorTransform(Saved);
			Deck->Configure(Original);
		};
		const double Height=Original.Height;
		auto Place=[&](FVector P)
		{
			auto* Item=World->SpawnActor<ATSAVEventScenery>(P,FRotator::ZeroRotator);
			if (!Item) return static_cast<ATSAVEventScenery*>(nullptr);
			Scratch.Add(Item);
			auto* Tag=UTSAVSceneObjectComponent::EnsureForActor(Item);
			FTSAVEventPieceSettings Piece;
			Piece.Kind=ETSAVEventPiece::Lectern;
			return Tag && Item->Configure(Piece) ? Item : nullptr;
		};
		const FVector At=Initial.TransformPosition(FVector(0,100,Height));
		auto* Riser=World->SpawnActor<ATSAVStage>(At,FRotator(0,37,0));
		if (!Riser) return false;
		Scratch.Add(Riser);
		auto Small=Original;
		Small.StairCount=0;
		Small.Depth=Small.Width=121.92f;
		Small.Height=40;
		if (!Riser->Configure(Small)) return false;
		auto* Load=Place(At+FVector(0,0,40));
		auto* Adjacent=Place(Initial.TransformPosition(FVector(Original.Depth*.5+90,0,Height)));
		auto* Floor=Place(Initial.TransformPosition(FVector(0,-80,0)));
		auto* Overhead=Place(At+FVector(0,0,500));
		if (!Load || !Adjacent || !Floor || !Overhead) return false;
		auto* Lock=Load->FindComponentByClass<UTSAVSceneObjectComponent>();
		Lock->bLocked=true;
		const FVector Outside=Adjacent->GetActorLocation(), Ground=Floor->GetActorLocation(), Above=Overhead->GetActorLocation();
		auto Expected=[&](double Z)
		{
			return Riser->GetActorLocation().Equals(At+FVector(0,0,Z),.05) &&
				Load->GetActorLocation().Equals(At+FVector(0,0,40+Z),.05) && Lock->bLocked &&
				Load->GetActorScale3D().Equals(FVector::OneVector,.001) &&
				Adjacent->GetActorLocation().Equals(Outside,.01) && Floor->GetActorLocation().Equals(Ground,.01) &&
				Overhead->GetActorLocation().Equals(Above,.01);
		};
		const FString Before=Deck->CaptureTSAVState();
		const FText Label=FText::FromString(TEXT("Check deck lift"));
		auto Taller=Original;
		Taller.Height+=20;
		if (!Deck->Configure(Taller) || !History->CommitAppliedActorState(Deck,Before,Label) || !Expected(25) ||
			!History->Undo() || !Expected(0) || !History->Redo() || !Expected(25) || !History->Undo() || !Expected(0)) return false;
		auto Moved=Initial;
		Moved.AddToTranslation(FVector(0,0,15));
		History->BeginTransformTransaction(Deck);
		History->UpdateTransformTransaction(Deck,Moved);
		if (!Expected(15)) return false;
		Moved.SetScale3D(FVector(.9,1.05,1.5));
		History->UpdateTransformTransaction(Deck,Moved);
		if (!Expected(35)) return false;
		History->CancelTransformTransaction();
		if (!Expected(0) || !History->SetActorTransform(Deck,Moved,Label) || !Expected(35) || !History->Undo() ||
			!Expected(0) || !History->SetSelectionTransform(Deck,Moved,Label) || !Expected(35) ||
			!History->Undo() || !Expected(0)) return false;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STAGE_CARRY_PASS rotated=1 scaled=1 nested=1 locked=1 isolated=3 dragCancel=1 undoRedo=1"));
		return true;
	}

	static ATSAVStage* Check(UWorld* World)
	{
		FTSAVStagePlan Plan;
		FTSAVStageSpec Spec;
		FString Reason;
		if (!Plan.Build(Spec,Reason) || Plan.Decks.Num()!=16 || Plan.Legs!=96 || Plan.Stairs.Num()!=2 ||
			Plan.CustomDecks!=0 || FMath::Abs(Plan.SkirtCm-(Spec.Width+2*Spec.Depth))>.02f || Plan.Skirts.Num()!=3 ||
			Plan.Items.Num()!=5 || Plan.Items[0].Qty!=16 || Plan.Items[1].Qty!=96 || Plan.Items.Last().Qty!=2)
			return Fail(TEXT("Default bill of materials ")+Reason);
		for (int32 I=0;I<FTSAVStagePlan::DeckTypes;++I)
		{
			const FVector2D Size=FTSAVStagePlan::DeckSize(I)*FTSAVStagePlan::Foot;
			for (bool bRotate:{false,true})
			{
				Spec.Deck=I;
				Spec.StairCount=0;
				Spec.bRotate=bRotate;
				Spec.Width=bRotate?Size.Y:Size.X;
				Spec.Depth=bRotate?Size.X:Size.Y;
				if (!Plan.Build(Spec,Reason) || Plan.Decks.Num()!=1 || Plan.Legs!=(I==0?6:4) || Plan.CustomDecks)
					return Fail(TEXT("Single deck leg rule ")+Reason);
			}
		}
		Spec=FTSAVStageSpec{};
		Spec.Width=800;
		Spec.Depth=451;
		Spec.StairCount=4;
		Spec.EdgeB=3;
		Spec.bBack=true;
		Spec.Steps=5;
		if (!Plan.Build(Spec,Reason) || !Plan.CustomDecks || Plan.Legs==0 || FTSAVStagePlan::FrontReach(Spec)!=160 ||
			FTSAVStagePlan::RearReach(Spec)!=160 || FTSAVStagePlan::SideReach(Spec)!=160)
			return Fail(TEXT("Custom size with flights on all edges ")+Reason);
		if (Plan.Skirts.Num()!=4 || FMath::Abs(Plan.SkirtCm-2*(Spec.Width+Spec.Depth))>.02f)
			return Fail(TEXT("Stairs interrupted a skirt run"));
		const auto Flights=Plan.StairMeshes(Spec,FVector::ZeroVector);
		if (Flights.Treads.Num()!=Spec.StairCount*Spec.Steps) return Fail(TEXT("Stair tread count"));
		for (int32 I=0; I<Plan.Stairs.Num(); ++I)
		{
			const int32 Edge=Plan.Stairs[I].Edge;
			const auto& Skirt=Plan.Skirts[Edge];
			const bool FrontOrBack=Edge==0 || Edge==3;
			if (Skirt.Edge!=Edge || Skirt.Offset!=0 || Skirt.Length!=(FrontOrBack ? Spec.Width : Spec.Depth))
				return Fail(TEXT("Skirting must cover the whole edge behind each flight"));
			const auto& Top=Flights.Treads[I*Spec.Steps];
			const int32 Axis=FrontOrBack ? 0 : 1;
			const double Dist=FMath::Abs(Top.GetTranslation()[Axis])-(FrontOrBack ? Spec.Depth : Spec.Width)*.5;
			const double Half=Top.GetScale3D()[Axis]*50.;
			if (Dist-Half<2.45 || FMath::Abs(Dist+Half-(FTSAVStagePlan::TreadCm-.15))>.01)
				return Fail(TEXT("Skirt clearance or stair reach"));
		}
		FTSAVFOHStage FOH;
		FOH.bEnabled=true;
		FOH.StairPlacement=3;
		FTSAVStagePlan Platform;
		if (!FOH.Plan(Platform,Reason) || Platform.Stairs.Num()!=2 || Platform.Skirts.Num()!=4 ||
			FMath::Abs(Platform.SkirtCm-2*(FOH.Width+FOH.Depth))>.02f) return Fail(TEXT("FOH stair skirting"));
		FOH.bSkirt=false;
		if (!FOH.Plan(Platform,Reason) || Platform.Stairs.Num()!=2 || !Platform.Skirts.IsEmpty() || Platform.SkirtCm!=0)
			return Fail(TEXT("FOH skirt toggle"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STAGE_SKIRTS_PASS continuous=4 stairClearance=1 foh=1 toggle=1"));
		double Area=0;
		for (const auto& D:Plan.Decks) Area+=D.Width*D.Depth;
		if (FMath::Abs(Area-Spec.Width*Spec.Depth)>.15) return Fail(TEXT("Deck coverage"));

		ATSAVStage* Stage=World->SpawnActor<ATSAVStage>(FVector::ZeroVector,FRotator::ZeroRotator);
		if (!Stage || !Stage->Configure(FTSAVStageSpec{})) return Fail(TEXT("Spawn or build"));
		const auto* Meta=Stage->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Meta || !Meta->ObjectId.IsValid() || Meta->ObjectType!=ETSAVObjectType::Stage) return Fail(TEXT("Scene identity"));
		int32 Legs=0, Tops=0, Treads=0;
		TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Stage);
		for (auto* Mesh:Meshes)
		{
			if (Mesh->GetFName()==TEXT("Legs")) Legs=Mesh->GetInstanceCount();
			if (Mesh->GetFName()==TEXT("Stair treads")) Treads=Mesh->GetInstanceCount();
			if (Mesh->GetFName()==TEXT("Deck surface") && Mesh->GetCollisionEnabled()==ECollisionEnabled::QueryOnly)
				Tops=Mesh->GetInstanceCount();
		}
		if (Legs!=96 || Tops!=16 || Treads!=8) return Fail(TEXT("Geometry counts and picking"));
		const FString Before=Stage->CaptureTSAVState();
		auto* Commands=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		if (!Commands || Before.IsEmpty() || !Commands->CommitSpawnedActor(Stage,FText::FromString(TEXT("Stage"))) ||
			!Stage->Configure(Spec) || !Commands->CommitAppliedActorState(Stage,Before,FText::FromString(TEXT("Change stage"))))
			return Fail(TEXT("Edit history"));
		const FString After=Stage->CaptureTSAVState();
		if (!Commands->Undo() || Stage->CaptureTSAVState()!=Before || !Commands->Redo() || Stage->CaptureTSAVState()!=After)
			return Fail(TEXT("Undo / redo"));
		Spec.EdgeB=0;
		Spec.PercentB=0;
		FTSAVStageSpec Unsupported=Stage->GetSpec();
		Unsupported.Version=9;
		FString BadVersion;
		if (!FJsonObjectConverter::UStructToJsonObjectString(Unsupported,BadVersion)) return Fail(TEXT("Invalid test snapshot"));
		if (Stage->Configure(Spec) || Stage->RestoreTSAVState(BadVersion) || Stage->CaptureTSAVState()!=After)
			return Fail(TEXT("Overlapping stairs or unsupported JSON replaced valid stage"));
		if (!Stage->RestoreTSAVState(Before) || Stage->GetItems().Num()!=5)
			return Fail(TEXT("State restore"));
		if (!CheckCarriedItems(World,Stage,Commands)) return Fail(TEXT("Stage contents or vertical movement"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STAGE_PASS decks=%d legs=%d treads=%d rotated=6 custom=1 undo=1 redo=1"),Tops,Legs,Treads);
		return Stage;
	}

	static void Showcase(UWorld* World, ATSAVPlayerController* PC, ATSAVStage* Stage)
	{
		FTSAVStageSpec Preview;
		Preview.bLeft=false;
		Stage->Configure(Preview);
		if (auto* Key=World->SpawnActor<ADirectionalLight>(FVector(0,0,1000),FRotator(-43,19,0)))
		{
			auto* Sun=CastChecked<UDirectionalLightComponent>(Key->GetLightComponent());
			Sun->SetMobility(EComponentMobility::Movable);
			Sun->SetIntensity(75.f);
		}
		if (auto* Floor=World->SpawnActor<AStaticMeshActor>(FVector(0,0,-4),FRotator::ZeroRotator))
		{
			auto* Mesh=Floor->GetStaticMeshComponent();
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
			Mesh->SetWorldScale3D(FVector(160,160,.078));
			TSAVScenery::Tint(Mesh,FColor(104,118,132),1.2f);
		}
		PC->ViewFrom(FVector(-915,-605,465),FVector(0,0,30));
	}

	static FAutoConsoleCommand ValidateCommand(TEXT("tsav.ValidateStageAndQuit"),
		TEXT("Review stage layout, instance counts, history and persistence. Add -TSAVStageScreens for renders."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (GIsEditor || !FApp::IsUnattended()) return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frame=0,Stage=TWeakObjectPtr<ATSAVStage>()](float) mutable
			{
				if (!GEngine) return true;
				for (const auto& Context:GEngine->GetWorldContexts())
				{
					UWorld* World=Context.World();
					if (!World || !World->IsGameWorld() || !World->HasBegunPlay()) continue;
					auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
					if (!PC) continue;
					++Frame;
					if (Frame==1)
					{
						Stage=Check(World);
						if (Stage.IsValid() && FParse::Param(FCommandLine::Get(),TEXT("TSAVStageScreens")))
						{
							Showcase(World,PC,Stage.Get());
							return true;
						}
					}
					else if (Frame==35)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
							FPaths::ProjectSavedDir()/TEXT("Stage.png")),false,false);
						return true;
					}
					else if (Frame==44)
					{
						if (auto* Panel=CreateWidget<UTSAVStageWidget>(PC))
						{
							Panel->Editing=Stage;
							Panel->AddToViewport(1090);
						}
						return true;
					}
					else if (Frame==56)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
							FPaths::ProjectSavedDir()/TEXT("StageTool.png")),true,false);
						return true;
					}
					else if (Frame<68 || FScreenshotRequest::IsScreenshotRequested()) return true;
					FPlatformMisc::RequestExit(false);
					return false;
				}
				return true;
			}));
		}));
}
#endif
