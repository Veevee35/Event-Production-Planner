// Copyright TSAV. All Rights Reserved.
#include "TSAVFurniture.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

namespace TSAVFurniture
{
	// A strip of closed contours. Raked backs, turned profiles and linen folds
	// use the same indexed surface, with smooth normals along both directions.
	using FLoop = TArray<FVector>;
	struct FBuilder
	{
		FMeshDescription Mesh;
		FStaticMeshAttributes Attributes{Mesh};
		const int32 LOD;
		const int32 Arc;
		const int32 Sides;

		explicit FBuilder(int32 Level) : LOD(Level), Arc(LOD==0 ? 5 : LOD==1 ? 2 : 1), Sides(LOD==0 ? 10 : LOD==1 ? 6 : 4)
		{
			Attributes.Register();
			Attributes.GetVertexInstanceUVs().SetNumChannels(1);
		}

		FPolygonGroupID Surface(FName Name)
		{
			const auto Id=Mesh.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Id]=Name;
			return Id;
		}

		void Loft(FPolygonGroupID Group, const TArray<FLoop>& Rings, bool bCaps=true)
		{
			const int32 N=Rings[0].Num();
			auto Vertex=[&](FVector P, FVector U, FVector V)
			{
				const auto Id=Mesh.CreateVertex();
				Attributes.GetVertexPositions()[Id]=FVector3f(P);
				const auto Corner=Mesh.CreateVertexInstance(Id);
				Attributes.GetVertexInstanceNormals()[Corner]=FVector3f(FVector::CrossProduct(U,V).GetSafeNormal());
				Attributes.GetVertexInstanceTangents()[Corner]=FVector3f(U.GetSafeNormal());
				Attributes.GetVertexInstanceBinormalSigns()[Corner]=1;
				Attributes.GetVertexInstanceUVs().Set(Corner,0,FVector2f(P.X*.01,P.Y*.01));
				return Corner;
			};
			auto Triangle=[&](FVertexInstanceID A,FVertexInstanceID B,FVertexInstanceID C)
			{
				const FVertexInstanceID Face[]={A,B,C};
				Mesh.CreateTriangle(Group,Face);
			};
			TArray<FVertexInstanceID> Last, Next;
			for (int32 I=0; I<Rings.Num(); ++I)
			{
				const FLoop& R=Rings[I];
				Next.Reset(N);
				for (int32 J=0; J<N; ++J)
				{
					const FVector U=(R[(J+1)%N]-R[J]).GetSafeNormal()+(R[J]-R[(J+N-1)%N]).GetSafeNormal();
					const FVector V=(Rings[FMath::Min(I+1,Rings.Num()-1)][J]-R[J]).GetSafeNormal()+
						(R[J]-Rings[FMath::Max(0,I-1)][J]).GetSafeNormal();
					Next.Add(Vertex(R[J],U,V));
				}
				if (I>0)
				{
					for (int32 J=0; J<N; ++J)
					{
						const int32 K=(J+1)%N;
						Triangle(Last[J],Next[J],Next[K]);
						Triangle(Last[J],Next[K],Last[K]);
					}
				}
				if (bCaps && (I==0 || I==Rings.Num()-1))
				{
					FVector Center=FVector::ZeroVector;
					for (FVector P:R) Center+=P;
					Center/=N;
					// Separate the face normal at the rim for crisp flat caps.
					const FVector U=R[0]-Center, V=(R[N/4]-Center)*(I ? 1. : -1.);
					const auto Mid=Vertex(Center,U,V);
					TArray<FVertexInstanceID> Edge;
					for (FVector P:R) Edge.Add(Vertex(P,U,V));
					for (int32 J=0; J<N; ++J)
					{
						const int32 K=(J+1)%N;
						if (I) Triangle(Mid,Edge[K],Edge[J]);
						else Triangle(Mid,Edge[J],Edge[K]);
					}
				}
				Swap(Last,Next);
			}
		}

