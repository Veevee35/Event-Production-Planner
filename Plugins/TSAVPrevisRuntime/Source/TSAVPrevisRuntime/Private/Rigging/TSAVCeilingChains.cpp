// Copyright TSAV. All Rights Reserved.
#include "Rigging/TSAVCeilingChains.h"

#include "Audio/TSAVAudio.h"
#include "Drape/TSAVDrape.h"
#include "EngineUtils.h"
#include "Imports/TSAVRoomBounds.h"
#include "ProceduralMeshComponent.h"
#include "Rigging/TSAVF34.h"
#include "Scene/TSAVScenerySurface.h"
#include "TSAVLEDWall.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVCeilingChains)

namespace TSAVSuspension
{
	template<class T>
	static void AppendPicks(UWorld* World,TArray<FVector>& Out)
	{
		for (TActorIterator<T> It(World); It; ++It)
			if (!It->IsHidden()) It->AppendCeilingPicks(Out);
	}

	static void Vertex(FProcMeshSection& Section,FVector Position,FVector Normal,FVector Tangent)
	{
		auto& V=Section.ProcVertexBuffer.AddDefaulted_GetRef();
		V.Position=Position;
		V.Normal=Normal;
		V.Tangent=FProcMeshTangent(Tangent,false);
		V.Color=FColor::White;
		Section.SectionLocalBox+=Position;
	}

	// Each link is an eight-sided oval with a diamond wire section. The first
	// and last extremities are exact so there is no rounded-off gap at the roof.
	static void Link(FProcMeshSection& Section,FVector Base,double Height,bool bAcross)
	{
		const FVector Axis=bAcross ? FVector::RightVector : FVector::ForwardVector;
		const FVector Up=FVector::UpVector;
		const FVector Side=FVector::CrossProduct(Axis,Up);
		const double Gauge=FMath::Min(.43,Height*.1);
		const double Radius=FMath::Min(1.11,Height*.23);
		const double Rise=Height*.5-Gauge;
		const uint32 First=Section.ProcVertexBuffer.Num();
		for (int32 I=0; I<8; ++I)
		{
			const double A=UE_TWO_PI*I/8;
			const double C=FMath::Cos(A), S=FMath::Sin(A);
			const FVector P=Base + Axis*(Radius*C) + Up*(Height*.5+Rise*S);
			const FVector Outer=(Axis*(Rise*C)+Up*(Radius*S)).GetSafeNormal();
			const FVector Tangent=FVector::CrossProduct(Side,Outer);
			for (const FVector& N:{Outer,Side,-Outer,-Side})
				Vertex(Section,P+N*Gauge,N,Tangent);
			for (int32 J=0; J<4; ++J)
			{
				const uint32 V=First+I*4+J, W=First+I*4+(J+1)%4;
				const uint32 X=First+((I+1)%8)*4+J, Y=First+((I+1)%8)*4+(J+1)%4;
				Section.ProcIndexBuffer.Append({V,W,Y,V,Y,X});
			}
		}
	}

	static void Chain(FProcMeshSection& Section,FVector Eye,double Height,int32 Budget)
	{
		const double Overlap=FMath::Min(1.3,Height*.2);
		const int32 Count=FMath::Max(1,FMath::RoundToInt((Height-Overlap)/3.8));
		const double Pitch=(Height-Overlap)/Count;
		const int32 Detailed=FMath::Min(Count,Budget);
		for (int32 I=0; I<Detailed; ++I)
			Link(Section,Eye+FVector(0,0,Pitch*I),Pitch+Overlap,I%2!=0);
		if (Count<=Detailed) return;
		// Cap dense link geometry across the entire show. Represent any remaining
		// upper run with a continuous steel sheath at the same world-space height.
		const uint32 First=Section.ProcVertexBuffer.Num();
		for (int32 I=0; I<6; ++I)
		{
			const double A=UE_TWO_PI*I/6;
			const FVector N(FMath::Cos(A),FMath::Sin(A),0);
			for (double Z:{Pitch*Detailed,Height})
				Vertex(Section,Eye+N+FVector(0,0,Z),N,FVector::UpVector);
			const uint32 V=First+I*2,W=First+((I+1)%6)*2;
			Section.ProcIndexBuffer.Append({V,V+1,W+1,V,W+1,W});
		}
	}
}

void UTSAVCeilingChains::RefreshWorld(UWorld* World)
{
	if (auto* Service=World?World->GetSubsystem<UTSAVCeilingChains>():nullptr) Service->Refresh();
}

void UTSAVCeilingChains::Refresh()
{
	using namespace TSAVSuspension;
	auto* World=GetWorld();
	FTransform Transform;
	FBox Bounds(ForceInit);
	Next.Reset();
	if (TSAVRoomBounds::Get(World,Transform,Bounds))
	{
		Sockets.Reset();
		AppendPicks<ATSAVF34Rig>(World,Sockets);
		AppendPicks<ATSAVDrape>(World,Sockets);
		AppendPicks<ATSAVAudioActor>(World,Sockets);
		AppendPicks<ATSAVLEDWall>(World,Sockets);
		for (const auto& Eye:Sockets)
		{
			double CeilingZ=0.;
			if (TSAVRoomBounds::CeilingAt(Transform,Bounds,Eye,CeilingZ) && CeilingZ-Eye.Z>.01)
				Next.Add(FDrop{Eye,CeilingZ});
		}
	}
	if (Next==Drops) return;
	Swap(Next,Drops);
	if (Drops.IsEmpty())
	{
		if (Geometry) Geometry->ClearAllMeshSections();
		return;
	}
	if (!Geometry)
	{
		// Keep this transient mesh separate from each owner's selection and
		// fitting bounds. The scene contains no extra selectable or saved actor.
		Geometry=NewObject<UProceduralMeshComponent>(this,NAME_None,RF_Transient);
		Geometry->ComponentTags.Add(TEXT("TSAVCeilingChain"));
		Geometry->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Geometry->SetCanEverAffectNavigation(false);
		Geometry->SetCastShadow(false);
		Geometry->RegisterComponentWithWorld(World);
		TSAVScenery::Tint(Geometry,FColor(95,106,118),.63f);
	}
	FProcMeshSection Section;
	const int32 Budget=4096/Drops.Num();
	for (const auto& Drop:Drops) Chain(Section,Drop.Eye,Drop.CeilingZ-Drop.Eye.Z,Budget);
	Geometry->SetProcMeshSection(0,Section);
}

void UTSAVCeilingChains::Tick(float)
{
	if (GetWorld()->IsGameWorld()) Refresh();
}

TStatId UTSAVCeilingChains::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTSAVCeilingChains,STATGROUP_Tickables);
}

void UTSAVCeilingChains::Deinitialize()
{
	if (Geometry) Geometry->DestroyComponent();
	Geometry=nullptr;
	Super::Deinitialize();
}
