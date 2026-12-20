// Copyright TSAV. All Rights Reserved.
#if !UE_BUILD_SHIPPING
#include "Audio/TSAVAudio.h"
#include "Core/TSAVUnits.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "UI/TSAVEquipmentWidget.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Scene/TSAVScenerySurface.h"
#include "TSAVPrevisRuntime.h"
#include "UnrealClient.h"

struct FTSAVEquipmentReview
{
	static bool Check(ATSAVAudioActor* Hang, APlayerController* PC)
	{
		auto* Tool=CreateWidget<UTSAVEquipmentWidget>(PC);
		if (!Tool) return false;
		Tool->Editing=Hang;
		auto Content=Tool->TakeWidget();
		if (!Content->IsEnabled() || Tool->VisibleJoints!=3 || Tool->JointFields.Num()<4 ||
			!Tool->Update(false)) return false;
		Tool->Put(TEXT("count"),5);
		Tool->JointFields[3]->SetText(FText::FromString(TEXT("9.5")));
		Tool->Put(TEXT("count"),4);
		Tool->Put(TEXT("count"),5);
		if (Tool->VisibleJoints!=4 || !Tool->Update(false) ||
			Tool->JointPitch[3]->GetText().ToString()!=TEXT("28.75")) return false;
		Tool->JointFields[3]->SetText(FText::FromString(TEXT("16")));
		if (Tool->Update(false)) return false;
		Tool->JointFields[3]->SetText(FText::FromString(TEXT("9.5")));
		const bool Initial=TSAVUnits::Feet();
		Tool->SetLength(TEXT("z"),548.64);
		TSAVUnits::SetFeet(!Initial);
		const bool Changed=Tool->Update(false) &&
			FMath::Abs(FCString::Atod(*Tool->Read(TEXT("z")))-TSAVUnits::ToDisplay(548.64))<.00001 &&
			Tool->Result->GetText().ToString().Contains(TSAVUnits::WeightUnit());
		TSAVUnits::SetFeet(Initial);
		Tool->Put(TEXT("splay"),2.25);
		if (!Changed || !Tool->Update(false) || Tool->JointPitch[3]->GetText().ToString()!=TEXT("28.75")) return false;
		Tool->SetUniform(true);
		if (!Tool->Update(false) || Tool->JointPitch[3]->GetText().ToString()!=TEXT("13")) return false;
		Tool->Put(TEXT("yaw"),-17.5);
		Tool->Put(TEXT("pick"),14);
		if (Tool->Update(false)) return false;
		Tool->Put(TEXT("pick"),11);
		if (!Tool->Update(false) || Tool->JointPitch[3]->GetText().ToString()==TEXT("13")) return false;
		Tool->bTwoMotors=true;
		if (!Tool->Update(false) || Tool->JointPitch[3]->GetText().ToString()!=TEXT("13")) return false;

		auto* Projection=CreateWidget<UTSAVEquipmentWidget>(PC);
		if (!Projection) return false;
		Projection->bProjection=true;
		auto Screen=Projection->TakeWidget();
		if (!Screen->IsEnabled()) return false;
		Projection->SetLength(TEXT("w"),365.76);
		Projection->bRatio=true;
		Projection->Put(TEXT("throw"),1.5);
		TSAVUnits::SetFeet(!Initial);
		const bool ScreenOK=Projection->Read(TEXT("throw"))==TEXT("1.5") && Projection->Update(false) &&
			FMath::Abs(FCString::Atod(*Projection->Read(TEXT("w")))-TSAVUnits::ToDisplay(365.76))<.00001 &&
			Projection->Result->GetText().ToString().Contains(TSAVUnits::DetailUnit());
		TSAVUnits::SetFeet(Initial);
		return ScreenOK && Projection->Read(TEXT("throw"))==TEXT("1.5");
	}
};

