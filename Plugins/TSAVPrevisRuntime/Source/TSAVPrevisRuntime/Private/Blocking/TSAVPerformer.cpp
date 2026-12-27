// Copyright TSAV. All Rights Reserved.
#include "Blocking/TSAVPerformer.h"

#include "EngineUtils.h"
#include "Imports/TSAVModel.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVSceneGenerator.h"
#include "Stage/TSAVStage.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVPerformer)

namespace TSAVBlockingStage
{
	// Sample the actual configured deck and tread heights, independently of
	// visibility tracing. Gaps between modular panels should never catch a foot.
	static double Platform(const FVector& Point,const FTSAVStageSpec& Spec)
	{
		if (FMath::Abs(Point.X)<=Spec.Depth*.5 && FMath::Abs(Point.Y)<=Spec.Width*.5) return Spec.Height;
		for (int32 I=0; I<Spec.StairCount; ++I)
		{
			const int32 Edge=Spec.Edge(I);
			const bool AlongY=Edge==0 || Edge==3;
			const double Width=AlongY?Spec.Width:Spec.Depth;
			const double Offset=(Width-Spec.StairWidth)*(Spec.Percent(I)*.01-.5);
			const double Outside=(Edge<2?-1.:1.)*(AlongY?Point.X:Point.Y)-(AlongY?Spec.Depth:Spec.Width)*.5;
			if (Outside<0. || Outside>=Spec.Steps*FTSAVStagePlan::TreadCm ||
				FMath::Abs((AlongY?Point.Y:Point.X)-Offset)>Spec.StairWidth*.5) continue;
			const int32 Step=1+FMath::FloorToInt(Outside/FTSAVStagePlan::TreadCm);
			return Spec.Height*(1.-double(Step)/(Spec.Steps+1));
		}
		return 0.;
	}

	struct FGround
	{
		FTransform Room=FTransform::Identity;
		FVector Bounds=FVector::ZeroVector;
		TArray<TPair<FTransform,FTSAVStageSpec>,TInlineAllocator<4>> Decks;
		struct FSlab
		{
			FTransform Frame;
			FVector Size;
			int32 Steps;
		};
		TArray<FSlab,TInlineAllocator<6>> Slabs;
		struct FProp
		{
			FTransform Frame;
			FVector HalfWidth;
		};
		TArray<FProp,TInlineAllocator<4>> Props;

		void UseRoom(const FTransform& Frame,const FVector& Size)
		{
			if (Bounds.X*Bounds.Y<Size.X*Size.Y) {Room=Frame; Bounds=Size;}
		}