		FLoop Rounded(double X, double Y, double Z, double Radius) const
		{
			FLoop Rim;
			for (int32 Q=0; Q<4; ++Q)
			{
				const double CX=(Q==0 || Q==3 ? 1 : -1)*(X-Radius);
				const double CY=(Q<2 ? 1 : -1)*(Y-Radius);
				for (int32 K=0; K<=Arc; ++K)
				{
					const double A=(Q+double(K)/Arc)*UE_DOUBLE_HALF_PI;
					Rim.Emplace(CX+Radius*FMath::Cos(A),CY+Radius*FMath::Sin(A),Z);
				}
			}
			return Rim;
		}

		void Rail(FPolygonGroupID Group, const TArray<FVector>& Path, double Radius, FVector Guide=FVector::RightVector)
		{
			TArray<FLoop> Rings;
			for (int32 I=0; I<Path.Num(); ++I)
			{
				const FVector Axis=(Path[FMath::Min(I+1,Path.Num()-1)]-Path[FMath::Max(I-1,0)]).GetSafeNormal();
				const FVector U=FVector::CrossProduct(Axis,Guide).GetSafeNormal(), V=FVector::CrossProduct(Axis,U);
				FLoop& R=Rings.AddDefaulted_GetRef();
				for (int32 J=0; J<Sides; ++J)
				{
					const double A=2.*UE_DOUBLE_PI*J/Sides;
					R.Add(Path[I]+Radius*(U*FMath::Cos(A)+V*FMath::Sin(A)));
				}
			}
			Loft(Group,Rings,LOD==0);
		}

		void Turn(FPolygonGroupID Group, FVector Base, int32 Steps, const TArray<FVector2D>& Profile)
		{
			TArray<FLoop> Rings;
			for (const FVector2D& P:Profile)
			{
				FLoop& R=Rings.AddDefaulted_GetRef();
				for (int32 J=0; J<Steps; ++J)
				{
					const double A=2.*UE_DOUBLE_PI*J/Steps;
					R.Add(Base+FVector(P.X*FMath::Cos(A),P.X*FMath::Sin(A),P.Y));
				}
			}
			Loft(Group,Rings);
		}

		void Chair(FPolygonGroupID Pad, FPolygonGroupID Steel, FPolygonGroupID Trim)
		{
			// The frame follows the back's lean. The exposed loop above the
			// cushion is the lifting handle on a stacking banquet chair.
			auto Back=[](double Y,double Z,double Depth=0.)
			{
				return FVector(-19.-.125*(Z-42)+.0035*Y*Y+Depth,Y,Z);
			};
			TArray<FLoop> Seat, Rest;
			auto Layer=[&](double Inset,double Z)
			{
				Seat.Add(Rounded(21.5-Inset,23.-Inset,Z+44.2,5.-Inset));
				FLoop& Rim=Rest.Add_GetRef(Rounded(15.8-Inset,19.5-Inset,Z*.75,5.5-Inset));
				for (FVector& P:Rim)
				{
					const double Y=-P.Y*(1.-.002*(P.X+15.8));
					P=Back(Y,69.+P.X-.005*Y*Y,P.Z);
				}
			};
			if (LOD<2) Layer(1.6,-3.7);
			Layer(0,-2.5);
			Layer(0,2.);
			if (LOD<2) Layer(1.8,3.4);
			if (LOD==0) Layer(3.,3.7);
			Loft(Pad,Seat);
			Loft(Pad,Rest);
			if (LOD<2)
			{
				Loft(Trim,{Rounded(20,22,39,4),Rounded(21,22.5,40.7,4)});
				Loft(Trim,{Rounded(21.58,23.08,45,5),Rounded(21.58,23.08,45.36,5)},false);
			}
			for (const double S:{-1.,1.})
			{
				const double Y=S*20.;
				const FVector Rear(-22.,Y,0), Front(20,Y,0);
				Rail(Steel,{Rear,Back(Y,41)},1.17);
				Rail(Steel,{Front,FVector(16,Y,43)},1.17);
				if (LOD<2) Rail(Steel,{{-19,Y,32},{17,Y,32}},.88);
				if (LOD==0)
				{
					for (FVector Foot:{Rear,Front})
						Turn(Trim,Foot,10,{{1.32,0},{1.42,.6},{1.34,2}});
				}
			}
			TArray<FVector> Handle={Back(-20,40),Back(-20,78)};
			const int32 Steps=LOD==0 ? 16 : LOD==1 ? 8 : 4;
			for (int32 J=0; J<=Steps; ++J)
			{
				const double A=J*UE_DOUBLE_PI/Steps;
				Handle.Add(Back(-20*FMath::Cos(A),80+10*FMath::Sin(A)));
			}
			Handle.Add(Back(20,78));
			Handle.Add(Back(20,40));
			Rail(Steel,Handle,1.16,FVector::ForwardVector);
			if (LOD==0) Rail(Steel,{{-20,-20,24},{-20,20,24}},.9,FVector::ForwardVector);
		}

