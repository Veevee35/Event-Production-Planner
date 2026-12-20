// Copyright TSAV. All Rights Reserved.
#include "Stage/TSAVStage.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Scene/TSAVScenerySurface.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVStage)

namespace TSAVStageMesh
{
	enum ELayer { Panels, Edge, Recess, Legs, Shoes, Skirts, Folds, Treads, Nosing, Rails, LayerCount };
	struct FFinish
	{
		const TCHAR* Name;
		FColor Color;
		bool bCylinder = false;
		bool bPick = false;
	};
	static const FFinish Finishes[LayerCount] = {
		{TEXT("Deck surface"), FColor(57,61,67), false,true},
		{TEXT("Extrusion"), FColor(134,141,149)},
		{TEXT("Channels"), FColor(26,30,36)},
		{TEXT("Legs"), FColor(127,134,142),true},
		{TEXT("Foot pads"), FColor(37,38,44)},
		{TEXT("Skirting"),FColor(21,23,29),false,true},
		{TEXT("Pleats"),FColor(29,31,37)},
		{TEXT("Stair treads"), FColor(58,62,67),false,true},
		{TEXT("Edge markers"), FColor(210,215,216)},
		{TEXT("Handrails"), FColor(115,121,132),true}
	};

	struct FAssembly
	{
		TArray<FTransform> Parts[LayerCount];
		void Add(ELayer Layer, FVector Center, FVector Size, FQuat Rotation=FQuat::Identity)
		{
			Parts[Layer].Emplace(Rotation,Center,Size*.01);
		}
		void Rail(const FVector& Start, const FVector& End)
		{
			const FVector Axis=End-Start;
			Add(Rails,(Start+End)*.5,FVector(3.6,3.6,Axis.Size()+1),
				FQuat::FindBetweenNormals(FVector::UpVector,Axis.GetSafeNormal()));
		}
		void Deck(const FTSAVStagePlan::FDeck& D, float H)
		{
			const double Frame=FMath::Min(8.0,H*.3);
			const double LegHeight=H-Frame-1.8;
			const FVector Center(D.X,D.Y,0);
			Add(Panels,Center+FVector(0,0,H-.9),FVector(D.Depth-.42,D.Width-.42,1.8));
			Add(Edge,Center+FVector(0,0,LegHeight+Frame*.5),FVector(D.Depth-.22,D.Width-.22,Frame));
			Add(Recess,Center+FVector(0,0,LegHeight+Frame*.48),FVector(D.Depth-.14,D.Width-.14,Frame*.45));
			const bool bAcross=D.Width>D.Depth;
			const int32 Positions=D.Legs/2;
			for (int32 I=0; I<Positions; ++I)
				for (const double Side : {-1.,1.})
				{
					const double Along=-1.+I*2./(Positions-1);
					const FVector Point=Center+FVector((D.Depth*.5-5.5)*(bAcross?Side:Along),
						(D.Width*.5-5.5)*(bAcross?Along:Side),0);
					Add(Legs,Point+FVector(0,0,LegHeight*.5),FVector(5,5,LegHeight));
					Add(Shoes,Point+FVector(0,0,.8),FVector(8,8,1.6));
					Add(Edge,Point+FVector(0,0,LegHeight-1.4),FVector(6.5,6.5,2.8));
				}
		}
		void EdgePart(const FTSAVStagePlan::FRun& Run, const FTSAVStageSpec& Spec, bool bStairs)
		{
			const int32 Side=Run.Edge;
			const bool bLong=Side==0 || Side==3;
			const FVector Out=Side==0 ? -FVector::ForwardVector : Side==3 ? FVector::ForwardVector :
				Side==1 ? -FVector::RightVector : FVector::RightVector;
			const FVector Along=bLong ? FVector::RightVector : FVector::ForwardVector;
			const FVector Origin=Out*(bLong?Spec.Depth*.5:Spec.Width*.5)+Along*Run.Offset;
			auto P = [&](double Offset, double Travel, double Z) {
				return Origin+Offset*Out+Travel*Along+FVector(0,0,Z);
			};
			auto Box = [&](ELayer Layer, FVector Center, double Depth, double Width, double Height) {
				Add(Layer, Center, bLong ? FVector(Depth,Width,Height) : FVector(Width,Depth,Height));
			};
			const double W=Run.Length, H=Spec.Height;
			if (!bStairs)
			{
				Box(Skirts,P(.55,0,H*.5-.65),1.3,W,H-3.2);
				const int32 FoldsCount=FMath::Max(1,FMath::RoundToInt(W/10.));
				const double Spacing=W/FoldsCount;
				for (int32 I=0; I<FoldsCount; ++I)
					Box(Folds,P(1.35,Spacing*(I+.5)-W*.5,H*.5-.65),1.5,Spacing*.42,H-3.3);
				Box(Recess,P(1.6,0,H-2.85),1.7,W,1.65);
				return;
			}
			const double RunCm=FTSAVStagePlan::TreadCm;
			const double Rise=H/(Spec.Steps+1);
			// Allow for the 2.45 cm skirt heading and pleats at the platform.
			// Trim only the inside of the top step so all nosings and stair reach stay fixed.
			const double Clearance=Spec.HasSkirt(Side) ? 2.6 : 0.;
			for (int32 N=0; N<Spec.Steps; ++N)
			{
				const double Level=H-Rise*(N+1);
				const double Depth=RunCm-(N==0 ? Clearance : 0.);
				const double Outer=RunCm*(N+1);
				const double Dist=Outer-Depth*.5;
				const double Thick=FMath::Min(4.,Rise*.6);
				Box(Treads,P(Dist,0,Level-Thick*.5),Depth-.3,W,Thick);
				Box(Nosing,P(Outer-2,0,Level+.05),3,W-2,.1);
				for (const double Sign : {-1.,1.})
					Box(Recess,P(Dist,Sign*(W*.5-5.),(Level-Thick)*.5),Depth,4,Level-Thick);
			}
			if (!Spec.bRails) return;
			for (const double Sign : {-1.,1.})
			{
				const double Offset=Sign*(W*.5-4);
				const double Post=FMath::Max(3.,Clearance+1.8);
				const FVector A=P(Post,Offset,H+85);
				const FVector B=P(Spec.Steps*RunCm-4,Offset,Rise+85);
				Rail(A,P(Post,Offset,H-Rise));
				Rail(B,P(Spec.Steps*RunCm-4,Offset,Rise));
				Rail(A,B);
				Rail(A-FVector(0,0,37),B-FVector(0,0,37));
			}
		}
	};
}