		explicit FGround(UWorld* World)
		{
			if (!World) return;
			for (TActorIterator<ATSAVStage> It(World); It; ++It)
				if (!It->IsHidden()) Decks.Emplace(It->GetActorTransform(),It->GetSpec());
			for (TActorIterator<ATSAVModel> It(World); It; ++It)
			{
				if (It->IsHidden()) continue;
				if (It->GetSpec().bStage) Slabs.Add({It->GetActorTransform(),It->GetSpec().SizeCm(),1});
				else UseRoom(It->GetInteriorFrame(),It->GetSpec().InteriorSizeCm());
			}
			for (TActorIterator<ATSAVSceneGenerator> It(World); It; ++It)
			{
				const auto& S=It->Settings;
				if (It->IsHidden() || (S.Kind!=ETSAVScenicKind::Stage && S.Kind!=ETSAVScenicKind::Stairs)) continue;
				Slabs.Add({It->GetActorTransform(),FVector(S.Width,S.Depth,S.Height),S.Kind==ETSAVScenicKind::Stairs?S.Columns:1});
			}
			for (TActorIterator<ATSAVEventScenery> It(World); It; ++It)
			{
				if (It->IsHidden()) continue;
				const auto& S=It->GetSettings();
				const FTransform& Frame=It->GetActorTransform();
				const FVector Size(S.Depth,S.Width,S.Height);
				switch (S.Kind)
				{
				case ETSAVEventPiece::Room:
				case ETSAVEventPiece::Outdoor: UseRoom(Frame,Size); break;
				case ETSAVEventPiece::Lectern:
					// The plinth is 48 by 59 cm. Reserve another 22 cm for shoulders.
					Props.Add({Frame,FVector(46.,52.,118.)});
					break;
				case ETSAVEventPiece::Band:
					Props.Add({FTransform(FVector(19,0,0))*Frame,FVector(93.,125.,130.)});
					break;
				case ETSAVEventPiece::ControlDesk:
				{
					const auto& FOH=It->GetFOHSpec();
					if (FOH.bEnabled)
					{
						const FTransform Offset(FVector(FTSAVFOHStage::FrontX-FOH.Depth*.5,0,0));
						Decks.Emplace(Offset*Frame,FOH.StageSpec());
					}
					break;
				}
				case ETSAVEventPiece::CameraRiser: Slabs.Add({Frame,Size,1}); break;
				case ETSAVEventPiece::OperatorDeck:
				{
					Slabs.Add({Frame,Size,1});
					const int32 Steps=FTSAVEventVideo::StairSteps(S.Height);
					const double Run=Steps*FTSAVEventVideo::Tread;
					const FVector Out=S.Columns==1?FVector(-1,0,0):FVector(0,S.Columns==2?-1:1,0);
					const double Edge=S.Columns==1?S.Depth*.5:S.Width*.5;
					const FTransform Offset(FRotator(0,Out.Rotation().Yaw+90.,0),Out*(Edge+Run*.5));
					Slabs.Add({Offset*Frame,FVector(FTSAVEventVideo::StairWidth,Run,S.Height*Steps/(Steps+1)),Steps});
					break;
				}
				default: break;
				}
			}
		}

		bool Clear(const FVector& Point) const
		{
			for (const auto& Prop : Props)
			{
				const FVector P=Prop.Frame.InverseTransformPosition(Point);
				if (P.Z<Prop.HalfWidth.Z && P.Z>-165. &&
					FMath::Abs(P.X)<Prop.HalfWidth.X && FMath::Abs(P.Y)<Prop.HalfWidth.Y) return false;
			}
			return true;
		}

		bool CanStep(const FVector& A,const FVector& B) const
		{
			// A prop can be moved after recording. Always allow walking back out.
			if (!Clear(B) && Clear(A)) return false;
			const double Rise=FMath::Abs(A.Z-B.Z);
			if (Rise<=26.) return true;
			// Require the configured flights when available. A platform without
			// stairs still needs to be reachable while planning its entrances.
			for (const auto& Deck : Decks)
			{
				const auto& S=Deck.Value;
				if (!S.StairCount) continue;
				const double Step=S.Height*FMath::Abs(Deck.Key.GetScale3D().Z)/(S.Steps+1);
				if (Rise<=Step+1.) continue;
				if (Platform(Deck.Key.InverseTransformPosition(A),S)>0. ||
					Platform(Deck.Key.InverseTransformPosition(B),S)>0.) return false;
			}
			return true;
		}

		FVector Sample(FVector P) const
		{
			FVector RoomP=Room.InverseTransformPosition(P);
			if (Bounds.X>0 && Bounds.Y>0)
			{
				const double X=FMath::Max(0.,Bounds.X*.5-22.), Y=FMath::Max(0.,Bounds.Y*.5-22.);
				RoomP.X=FMath::Clamp(RoomP.X,-X,X);
				RoomP.Y=FMath::Clamp(RoomP.Y,-Y,Y);
			}
			RoomP.Z=0.;
			P=Room.TransformPosition(RoomP);
			for (const auto& Deck : Decks)
			{
				FVector Local=Deck.Key.InverseTransformPosition(P);
				Local.Z=Platform(Local,Deck.Value);
				if (Local.Z>0.) P.Z=FMath::Max(P.Z,Deck.Key.TransformPosition(Local).Z);
			}
			for (const FSlab& Slab : Slabs)
			{
				FVector Local=Slab.Frame.InverseTransformPosition(P);
				if (FMath::Abs(Local.X)>Slab.Size.X*.5 || FMath::Abs(Local.Y)>Slab.Size.Y*.5 || Slab.Steps<1) continue;
				const int32 Step=FMath::Min(Slab.Steps,1+FMath::FloorToInt((Local.Y/Slab.Size.Y+.5)*Slab.Steps));
				Local.Z=Slab.Size.Z*Step/Slab.Steps;
				P.Z=FMath::Max(P.Z,Slab.Frame.TransformPosition(Local).Z);
			}
			return P;
		}
	};
}