		void Round(FPolygonGroupID Top,FPolygonGroupID Steel,FPolygonGroupID Cloth)
		{
			const int32 N=LOD==0 ? 144 : LOD==1 ? 72 : 36;
			// A short, pleated drop leaves room for the seated guests' knees.
			TArray<FLoop> Skirt;
			for (const double Drop : {1.,.95,.5,.1,0.})
			{
				if (LOD==2 && Drop>0. && Drop<1.) continue;
				FLoop& Rim=Skirt.AddDefaulted_GetRef();
				for (int32 J=0; J<N; ++J)
				{
					const double A=2.*UE_DOUBLE_PI*J/N;
					const double Wave=FMath::Sin(18*A+.55*FMath::Cos(5*A));
					const double R=76.8+Drop*(2.1+1.8*Wave+.6*FMath::Sin(9*A));
					Rim.Emplace(R*FMath::Cos(A),R*FMath::Sin(A),74.-Drop*(15.+.58*Wave));
				}
			}
			Loft(Cloth,Skirt,false);
			if (LOD==0) Turn(Top,FVector::ZeroVector,N,{{76.2,72.4},{77,73.8},{76.8,74.7},{76.,75.4},{74.,75.5}});
			else Turn(Top,FVector::ZeroVector,N,{{77,73},{76.,75.5}});
			Turn(Steel,FVector::ZeroVector,N/3,{{34,0},{34,1.6},{32,2.6},{8,5},{5,7},{5,68},{22,72.5}});
			// A shallow ceramic bowl keeps the center clear for sightlines.
			if (LOD<2)
			{
				Turn(Cloth,FVector::ZeroVector,N/2,{{8,75.5},{8,76.5},{11,77.5},{14,83.5},{13,83.5},{10,78.5},{7,77.8}});
				Turn(Top,FVector::ZeroVector,N/3,{{4,77.8},{4,84.3},{3.6,84.8}});
			}
		}

		void Desk(bool bShared,FPolygonGroupID Top,FPolygonGroupID Steel,FPolygonGroupID Edge)
		{
			const double X=bShared ? 45.5 : 24., Y=bShared ? 122. : 39.;
			Loft(Edge,{Rounded(X-.8,Y-.8,71,2.4),Rounded(X,Y,72,3.2),Rounded(X,Y,74.9,3.2)});
			Loft(Top,{Rounded(X,Y,74.9,3.2),Rounded(X-.6,Y-.6,75.5,2.6)});
			// Inset T-legs and a high stretcher keep the footwell unobstructed.
			const double Inset=Y-(bShared ? 8. : 6.);
			for (const double S:{-1.,1.})
			{
				const double T=S*Inset;
				Rail(Steel,{{0,T,2},{0,T,72}},2.6);
				Rail(Steel,{{-X+5,T,2},{X-5,T,2}},2.);
				if (LOD<2) Rail(Steel,{{-X+5,T,70},{X-5,T,70}},2.);
			}
			Rail(Steel,{{0,-Inset,68},{0,Inset,68}},2.,FVector::ForwardVector);
		}