FTSAVStagePlan::FStairMeshes FTSAVStagePlan::StairMeshes(const FTSAVStageSpec& Spec, const FVector& Offset) const
{
	TSAVStageMesh::FAssembly Mesh;
	for (const auto& Stair : Stairs) Mesh.EdgePart(Stair,Spec,true);
	for (auto& Layer : Mesh.Parts)
		for (auto& Part : Layer) Part.AddToTranslation(Offset);
	return {MoveTemp(Mesh.Parts[TSAVStageMesh::Treads]),MoveTemp(Mesh.Parts[TSAVStageMesh::Recess]),
		MoveTemp(Mesh.Parts[TSAVStageMesh::Nosing]),MoveTemp(Mesh.Parts[TSAVStageMesh::Rails])};
}

ATSAVStage::ATSAVStage()
{
	using namespace TSAVStageMesh;
	PrimaryActorTick.bCanEverTick=false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	auto* Identity = CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("Scene identity"));
	Identity->ObjectType=ETSAVObjectType::Stage;
	Identity->DisplayName=FText::FromString(TEXT("Stage"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	for (const FFinish& Finish : Finishes)
	{
		auto* Mesh=CreateDefaultSubobject<UInstancedStaticMeshComponent>(FName(Finish.Name));
		StageMeshes.Add(Mesh);
		Mesh->SetupAttachment(RootComponent);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(Finish.bCylinder ? Cylinder.Object : Cube.Object);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->SetCollisionEnabled(Finish.bPick ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetCastShadow(Finish.bPick || Finish.bCylinder);
	}
}

bool ATSAVStage::Configure(const FTSAVStageSpec& NewSpec)
{
	using namespace TSAVStageMesh;
	FTSAVStagePlan Plan;
	FString Error;
	if (!Plan.Build(NewSpec,Error) || StageMeshes.Num()!=LayerCount) return false;
	for (auto& Layer : StageMeshes) if (!Layer || !Layer->GetStaticMesh()) return false;
	FAssembly Mesh;
	for (const auto& Deck : Plan.Decks) Mesh.Deck(Deck,NewSpec.Height);
	for (const auto& Skirt : Plan.Skirts) Mesh.EdgePart(Skirt,NewSpec,false);
	for (const auto& Stair : Plan.Stairs) Mesh.EdgePart(Stair,NewSpec,true);
#if WITH_EDITOR
	Modify();
#endif
	Spec=NewSpec;
	for (int32 I=0; I<LayerCount; ++I)
	{
		auto* Layer=StageMeshes[I].Get();
		Layer->ClearInstances();
		if (Mesh.Parts[I].IsEmpty()) continue;
		TSAVScenery::Tint(Layer,Finishes[I].Color);
		Layer->AddInstances(Mesh.Parts[I],false,false,false);
	}
	return true;
}

TArray<FTSAVStageItem> ATSAVStage::GetItems() const
{
	FTSAVStagePlan Plan;
	FString Error;
	Plan.Build(Spec,Error);
	return MoveTemp(Plan.Items);
}

FString ATSAVStage::CaptureTSAVState() const
{
	FString Json;
	FJsonObjectConverter::UStructToJsonObjectString(Spec,Json);
	return Json;
}

bool ATSAVStage::RestoreTSAVState(const FString& State)
{
	FTSAVStageSpec Restored;
	return FJsonObjectConverter::JsonObjectStringToUStruct(State,&Restored,0,0,true) && Configure(Restored);
}

#if WITH_EDITOR
void ATSAVStage::PostEditUndo()
{
	Super::PostEditUndo();
	if (IsValid(this)) Configure(Spec);
}
#endif

