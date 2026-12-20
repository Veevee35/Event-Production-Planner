// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Rigging/TSAVF34.h"
#include "UI/TSAVF34Widget.h"
#include "UI/TSAVMeasureField.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Interaction/TSAVPlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Misc/App.h"
#include "TSAVPrevisRuntime.h"

namespace TSAVF34Review
{
	static bool Failed(const FString& Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_F34_FAIL %s"),*Detail);
		return false;
	}

	static bool Check(UWorld* World)
	{
		auto* Rig=World->SpawnActor<ATSAVF34Rig>(FVector(300,200,500),FRotator(0,90,0));
		if (!Rig) return Failed(TEXT("spawn"));
		auto* Scene=Rig->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Scene || !Scene->ObjectId.IsValid() || Scene->ObjectType!=ETSAVObjectType::Truss)
			return Failed(TEXT("identity"));
		int32 Straights=0, Curves=0, Corners=0;
		TSet<FString> Keys;
		for (const auto& P : FTSAVF34Catalog::Parts())
		{
			if (Keys.Contains(P.SKU) || P.MassKg<=0 || P.LengthCm<=0 || FTSAVF34Catalog::Find(P.SKU)!=&P)
				return Failed(P.SKU);
			Keys.Add(P.SKU);
			FTSAVF34Settings Part;
			Part.SKU=P.SKU;
			if (P.bCorner) ++Corners;
			else if (P.ArcDeg)
			{
				++Curves;
				if (!Rig->Configure(Part) || Rig->Point(0).Equals(Rig->Point(1),1)) return Failed(P.SKU);
				Part.Count=P.MaxCount();
			}
			else ++Straights;
			if (!Rig->Configure(Part) || !Rig->RestoreTSAVState(Rig->CaptureTSAVState()))
				return Failed(FString(TEXT("configure or restore "))+P.SKU);
			const FVector D=ATSAVF34Rig::SizeCm(Part,0);
			if (!P.ArcDeg && !D.Equals(FVector(29,P.LengthCm,29),.01)) return Failed(P.SKU);
			if (P.ArcDeg && !P.bCorner && (!D.Equals(FVector(P.LengthCm,P.LengthCm,29),.01)
				|| !Rig->Point(0).Equals(Rig->Point(1),.01))) return Failed(P.SKU);
			TArray<UInstancedStaticMeshComponent*> Meshes;
			Rig->GetComponents(Meshes);
			int32 N=0;
			for (auto* Mesh : Meshes) N+=Mesh->GetInstanceCount();
			if (N<12) return Failed(P.SKU);
		}
		if (Straights!=30 || Curves!=11 || Corners!=2) return Failed(TEXT("catalog coverage"));
		FTSAVF34Settings S;
		for (int32 I=1; I<=2000; ++I)
		{
			const FVector D=ATSAVF34Rig::SizeCm(S,I*25.f-5);
			if (!FMath::IsNearlyEqual(D.Y,I*25.,.001)) return Failed(TEXT("automatic span"));
		}
		if (!Rig->Configure(S,1131) || !Rig->RestoreTSAVState(Rig->CaptureTSAVState()) ||
			!FMath::IsNearlyEqual(FVector::Distance(Rig->Point(0),Rig->Point(1)),1150.,.01))
			return Failed(TEXT("stage fit persistence"));
		S.SKU=TEXT("SQ-C6 ARC45");
		S.Count=8;
		if (!Rig->Configure(S)) return Failed(TEXT("ring"));
		TArray<TSharedPtr<FJsonValue>> Devices;
		Rig->AppendPlannerDevices(Devices,TEXT("rig1"),TEXT("Review"));
		auto Ring=Devices[0]->AsObject()->GetObjectField(TEXT("rig"));
		if (!FMath::IsNearlyEqual(Ring->GetNumberField(TEXT("knownKg")),112.5,.001)
			|| !FMath::IsNearlyEqual(Ring->GetNumberField(TEXT("length")),5.71*UE_DOUBLE_PI,.001))
			return Failed(TEXT("kit mass or centerline"));
		const FString Before=Rig->CaptureTSAVState();
		S.Count=9;
		if (Rig->Configure(S) || Rig->CaptureTSAVState()!=Before) return Failed(TEXT("excess arc"));
		S.SKU=TEXT("SQ-4114");
		S.Count=2;
		S.Motor=TEXT("GIS LP500/1NL.D8+");
		S.WLLKg=500; S.BodyKg=23; S.ChainM=12; S.ChainKgPerM=.69f; S.ExtraKg=3;
		if (!Rig->Configure(S) || !Rig->RestoreTSAVState(Rig->CaptureTSAVState())) return Failed(TEXT("hoist"));
		Devices.Reset();
		Rig->AppendPlannerDevices(Devices,TEXT("rig1"),TEXT("Review"));
		if (Devices.Num()!=5) return Failed(TEXT("component rows"));
		auto Info=Devices[0]->AsObject()->GetObjectField(TEXT("rig"));
		auto& Points=Info->GetArrayField(TEXT("picks"));
		// Read the active test user's setting. Run with -TSAVMetric or -TSAVFeet
		// to exercise either system without changing a persisted preference.
		using namespace TSAVMeasure;
		const bool Imperial=TSAVUnits::Feet();
		const FString Label=FTSAVF34Catalog::Find(S.SKU)->Label();
		const FString Summary=FTSAVF34Catalog::Summary(S,0);
		const FString Kit=Devices[2]->AsObject()->GetStringField(TEXT("model"));
		if (!Label.Contains(Imperial?TEXT("9.843 ft"):TEXT("3.000 m")) ||
			!Summary.Contains(Imperial?TEXT("19.685 ft run"):TEXT("6.000 m run")) ||
			!Summary.Contains(TSAVUnits::Weight(101.88,2)) ||
			!Kit.Contains(Imperial?TEXT("39.37 ft chain"):TEXT("12.00 m chain")) ||
			Devices[2]->AsObject()->GetStringField(TEXT("key"))!=TEXT("f34:GIS LP500/1NL.D8+ + 12.00 m chain") ||
			Unit(EKind::KgPerMeter)!=(Imperial?TEXT("lb/ft"):TEXT("kg/m")) ||
			!FMath::IsNearlyEqual(Factor(EKind::KgPerMeter)*Factor(EKind::Meters),Factor(EKind::Kilograms),1.e-8) ||
			!FMath::IsNearlyEqual(Factor(EKind::Centimeters)*30.48,Imperial?1.:.3048,1.e-8) ||
			!FMath::IsNearlyEqual(Factor(EKind::DetailCm)*2.54,Imperial?1.:2.54,1.e-8))
			return Failed(TEXT("display measurements, chain rate or stable hoist key"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_F34_UNITS_PASS %s / %s"),*Label,*Kit);
		double Total=0;
		for (auto& Device : Devices)
		{
			auto D=Device->AsObject();
			Total+=D->GetNumberField(TEXT("qty"))*D->GetNumberField(TEXT("massKg"));
		}
		if (Points.Num()!=2 || !FMath::IsNearlyEqual(Points[0]->AsObject()->GetNumberField(TEXT("x")),5.4,.001)
			|| !FMath::IsNearlyEqual(Points[1]->AsObject()->GetNumberField(TEXT("station")),5.4,.001)
			|| !FMath::IsNearlyEqual(Total,101.88,.001)
			|| !FMath::IsNearlyEqual(Total,Info->GetNumberField(TEXT("knownKg")),.001))
			return Failed(TEXT("world picks or material weights"));
		if (auto* Widget=CreateWidget<UTSAVF34Widget>(World->GetFirstPlayerController()))
		{
			Widget->Editing=Rig;
			Widget->TakeWidget();
			Widget->ForceLayoutPrepass();
		}
		else return Failed(TEXT("assembly panel"));
		Rig->Destroy();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_F34_PASS %d straight / %d circles / %d rounded corners / automatic fit / geometry / restore / pick coordinates / motor mass / UI"),Straights,Curves,Corners);
		return true;
	}

	static ATSAVF34Rig* Exhibit(UWorld* World)
	{
		auto* Key=World->SpawnActor<ADirectionalLight>(FVector(0,0,1000),FRotator(-30,20,0));
		if (Key)
		{
			auto* Light=CastChecked<UDirectionalLightComponent>(Key->GetLightComponent());
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetIntensity(64);
			Light->SetCastShadows(false);
		}
		auto* Ring=World->SpawnActor<ATSAVF34Rig>(FVector(0,0,490),FRotator::ZeroRotator);
		auto* Bar=World->SpawnActor<ATSAVF34Rig>(FVector(-60,0,260),FRotator::ZeroRotator);
		FTSAVF34Settings S;
		S.SKU=TEXT("SQ-C4 ARC90"); S.Count=4;
		S.Motor=TEXT("GIS LP500/1NL.D8+"); S.Picks=4; S.BodyKg=23;
		S.WLLKg=500; S.ChainM=12; S.ChainKgPerM=.69f; S.ExtraKg=4;
		if (!Ring || !Bar || !Ring->Configure(S)) return nullptr;
		S.SKU=TEXT("SQ-4112"); S.Count=3; S.Picks=2;
		Bar->Configure(S);
		if (auto* PC=Cast<ATSAVPlayerController>(World->GetFirstPlayerController()))
			PC->ViewFrom(FVector(-535,-220,116),FVector(0,0,390));
		return Ring;
	}

	static FAutoConsoleCommand ValidateCommand(TEXT("tsav.ValidateF34AndQuit"),
		TEXT("Validate Global Truss geometry, motor mass, save and planner data in unattended standalone."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (GIsEditor || !FApp::IsUnattended()) return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frame=0,Rig=TWeakObjectPtr<ATSAVF34Rig>()](float) mutable
			{
				if (!GEngine) return true;
				for (const auto& Context : GEngine->GetWorldContexts())
				{
					UWorld* World=Context.World();
					if (!World || !World->IsGameWorld() || !World->HasBegunPlay() || !World->GetFirstPlayerController()) continue;
					++Frame;
					if (Frame==1)
					{
						if (Check(World) && FParse::Param(FCommandLine::Get(),TEXT("TSAVF34Screens")))
						{
							Rig=Exhibit(World);
							if (Rig.IsValid()) return true;
						}
					}
					else
					{
						if (Frame==40 || Frame==85)
						{
							const FString File=Frame==40 ? TEXT("F34Render.png") : TEXT("F34Panel.png");
							FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),Frame==85,false);
						}
						if (Frame==55)
						{
							if (auto* Widget=CreateWidget<UTSAVF34Widget>(World->GetFirstPlayerController()))
							{
								Widget->Editing=Rig;
								Widget->AddToViewport(1100);
							}
						}
						if (Frame<100 || FScreenshotRequest::IsScreenshotRequested()) return true;
					}
					FPlatformMisc::RequestExit(false);
					return false;
				}
				return true;
			}));
		}));
}
#endif