		void Setting(FPolygonGroupID Porcelain,FPolygonGroupID Silver,FPolygonGroupID Linen)
		{
			const int32 N=LOD==0 ? 40 : LOD==1 ? 20 : 10;
			if (LOD==0)
			{
				Turn(Silver,FVector::ZeroVector,N,{{11,0},{14.8,.55},{14.8,.8},{11,.64}});
				Turn(Porcelain,FVector::ZeroVector,N,{{8.4,.64},{8.4,1.},{12.8,2.2},{13.2,2.55},{12,2.6},{9.,1.4},{8.,1.3}});
				Turn(Silver,{-18,-13,0},20,{{2.9,0},{3.4,9.8},{3.1,9.8},{2.55,1}});
				for (double Y:{-16.2,16.2})
				{
					Rail(Silver,{{-6,Y,.48},{10,Y,.48}},.48);
					Rail(Silver,{{-7,Y,.75},{-2,Y,.75}},.75);
				}
			}
			else
			{
				Turn(Porcelain,FVector::ZeroVector,N,{{11,0},{13,2.1}});
				// Preserve the height and silhouette of the glass across a table.
				Turn(Silver,{-18,-13,0},LOD==1?10:6,{{2.9,0},{3.4,9.8},{2.9,9.8},{2.55,1}});
				if(LOD==1)for(double Y:{-16.2,16.2})Rail(Silver,{{-6,Y,.5},{10,Y,.5}},.53);
			}
			Loft(Linen,{Rounded(8,3.8,1.36,.7),Rounded(8.2,4,2.6,.8),Rounded(8,3.8,2.8,.7)});
		}
	};

	// Keep one shared, full-detail mesh for the standard stage podium.
	// Only the visible geometry and paint are needed from the SketchUp document.
	#include "TSAVPodium.inl"
	static bool BuildPodium(UStaticMesh* Mesh)
	{
		FBuilder Builder(0);
		auto& Desc=Builder.Mesh;
		auto& Attr=Builder.Attributes;
		TArray<FVertexID> Points;
		Points.Reserve(UE_ARRAY_COUNT(PodiumPoints));
		for (const auto& P:PodiumPoints)
		{
			const auto Id=Desc.CreateVertex();
			Attr.GetVertexPositions()[Id]=FVector3f(P[0],P[1],P[2])*.001f;
			Points.Add(Id);
		}
		const FPolygonGroupID Groups[]={Builder.Surface(TEXT("Foot")),Builder.Surface(TEXT("Frame")),
			Builder.Surface(TEXT("Fastener")),Builder.Surface(TEXT("Top"))};
		for (const auto& Face:PodiumTriangles)
		{
			const auto Positions=Attr.GetVertexPositions();
			const auto A=Positions[Points[Face[0]]];
			const auto U=Positions[Points[Face[1]]]-A;
			const auto V=Positions[Points[Face[2]]]-A;
			const auto N=FVector3f::CrossProduct(V,U).GetSafeNormal();
			if (N.IsNearlyZero()) continue;
			FVertexInstanceID Corners[3];
			for (int32 I=0;I<3;++I)
			{
				const auto Id=Points[Face[I]];
				const auto Corner=Desc.CreateVertexInstance(Id);
				Corners[I]=Corner;
				Attr.GetVertexInstanceNormals()[Corner]=N;
				Attr.GetVertexInstanceTangents()[Corner]=U.GetSafeNormal();
				Attr.GetVertexInstanceBinormalSigns()[Corner]=1;
				const auto P=Positions[Id];
				Attr.GetVertexInstanceUVs().Set(Corner,0,FVector2f(P.X*.01f,P.Y*.01f));
			}
			Desc.CreateTriangle(Groups[Face[3]],Corners);
		}
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild=true;
		Params.bCommitMeshDescription=false;
		Params.bMarkPackageDirty=false;
		Params.bBuildSimpleCollision=true;
		return Mesh->BuildFromMeshDescriptions({&Desc},Params);
	}

	UStaticMesh* Model(EModel Kind)
	{
		static TWeakObjectPtr<UStaticMesh> Cache[int32(EModel::Count)];
		auto& Slot=Cache[int32(Kind)];
		if (Slot.IsValid()) return Slot.Get();
		auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
		if (!Base) return nullptr;
		auto* Mesh=NewObject<UStaticMesh>(GetTransientPackage());
		FBuilder NearView(0), Medium(1), Distant(2);
		const bool bChair=Kind==EModel::Chair;
		const bool bSetting=Kind==EModel::Setting;
		const bool bRound=Kind==EModel::Round;
		auto Finish=[&](FName Name, FColor Color, float Roughness, float Fill)
		{
			auto* Material=UMaterialInstanceDynamic::Create(Base,Mesh);
			Material->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Color));
			Material->SetScalarParameterValue(TEXT("Roughness"),Roughness);
			Material->SetScalarParameterValue(TEXT("Fill"),Fill);
			FStaticMaterial Surface(Material,Name);
			Surface.UVChannelData.bInitialized=true;
			Surface.UVChannelData.LocalUVDensities[0]=100;
			Mesh->GetStaticMaterials().Add(Surface);
		};
		if (Kind==EModel::Podium)
		{
			Finish(TEXT("Foot"),FColor(30,30,30),.62f,.2f);
			Finish(TEXT("Frame"),FColor(198,198,198),.32f,.22f);
			Finish(TEXT("Fastener"),FColor(169,175,182),.34f,.2f);
			Finish(TEXT("Top"),FColor(128,128,128),.48f,.2f);
			if (!BuildPodium(Mesh)) return nullptr;
			Slot=Mesh;
			return Mesh;
		}
		Finish(TEXT("Surface"),bChair ? FColor(64,86,108) : bSetting ? FColor(248,245,233) :
			bRound ? FColor(206,202,192) : FColor(172,148,117),bSetting ? .24f : .78f,bChair ? .42f : .2f);
		Finish(TEXT("Frame"),bSetting ? FColor(171,185,188) : FColor(126,135,146),.32f,.26f);
		Finish(TEXT("Detail"),bRound ? FColor(150,155,161) : bSetting ? FColor(50,85,99) : FColor(35,43,54),.65f,.24f);
		for (FBuilder* Builder:{&NearView,&Medium,&Distant})
		{
			const auto Main=Builder->Surface(TEXT("Surface"));
			const auto Frame=Builder->Surface(TEXT("Frame"));
			const auto Detail=Builder->Surface(TEXT("Detail"));
			if (bChair) Builder->Chair(Main,Frame,Detail);
			else if (bRound) Builder->Round(Main,Frame,Detail);
			else if (bSetting) Builder->Setting(Main,Frame,Detail);
			else Builder->Desk(Kind==EModel::Communal,Main,Frame,Detail);
		}
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild=true;
		Params.bCommitMeshDescription=false;
		Params.bMarkPackageDirty=false;
		Params.bBuildSimpleCollision=!bSetting;
		if (!Mesh->BuildFromMeshDescriptions({&NearView.Mesh,&Medium.Mesh,&Distant.Mesh},Params)) return nullptr;
		// Fast builds default to 75% of screen height for LOD1, much too
		// early for furniture. Smaller place settings transition at table distance.
		Mesh->GetRenderData()->ScreenSize[1].Default=bSetting?.074f:.18f;
		Mesh->GetRenderData()->ScreenSize[2].Default=bSetting?.026f:.052f;
		Slot=Mesh;
		return Mesh;
	}
}