double ATSAVPerformer::StartingYaw(UWorld* World)
{
	FTransform Frame;
	FVector Size;
	return FTSAVStagePlan::FindLargest(World,Frame,Size)?Frame.TransformVector(-FVector::RightVector).Rotation().Yaw:180.;
}

FVector ATSAVPerformer::StartingSpot(UWorld* World,int32 Index)
{
	FTransform Frame;
	FVector Size;
	const bool bStage=FTSAVStagePlan::FindLargest(World,Frame,Size);
	const TSAVBlockingStage::FGround Ground(World);
	if (!bStage)
	{
		Frame=FTransform(Ground.Room.GetRotation()*FRotator(0,-90.,0).Quaternion(),Ground.Room.GetLocation());
		Size=FVector(840,420,0);
	}
	// Try center stage, alternating sides and rows. Keep an entrance clear
	// downstage, and avoid a performer who has already moved to a new mark.
	const int32 Pairs=FMath::Max(0,FMath::FloorToInt((Size.X*.5-32.)/90.));
	auto Alternate=[](int32 N){return (N%2?-1.:1.)*((N+1)/2);};
	int32 Eligible=0;
	FVector Spot=Frame.GetLocation();
	for (int32 Slot=0; Slot<Index+256; ++Slot)
	{
		const double X=Alternate(Slot%(2*Pairs+1))*90.;
		const double Y=-Alternate(Slot/(2*Pairs+1))*82.;
		Spot=Ground.Sample(Frame.TransformPosition(FVector(X,Y,Size.Z)));
		if (!Ground.Clear(Spot) || !Ground.Clear(Spot-Frame.TransformVector(FVector(0,80,0)))) continue;
		if (Eligible++<Index) continue;
		bool Occupied=false;
		if (World)
			for (TActorIterator<ATSAVPerformer> It(World); It; ++It)
				if (FVector::DistSquared(Spot,It->GetActorLocation())<60.*60.) {Occupied=true;break;}
		if (!Occupied) break;
	}
	return Spot;
}

FVector ATSAVPerformer::MoveOnStage(UWorld* World,const FVector& Previous,const FVector& Desired)
{
	const TSAVBlockingStage::FGround Ground(World);
	const FVector Delta=Desired-Previous;
	const int32 Count=FMath::Clamp(FMath::CeilToInt(Delta.Size2D()/14.),1,96);
	const FVector Step=Delta/Count;
	FVector P=Ground.Sample(Previous);
	for (int32 I=0; I<Count; ++I)
	{
		const FVector Q=Ground.Sample(P+Step);
		if (Ground.CanStep(P,Q)) P=Q;
		else
		{
			// Slide along a tall deck until the performer reaches a flight of stairs.
			const FVector A=Ground.Sample(P+FVector(Step.X,0,0));
			const FVector B=Ground.Sample(P+FVector(0,Step.Y,0));
			if (FMath::Abs(Step.X)>UE_SMALL_NUMBER && Ground.CanStep(P,A)) P=A;
			else if (Ground.CanStep(P,B)) P=B;
		}
	}
	return P;
}