namespace TSAVAudioReview
{
	static bool Failed(const FString& Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("TSAV_AUDIO_FAIL %s"), *Detail);
		return false;
	}

	static bool Validate(UWorld* World)
	{
		using Catalog = FTSAVAudioCatalog;
		auto* Actor=World->SpawnActor<ATSAVAudioActor>(FVector(0,0,100),FRotator::ZeroRotator);
		if (!Actor) return Failed(TEXT("Spawn failed"));
		auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		auto* Mesh=Actor->FindComponentByClass<UProceduralMeshComponent>();
		if (!Mesh || !Meta || !Meta->ObjectId.IsValid() || Meta->ObjectType!=ETSAVObjectType::Scenic)
			return Failed(TEXT("Missing scene identity"));
		TSet<FString> Ids;
		int32 Amps=0, Speakers=0, Processors=0, Parts=0;
		for (const auto& Model : Catalog::All())
		{
			if (Ids.Contains(Model.Id.ToLower()) || Catalog::Find(Model.Id)!=&Model ||
				Model.Id.IsEmpty() || Model.Model.IsEmpty() || !Model.Source.StartsWith(TEXT("https://"))
				|| Model.MassKg<=0 || Catalog::SizeCm(Model).GetMin()<=0 ||
				(Model.bRemoteDC && !Model.bPowered)) return Failed(Model.Id+TEXT(" catalog data"));
			Ids.Add(Model.Id.ToLower());
			if (Model.Kind==ETSAVAudioKind::Amp)
			{
				++Amps;
				if (!Model.bPowered || Model.Channels<1) return Failed(Model.Id+TEXT(" amp configuration"));
			}
			else if (Model.Kind==ETSAVAudioKind::Processor) ++Processors;
			else ++Speakers;

			const bool bArray=Model.Kind==ETSAVAudioKind::Array;
			const int32 Count=bArray ? 5 : Model.Kind==ETSAVAudioKind::Sub ? 2 : 1;
			const float Splay=bArray ? 6.f : 0.f, Tilt=bArray ? 3.f : 0.f;
			if (!Actor->Configure(Model.Id,Count,Splay,bArray,Tilt)) return Failed(Model.Id+TEXT(" configure"));
			FVector Expected=Catalog::SizeCm(Model,Count,Splay,bArray,Tilt);
			const double MotorRise=bArray ? Catalog::HoistRiseCm : 0.;
			Expected.Z+=MotorRise;
			const auto* Body=Mesh->GetProcMeshSection(0);
			if (!Body || !Body->bEnableCollision || Body->ProcIndexBuffer.Num()<24 ||
				Mesh->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block)
				return Failed(Model.Id+TEXT(" viewport picking"));
			FBox Bounds(ForceInit);
			for (int32 Section=0; Section<Mesh->GetNumSections(); ++Section)
			{
				const auto* Part=Mesh->GetProcMeshSection(Section);
				if (!Part || Part->ProcVertexBuffer.IsEmpty()) continue;
				if (!Mesh->GetMaterial(Section) || Part->ProcIndexBuffer.Num()%3!=0)
					return Failed(Model.Id+TEXT(" mesh section"));
				for (uint32 Index : Part->ProcIndexBuffer)
					if (Index>=static_cast<uint32>(Part->ProcVertexBuffer.Num())) return Failed(Model.Id+TEXT(" bad triangle"));
				for (const auto& V : Part->ProcVertexBuffer)
				{
					if (V.Position.ContainsNaN() || !V.Normal.IsNormalized()) return Failed(Model.Id+TEXT(" bad vertex"));
					Bounds+=V.Position;
				}
				++Parts;
			}
			const FVector Actual=Bounds.GetSize();
			if (!Bounds.IsValid || Actual.GetMin()<=0 ||
				(Actual-Expected).GetMax()>2.5 || (Expected-Actual).GetMax()>3.5 ||
				FMath::Abs(bArray?Bounds.Max.Z-MotorRise:Bounds.Min.Z)>1.0)
				return Failed(FString::Printf(TEXT("%s size expected %s got %s z=%.2f..%.2f"),*Model.Id,*Expected.ToString(),
					*Actual.ToString(),Bounds.Min.Z,Bounds.Max.Z));
			const FString State=Actor->CaptureTSAVState();
			if (State.IsEmpty() || !Actor->RestoreTSAVState(State) || Actor->GetModel()!=&Model ||
				Actor->GetCount()!=Count || Actor->GetSplayDeg()!=Splay || Actor->GetTiltDeg()!=Tilt || Actor->IsFlown()!=bArray)
				return Failed(Model.Id+TEXT(" restore"));
		}
		const FString Before=Actor->CaptureTSAVState();
		if (Actor->Configure(TEXT("unknown-model")) || Actor->Configure(TEXT("la-k2"),0)
			|| Actor->Configure(TEXT("la-k2"),33) || Actor->Configure(TEXT("la-k2"),8,15,true,30)
			|| Actor->RestoreTSAVState(TEXT("{}")) || Actor->CaptureTSAVState()!=Before)
			return Failed(TEXT("Invalid edits must leave the existing stack intact"));
		const FString Legacy=TEXT("{\"version\":1,\"modelId\":\"meyer-leopard\",\"count\":4,\"bFlown\":true,\"splayDeg\":3,\"tiltDeg\":4}");
		const TArray<float> Uniform={3.f,3.f,3.f};
		const TArray<float> Different={.5f,4.25f,10.5f};
		if (!Actor->RestoreTSAVState(Legacy) || Actor->GetJointAnglesDeg()!=Uniform || Actor->GetMotorCount()!=2)
			return Failed(TEXT("Old show splay migration"));
		Actor->SetActorLocation(FVector(0,0,548.64));
		const FString UniformState=Actor->CaptureTSAVState();
		if (!Actor->Configure(TEXT("meyer-leopard"),4,3,true,4,Different)) return Failed(TEXT("Unequal joints"));
		const FVector MixedSize=Catalog::SizeCm(*Actor->GetModel(),4,3,true,4,Different);
		if (MixedSize.GetMin()<=0 || MixedSize.Equals(Catalog::SizeCm(*Actor->GetModel(),4,3,true,4),.01) ||
			!(MixedSize+FVector(0,0,Catalog::HoistRiseCm)).Equals(Mesh->Bounds.BoxExtent*2.,3.5)) return Failed(TEXT("Variable splay bounds"));
		const auto* Grille=Mesh->GetProcMeshSection(2);
		if (!Grille) return Failed(TEXT("No speaker mesh"));
		for (double Degrees : {4.,4.5,8.75,19.25})
		{
			const FVector Normal=FRotator(Degrees,0,0).RotateVector(-FVector::ForwardVector);
			if (!Grille->ProcVertexBuffer.ContainsByPredicate([&](const auto& V){return V.Normal.Equals(Normal,.001);}))
				return Failed(FString::Printf(TEXT("Missing cabinet face at %.2f degrees"),Degrees));
		}
		const FString Splayed=Actor->CaptureTSAVState();
		auto* Commands=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		if (!Commands || !Commands->CommitAppliedActorState(Actor,UniformState,FText::FromString(TEXT("Set cabinet angles"))) ||
			!Commands->Undo() || Actor->GetJointAnglesDeg()!=Uniform ||
			!Commands->Redo() || Actor->GetJointAnglesDeg()!=Different || !Actor->RestoreTSAVState(Splayed) ||
			Actor->GetJointAnglesDeg()!=Different) return Failed(TEXT("Cabinet angle round trip and history"));
		if (Actor->Configure(TEXT("meyer-leopard"),4,3,true,4,{.5f,9.f}) ||
			Actor->Configure(TEXT("meyer-leopard"),3,3,true,4,{0.f,15.01f}) ||
			Actor->Configure(TEXT("meyer-leopard"),3,3,true,4,{-1.f,2.f}) ||
			Actor->Configure(TEXT("meyer-leopard"),3,3,true,75,{5.01f,5.f}) ||
			!Catalog::Valid(3,15,75,{5.f,5.f}) || Actor->CaptureTSAVState()!=Splayed)
			return Failed(TEXT("Custom splay limits"));
		if (FApp::CanEverRender() && !FTSAVEquipmentReview::Check(Actor,World->GetFirstPlayerController()))
			return Failed(TEXT("Equipment editor input, count or unit conversion"));
		TArray<FVector> Eyes;
		Actor->AppendCeilingPicks(Eyes);
		if (Actor->GetMotorCount()!=1 || Eyes.Num()!=1 || Eyes[0].Z<=Actor->GetActorLocation().Z+30)
			return Failed(TEXT("Missing single motor or overhead chain eye"));
		float LastTilt=-90.f;
		double LastX=-1000.;
		for (int32 I=1; I<=Catalog::PickHoles; ++I)
		{
			if (!Actor->Configure(TEXT("meyer-leopard"),4,3,true,0,Different,1,I))
				return Failed(TEXT("Fly bracket pick"));
			Eyes.Reset();
			Actor->AppendCeilingPicks(Eyes);
			if (Eyes.Num()!=1 || Eyes[0].X<=LastX || Actor->GetTiltDeg()<=LastTilt)
				return Failed(TEXT("Moving the pick must move the motor and change tilt"));
			LastX=Eyes[0].X;
			LastTilt=Actor->GetTiltDeg();
		}
		const FString Picked=Actor->CaptureTSAVState();
		if (!Actor->Configure(TEXT("la-k2"),2,3,true,5,{},2) || Actor->GetMotorCount()!=2 ||
			!Actor->RestoreTSAVState(Picked) || Actor->GetPickPoint()!=Catalog::PickHoles || Actor->GetTiltDeg()!=LastTilt ||
			Actor->Configure(TEXT("la-k2"),2,3,true,5,{},2,7) || Actor->Configure(TEXT("la-k2"),2,3,true,5,{},3))
			return Failed(TEXT("Motor and pick point restore or invalid count"));
		if (!Actor->Configure(TEXT("meyer-ultrax40"),1,0,false,0,{},1,0,true) || !Actor->IsSideways())
			return Failed(TEXT("Rotate fill"));
		TArray<FTransform> Faces;
		const auto Size=Actor->GetCabinetFaces(Faces);
		const auto* Fill=Actor->GetModel();
		const auto Box=Mesh->Bounds.GetBox();
		if (Faces.Num()!=1 || FMath::Abs(Size.Y-Fill->HeightCm)>.01 || FMath::Abs(Size.Z-Fill->WidthCm)>.01 ||
			FMath::Abs(Box.Min.Z-Actor->GetActorLocation().Z)>.01 || FMath::Abs(Box.GetSize().Y-Size.Y)>2. ||
			FMath::Abs(Box.GetSize().Z-Size.Z)>2. || !Actor->RestoreTSAVState(Actor->CaptureTSAVState()) || !Actor->IsSideways())
			return Failed(TEXT("Sideways cabinet dimensions, deck contact or restore"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PA_HOISTS_PASS picks=13 motors=1,2 fills=sideways"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PA_ANGLES_PASS joints=3 legacy=1 mesh=1 bounds=1 undo=1 redo=1 limits=1 widget=%d"),FApp::CanEverRender());
		Actor->Destroy();
		if (Speakers<60 || Amps<8 || Processors<5) return Failed(TEXT("Incomplete catalog"));
		UE_LOG(LogTSAVPrevisRuntime, Display,TEXT("TSAV_AUDIO_PASS models=%d enclosures=%d amps=%d processors=%d sections=%d"),
			Ids.Num(),Speakers,Amps,Processors,Parts);
		return true;
	}

	static bool Showcase(UWorld* World, ATSAVPlayerController* Controller)
	{
		const auto Add=[World](const TCHAR* Id,double X,double Y,double Z,double Angle,int32 Count=1,float Splay=0)
		{
			auto* Actor=World->SpawnActor<ATSAVAudioActor>(FVector(X,Y,Z),FRotator(0,Angle,0));
			if (Actor && FString(Id)==TEXT("meyer-leopard") && Count==6)
				return Actor->Configure(Id,Count,Splay,true,0,{.5f,1.f,2.f,4.f,9.f});
			return Actor && Actor->Configure(Id,Count,Splay,Splay>0,0);
		};
		auto* Key=World->SpawnActor<ADirectionalLight>(FVector(0,0,1000),FRotator(-7,11,0));
		if (Key)
		{
			auto* Light=CastChecked<UDirectionalLightComponent>(Key->GetLightComponent());
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetIntensity(73.f);
			Light->SetCastShadows(false);
		}
		auto Backdrop = [World](FVector Center, FVector Size)
		{
			auto* Wall=World->SpawnActor<AStaticMeshActor>(Center,FRotator::ZeroRotator);
			if (!Wall) return;
			auto* Surface=Wall->GetStaticMeshComponent();
			Surface->SetMobility(EComponentMobility::Movable);
			Surface->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
			Surface->SetWorldScale3D(Size*.01);
			Surface->SetCastShadow(false);
			TSAVScenery::Tint(Surface,FColor(105,128,146),2.f);
		};
		Backdrop(FVector(310,0,360),FVector(10,2700,750));
		Backdrop(FVector(0,0,-3.2),FVector(1300,2700,7));
		if (!Add(TEXT("meyer-leopard"),0,-218,273,9,6,6) ||
			!Add(TEXT("la-kara2"),0,210,273,28,6,6) ||
			!Add(TEXT("meyer-900lfc"),-6,-218,0,9) ||
			!Add(TEXT("la-ks28"),5,210,0,28) ||
			!Add(TEXT("la-larak3"),0,-108,0,-10) ||
			!Add(TEXT("meyer-ultrax40"),0,101,0,12) ||
			!Add(TEXT("la-k2"),20,-4,0,7,4,0) ||
			!Add(TEXT("la-x15hiq"),-83,-63,0,-18) ||
			!Add(TEXT("meyer-mjf210"),-83,32,0,15))
			return Failed(TEXT("Visual review layout"));
		Controller->ViewFrom(FVector(-398,-87,164),FVector(0,0,133));
		return true;
	}

	static FAutoConsoleCommand ValidateCommand(TEXT("tsav.ValidateAudioAndQuit"),
		TEXT("Check cabinet layouts, geometry and persistence. Add -TSAVAudioScreens to capture a sample."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (GIsEditor || !FApp::IsUnattended()) return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frame=0](float) mutable
			{
				if (!GEngine) return true;
				for (const auto& Context : GEngine->GetWorldContexts())
				{
					UWorld* World=Context.World();
					if (!World || !World->IsGameWorld() || !World->HasBegunPlay()) continue;
					auto* Controller=Cast<ATSAVPlayerController>(World->GetFirstPlayerController());
					if (!Controller) continue;
					++Frame;
					if (Frame==1)
					{
						if (Validate(World) && FParse::Param(FCommandLine::Get(),TEXT("TSAVAudioScreens")) &&
							Showcase(World,Controller)) return true;
					}
					else if (Frame==35)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
							FPaths::ProjectSavedDir()/TEXT("Audio.png")),false,false);
						return true;
					}
					else if (Frame==50)
					{
						for (TActorIterator<ATSAVAudioActor> It(World); It; ++It)
						{
							if (!It->GetModel() || It->GetModel()->Id!=TEXT("meyer-leopard")) continue;
							auto* Tool=CreateWidget<UTSAVEquipmentWidget>(Controller);
							if (!Tool) break;
							Tool->Editing=*It;
							Tool->AddToViewport(500);
							break;
						}
						return true;
					}
					else if (Frame==75)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
							FPaths::ProjectSavedDir()/TEXT("AudioAngles.png")),true,false);
						return true;
					}
					else if (Frame<85 || FScreenshotRequest::IsScreenshotRequested()) return true;
					FPlatformMisc::RequestExit(false);
					return false;
				}
				return true;
			}));
		}));
}
#endif