FLinearColor ATSAVPerformer::TrackColor(int32 ColorIndex)
{
	static const FColor Wardrobe[]={FColor(45,224,194),FColor(255,152,68),FColor(180,148,255),FColor(78,185,255),
		FColor(252,105,100),FColor(165,221,83),FColor(238,116,193),FColor(244,200,83)};
	return FLinearColor::FromSRGBColor(Wardrobe[uint32(ColorIndex)%UE_ARRAY_COUNT(Wardrobe)]);
}

/** Bind once in each joint's local coordinates. Scrubbing rebuilds only the
 *  pose from stride distance, without accumulating a frame-dependent phase. */
struct FTSAVPerformerRig
{
	FVector Grip=FVector::ZeroVector;
	enum { Pelvis, Torso, Head, Leg, Shin, Foot, Sleeve, Cuff, SideBones=5, BoneCount=Leg+2*SideBones };
	enum { Skin, Hair, Jacket, Trousers, Leather, Shirt, Materials };
	struct FRing
	{
		double Z, RadiusX, RadiusY, X=0., Y=0.;
		FVector Point(double C,double S) const { return FVector(X+C*RadiusX,Y+S*RadiusY,Z); }
	};
	struct FSection
	{
		TArray<FVector> Bind,Normal,Points,Normals;
		TArray<int32> Joints,Indices;

		void Shape(int32 Joint,std::initializer_list<FRing> Rings,int32 Count=14)
		{
			const FRing* R=Rings.begin();
			const int32 Last=int32(Rings.size())-1;
			for (int32 I=0; I<=Last; ++I)
			{
				const int32 Start=Bind.Num();
				for (int32 J=0; J<Count; ++J)
				{
					const double Angle=UE_DOUBLE_TWO_PI*J/Count;
					const double C=FMath::Cos(Angle),S=FMath::Sin(Angle);
					const FVector Tangent(-S*R[I].RadiusX,C*R[I].RadiusY,0);
					const FVector Along=R[FMath::Min(Last,I+1)].Point(C,S)-R[FMath::Max(0,I-1)].Point(C,S);
					Bind.Add(R[I].Point(C,S));
					Joints.Add(Joint);
					Normal.Add((Tangent^Along).GetSafeNormal());
					const int32 A=Start+J, B=Start+(J+1)%Count;
					if (I) Indices.Append({A-Count,A,B-Count,B-Count,A,B});
					if (J>=2 && I==0) Indices.Append({Start,A-1,A});
					if (J>=2 && I==Last) Indices.Append({Start,A,A-1});
				}
			}
		}

		void Detail(int32 Joint,FVector Center,FVector Radius)
		{
			const double X=Center.X,Y=Center.Y,Z=Center.Z,A=Radius.X,B=Radius.Y,H=Radius.Z;
			Shape(Joint,{{Z-H,.05,.05,X,Y},{Z-H*.68,A*.76,B*.76,X,Y},{Z,A,B,X,Y},
				{Z+H*.68,A*.76,B*.76,X,Y},{Z+H,.05,.05,X,Y}},8);
		}
	};
	FSection Mesh[Materials];
	FTransform Bones[BoneCount];
	int32 CurrentColor=INDEX_NONE;
	bool bBuilt=false;
	bool bWalking=false;
	double LastStride=0.,LastWeight=0.;
	FVector LastDirection=FVector::ZeroVector;

	FTSAVPerformerRig()
	{
		// Soft tailored shoulders, ribbed cuffs and hem, contrasting crew collar.
		Mesh[Trousers].Shape(Pelvis,{{-7,7,12},{-5,11,16.5},{1,12,17.5},{7,11.5,16.7},{10,10,15}});
		Mesh[Jacket].Shape(Torso,{{5,11.8,17},{8,12.5,18},{14,12.5,17.2},{23,12.1,17},
			{34,13.3,19,.6},{42,12.9,22,.25},{47,10.8,23},{51,8.6,18},{54,7.5,9.5,1}},22);
		Mesh[Leather].Shape(Torso,{{5,12.2,17.3},{6.8,12.5,17.9}});
		Mesh[Shirt].Shape(Torso,{{51,9,10,1},{53.7,8.5,9.3,1},{55,7,7.6,1.3}});
		Mesh[Skin].Shape(Torso,{{52,6.5,6.7,1},{56,5.7,6,1.4},{63,6.3,6.5,2}});
		// Chin, jaw, cheekbones and forehead with shaped nape, brows and ears.
		Mesh[Skin].Shape(Head,{{-11.2,2.7,3.7,5.7},{-10,6.1,6,3},{-6,8.2,7.4,1},
			{-1,9.7,8.6,.2},{3,9.8,8.7,0},{7,9,8.2,-.5},{10,6.1,6.3,-1},{11,3.5,4,-1}},24);
		Mesh[Hair].Shape(Head,{{-8,1.7,5.1,-5.7},{-4,4.7,7.3,-4.8},{2,8.4,9.2,-1.9},
			{5.5,10.5,9.4,-.3},{8.3,10.4,8.9,.1},{10.8,8.9,7.7,.3,-.5},{12.8,5.5,5,1,-1},{13.6,2.5,2,1,-1}},22);
		Mesh[Skin].Shape(Head,{{-3,1.3,1.5,9.9},{-2,1.7,1.4,10.4},{1.9,.85,1,9.2}},8);
		Mesh[Hair].Detail(Head,FVector(9.35,0,-6.3),FVector(.3,2,.23));
		for (int32 I=0; I<2; ++I)
		{
			const double S=I?1.:-1.;
			const int32 B=I*SideBones;
			Mesh[Skin].Detail(Head,FVector(-.1,S*8.6,-1.2),FVector(1.5,1.25,2.95));
			Mesh[Hair].Detail(Head,FVector(9.25,S*3.35,.2),FVector(.44,1.02,.48));
			Mesh[Hair].Detail(Head,FVector(9,S*3.45,2.05),FVector(.6,1.9,.38));
			Mesh[Trousers].Shape(Leg+B,{{-48,4.5,4.5},{-45,6.4,6.1},{-42,6.8,6.3},
				{-34,7.6,6.9},{-18,9.6,8.4},{-7,10.7,9.1},{1,10.9,8.6},{6,7.8,7}});
			Mesh[Trousers].Shape(Shin+B,{{-44,5.9,5.3},{-42,6.4,5.6},{-38,5.8,5.4},
				{-26,6.3,5.7,-.75},{-13,7.1,6.4,-1},{-4,6.7,6.4},{1,6.4,6.3},{4,4.8,5.1}});
			Mesh[Shirt].Shape(Foot+B,{{0,13.2,5.5,6},{1.1,14,5.9,6},{2.4,14.2,6.1,6}},18);
			Mesh[Leather].Shape(Foot+B,{{2.3,14.1,6.1,6},{4.5,13.8,6.1,6},{6,12.6,5.9,5.3},
				{8,8.2,5.6,1},{11,6.5,5.5,0}},18);
			Mesh[Jacket].Shape(Sleeve+B,{{-34,4.7,4.7},{-31,5.8,5.4},{-28,5.3,5.5},{-10,6.4,6.4},
				{-3,6.5,6.9},{2,6.4,6.5},{5,4.7,4.4},{6.5,1.5,1.5}});
			Mesh[Jacket].Shape(Cuff+B,{{-24.5,4.2,4},{-22,4.8,4.2},{-12,5.2,4.8},{-5,5.9,5.6},{0,5.7,5.4},{3,4.5,4.4}});
			Mesh[Shirt].Shape(Cuff+B,{{-26,4,3.7},{-24,4.4,4.1}});
			Mesh[Skin].Shape(Cuff+B,{{-40,1.9,1.1,-.3,-S*1.6},{-38,3,1.7,0,-S*1.7},
				{-33,4,2.2,0,-S*.45},{-29,3.7,2.6},{-25,3,2.6},{-22,3.4,3}});
			Mesh[Skin].Detail(Cuff+B,FVector(3.3,-S*1.4,-31.4),FVector(1.65,1.47,4.1));
		}
	}

	void Dress(UProceduralMeshComponent* Figure,int32 ColorIndex)
	{
		static const FColor SkinTones[]={FColor(213,151,116),FColor(146,90,67),FColor(231,179,145),FColor(185,121,85)};
		const FLinearColor Palette[]={FLinearColor::FromSRGBColor(SkinTones[uint32(ColorIndex)%4]),
			FLinearColor::FromSRGBColor(FColor(52,36,32)),ATSAVPerformer::TrackColor(ColorIndex),
			FLinearColor::FromSRGBColor(FColor(41,57,81)),FLinearColor::FromSRGBColor(FColor(25,30,39)),
			FLinearColor::FromSRGBColor(FColor(218,227,234))};
		auto* Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
		if (!Material) return;
		for (int32 I=0; I<Materials; ++I)
		{
			if (auto* Mid=Figure->CreateDynamicMaterialInstance(I,Material))
			{
				Mid->SetVectorParameterValue(TEXT("Color"),Palette[I]);
				Mid->SetScalarParameterValue(TEXT("Fill"),I==Jacket?.34f:.28f);
			}
		}
		CurrentColor=ColorIndex;
	}

	void Animate(double Distance,double Weight,const FVector& Direction)
	{
		// A complete walk cycle is two steps. Move the planted foot backwards
		// by exactly the distance travelled, then ease it forward on the swing.
		// A fixed spatial phase stops the legs skipping mid-step during turns.
		constexpr double Stride=128.;
		const double Cycle=Distance/Stride-FMath::FloorToDouble(Distance/Stride);
		const double Phase=UE_DOUBLE_TWO_PI*Cycle;
		const double Swing=FMath::Cos(Phase)*Weight;
		const FVector Waist(0,-FMath::Sin(Phase)*1.9*Weight,94.-5.6*Swing*Swing);
		Bones[Pelvis]=FTransform(FRotator(0,-6.*Swing*Direction.X,0),Waist);
		Bones[Torso]=FTransform(FRotator(-3.*Weight*Direction.X,7.*Swing*Direction.X,2.*Swing),Waist);
		Bones[Head]=FTransform(FRotator(0,2.*Swing,0),Bones[Torso].TransformPosition(FVector(2.5,0,69)));
		auto Segment=[&](int32 Joint,FVector A,FVector B)
		{
			Bones[Joint]=FTransform(FQuat::FindBetweenNormals(-FVector::UpVector,(B-A).GetSafeNormal()),A);
		};
		for (int32 I=0; I<2; ++I)
		{
			const int32 B=I*SideBones;
			const double S=I?1.:-1.;
			const double T=FMath::Fmod(Cycle+I*.5,1.)*2.;
			const double Lift=T<1.?0.:FMath::Sin((T-1.)*UE_DOUBLE_PI)*Weight;
			const double Forward=T<1.?1.-2.*T:-FMath::Cos((T-1.)*UE_DOUBLE_PI);
			const FVector Hip=Bones[Pelvis].TransformPosition(FVector(0,S*8.8,0));
			FVector Sole=FVector(-.5,S*10,11.*Lift)+Direction*(Forward*Weight*Stride*.25);
			// Keep the toes apart on lateral steps instead of crossing the ankles.
			Sole.Y=S*10.+Direction.Y*Forward*Weight*10.+S*Weight*FMath::Abs(Direction.Y)*7.;
			const FVector Ankle=Sole+FVector(0,0,8);
			const FVector Axis=(Ankle-Hip).GetSafeNormal();
			const FVector Bend=(FVector::ForwardVector-Axis*Axis.X).GetSafeNormal();
			const double Reach=FVector::Distance(Ankle,Hip);
			const double Projected=(Reach*Reach+44.*44.-43.*43.)/(2.*Reach);
			const FVector Knee=Hip+Axis*Projected+Bend*FMath::Sqrt(FMath::Max(0.,44.*44.-Projected*Projected));
			Segment(Leg+B,Hip,Knee);
			Segment(Shin+B,Knee,Ankle);
			Bones[Foot+B]=FTransform(FRotator(-18.*Lift,S*6.,0),Sole);

			const FVector Shoulder=Bones[Torso].TransformPosition(FVector(0,S*19.8,43.5));
			const double Arm=-S*Swing*Direction.X;
			const double ElbowX=-5.+10.*Arm;
			const FVector Elbow=Shoulder+FVector(ElbowX,S*(5.+Weight*1.5),-FMath::Sqrt(30.*30.-ElbowX*ElbowX));
			const double WristX=7.+10.*Arm;
			const FVector Wrist=Elbow+FVector(WristX,-S*1.5,-FMath::Sqrt(26.*26.-WristX*WristX));
			Segment(Sleeve+B,Shoulder,Elbow);
			Segment(Cuff+B,Elbow,Wrist);
			if(I==1)Grip=Wrist+(Wrist-Elbow).GetSafeNormal()*5.;
		}
	}

	void Apply(UProceduralMeshComponent* Figure,double Distance,double Weight,int32 ColorIndex,const FVector& Direction)
	{
		if (bBuilt && CurrentColor!=ColorIndex) Dress(Figure,ColorIndex);
		const bool Walking=Weight>.001;
		if (bBuilt && Walking==bWalking &&
			(!Walking || (LastStride==Distance && LastWeight==Weight && LastDirection.Equals(Direction)))) return;
		bWalking=Walking;
		LastStride=Distance;
		LastWeight=Weight;
		LastDirection=Direction;
		Animate(Distance,Weight,Direction);
		for (int32 I=0; I<Materials; ++I)
		{
			auto& Part=Mesh[I];
			Part.Points.SetNumUninitialized(Part.Bind.Num());
			Part.Normals.SetNumUninitialized(Part.Bind.Num());
			for (int32 V=0; V<Part.Bind.Num(); ++V)
			{
				const FTransform& Joint=Bones[Part.Joints[V]];
				Part.Points[V]=Joint.TransformPosition(Part.Bind[V]);
				Part.Normals[V]=Joint.TransformVector(Part.Normal[V]);
			}
			if (bBuilt) Figure->UpdateMeshSection(I,Part.Points,Part.Normals,{},{},{});
			else Figure->CreateMeshSection(I,Part.Points,Part.Indices,Part.Normals,{},{},{},false);
		}
		if (!bBuilt) Dress(Figure,ColorIndex);
		bBuilt=true;
	}
};

ATSAVPerformer::ATSAVPerformer()
{
	PrimaryActorTick.bCanEverTick=false;
	Figure=CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Performer"));
	SetRootComponent(Figure);
	Figure->SetMobility(EComponentMobility::Movable);
	Figure->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Figure->SetGenerateOverlapEvents(false);
	Figure->SetCanEverAffectNavigation(false);
	Figure->SetCastShadow(true);
	SetActorEnableCollision(false);
}

FVector ATSAVPerformer::RightHand() const
{
	return GetActorTransform().TransformPosition(Rig?Rig->Grip:FVector(4,26,88));
}

void ATSAVPerformer::Pose(const FVector& Feet,double Yaw,double StrideCm,double WalkWeight,int32 ColorIndex,
	const FVector& TravelDirection)
{
	const FRotator Facing(0,Yaw,0);
	SetActorLocationAndRotation(Feet,Facing,false,nullptr,ETeleportType::TeleportPhysics);
	if (!Rig) Rig=MakeShared<FTSAVPerformerRig>();
	const FVector Local=Facing.UnrotateVector(TravelDirection).GetSafeNormal2D();
	Rig->Apply(Figure,StrideCm,FMath::Clamp(WalkWeight,0.,1.),ColorIndex,Local.IsNearlyZero()?FVector::ForwardVector:Local);
}
