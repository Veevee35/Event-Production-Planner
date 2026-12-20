// Copyright TSAV. All Rights Reserved.

#include "TSAVLEDWall.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Dom/JsonObject.h"

namespace TSAVLEDWall::Towers
{
	// XTF-FT8045. Fantek FT Series manual, 2025, page 37.
	// Dimensions in cm. Detail shapes and header connections are illustrative.
	// No capacity can be inferred from this model or the number of supports.
	constexpr double MaxHeight = 800.;
	constexpr double FoldedHeight = 200.;
	constexpr double ForkLength = 94.5;
	constexpr double HalfStance = 108.5;
	constexpr double StanceDepth = 167.4;
	constexpr int32 Sections = 6;

	// Full size F34 header, using the same metric sections and stock keys as
	// TSAVF34Catalog. TSAVLEDTools is the lower module and cannot import it.
	// https://www.globaltruss.com/trussing/f34-square-truss/straight-segments-2
	struct FSection { const TCHAR* SKU; double Length; double Mass; };
	static TArray<FSection> SectionsFor(double Width)
	{
		static constexpr FSection Standard[] = {
			{TEXT("SQ-4116"),400,23.15}, {TEXT("SQ-4115"),350,20.43}, {TEXT("SQ-4114"),300,18.16},
			{TEXT("SQ-4112-275"),275,16.8}, {TEXT("SQ-4113"),250,15.44}, {TEXT("SQ-4112-225"),225,13.62},
			{TEXT("SQ-4112"),200,13.17}, {TEXT("SQ-4111-175"),175,11.35}, {TEXT("SQ-4111"),150,10.44},
			{TEXT("SQ-4111-1250"),125,9.08}, {TEXT("SQ-4110"),100,8.17},
			{TEXT("SQ-4110-75"),75,6.36}, {TEXT("SQ-4109"),50,5.45}
		};
		TArray<FSection> Result;
		if (Width<=0 || Width>50000) return Result;
		int32 Remaining=FMath::Max(2,FMath::CeilToInt(Width/25.-.00001))*25;
		while (Remaining>0)
		{
			for (const auto& Item : Standard)
				if (Item.Length<=Remaining && Item.Length!=Remaining-25)
				{
					Result.Add(Item);
					Remaining-=int32(Item.Length);
					break;
				}
		}
		return Result;
	}

	struct FPreview
	{
		FVector Origin;
		TArray<FTransform> Frame, Trim, Hardware, Rollers;

		void Box(FVector Center, FVector Size, bool bRed = false)
		{
			(bRed ? Trim : Frame).Emplace(FQuat::Identity, Origin + Center, Size / 100.);
		}

		void Beam(FVector A, FVector B, double Width, double Height)
		{
			const FVector D = B - A;
			Frame.Emplace(D.Rotation().Quaternion(), Origin + (A + B) / 2., FVector(D.Size(), Width, Height) / 100.);
		}

		void Round(FVector A, FVector B, double Diameter, bool bBlack = false)
		{
			const FVector D = B - A;
			(bBlack ? Rollers : Hardware).Emplace(FQuat::FindBetweenNormals(FVector::UpVector, D.GetSafeNormal()),
				Origin + (A + B) / 2., FVector(Diameter, Diameter, D.Size()) / 100.);
		}

		void BuildTower(FVector Location, double Lift)
		{
			Origin = Location;
			// Rolling chassis and four splayed legs with screw jacks.
			Box({-95,0,18}, {60,78,8});
			Box({-95,0,24}, {52,46,5});
			for (const double Side : {-1., 1.})
			{
				for (const bool bFront : {false, true})
				{
					const double WheelX = bFront ? -74. : -116.;
					const double WheelY = Side * 31.;
					Box({WheelX,WheelY,12}, {13,9,6});
					Round({WheelX,WheelY-2.5,8}, {WheelX,WheelY+2.5,8}, 12, true);
					Round({WheelX,WheelY-3,8}, {WheelX,WheelY+3,8}, 4);
					const double X = -145. + (bFront ? StanceDepth - 7. : 7.);
					const double Y = Side * (bFront ? HalfStance - 7. : 79.);
					const FVector Jack(X,Y,18.);
					Beam({WheelX,Side*28.,18}, Jack, 8, 9);
					Box(Jack, {11,11,11});
					Round({X,Y,0}, {X,Y,3}, 14, true);
					Round({X,Y,3}, {X,Y,35}, 3);
					Round({X-8,Y,35}, {X+8,Y,35}, 2);
					Box({X,Y,25}, {5,5,3}, true);
					if (bFront)
					{
						Beam({-108,Side*13.,122}, {-15,Y*.77,19}, 4.8, 4.8);
						Box({-108,Side*13.,122}, {6,6,6}, true);
					}
				}
			}

			// Sliding profiles overlap as the carriage rises. Show a lock and
			// a cable sheave for each extrusion, even when the lift is folded.
			const double Rise = (FMath::Clamp(Lift, FoldedHeight, MaxHeight) - FoldedHeight) / (Sections - 1);
			for (int32 I = 0; I < Sections; ++I)
			{
				const double X = -113. + 8.2*I;
				const double Top = FoldedHeight + I * Rise;
				const double Bottom = Top - 175.;
				Box({X,0,Top-89.}, {8.,19.,172.});
				for (const double S : {-1.,1.})
				{
					Box({X,S*10.,Top-89.}, {9.,2.,172.});
					Round({X,S*11.1,Bottom+2}, {X,S*11.1,Top-6}, .7);
					Box({X,S*11.8,Top-16}, {4.,2.,6.}, true);
				}
				Round({X,-5,Top-3.5}, {X,5,Top-3.5}, 7, true);
				Box({X,0,Top-9.}, {9,24,5});
			}

			// Rear hand winch, cable and crank.
			Box({-122,0,95}, {12,25,24});
			Round({-130,-11,96}, {-130,11,96}, 16);
			Round({-130,-13,96}, {-130,-11,96}, 21, true);
			Round({-130,11,96}, {-130,13,96}, 21, true);
			Round({-124,0,98}, {-115,0,197}, .6);
			Beam({-130,15,96}, {-138,15,114}, 3, 3);
			Round({-138,15,114}, {-138,29,114}, 4, true);

			// Front-loading carriage with twin forks.
			Box({-66,0,Lift-13}, {7,52,24});
			for (const double Side : {-1.,1.})
			{
				Box({-65. + ForkLength*.5,Side*19.,Lift-3.}, {ForkLength,6,6});
				Box({-62,Side*19.,Lift-12}, {7,8,20});
				Box({-54,Side*19.,Lift-3}, {4,6.5,6.5}, true);
				Box({27,Side*19.,Lift-3}, {4,6.5,6.5}, true);
			}
		}

		void BuildPair(FVector Base,double Spread,double Target)
		{
			const double Lift = FMath::Clamp(Target, 50., MaxHeight);
			if (Target!=Lift) Base.X -= 35.;
			BuildTower(Base + FVector(0,-Spread,0), Lift);
			BuildTower(Base + FVector(0, Spread,0), Lift);
		}

		void Header(const FVector& Center,double Length,double Spread,bool Flown,bool bBlack)
		{
			// F34 square chords 50 mm OD and 20 mm bracing, 290 mm outer size.
			// Route just the truss tubes to the dark or silver instance batch.
			// The slings, pins and shackle finish stay the same in both cases.
			Origin=Center;
			double A=-Length*.5;
			for (const auto& Section:SectionsFor(Length))
			{
				const double B=A+Section.Length;
				const int32 Steps=FMath::Max(2,FMath::RoundToInt(Section.Length/31.25));
				for(double X:{-12.,12.})for(double Z:{-12.,12.})
				{
					Round({X,A,Z},{X,B,Z},5.,bBlack);
					Round({X,A,Z},{X,A+4,Z},5.7,true);
					Round({X,B,Z},{X,B-4,Z},5.7,true);
				}
				for (int End : {0,1})
				{
					const double Y=End?B-4:A+4;
					for(double Side:{-12.,12.})
					{
						Round({Side,Y,-12},{Side,Y,12},2.,bBlack);
						Round({-12,Y,Side},{12,Y,Side},2.,bBlack);
					}
				}
				for (int32 I=0;I<Steps;++I)
				{
					const double Left=A+4.+(Section.Length-8.)*I/Steps;
					const double Right=A+4.+(Section.Length-8.)*(I+1)/Steps;
					const double Q=I%2?-12.:12.;
					for(double Side:{-12.,12.})
					{
						Round({Side,Left,Q},{Side,Right,-Q},2.,bBlack);
						Round({-Q,Left,Side},{Q,Right,Side},2.,bBlack);
					}
				}
				A=B;
			}
			for(double Y:{-Spread,Spread})
			{
				if (Flown)
				{
					// Overhead connection markers only, no inferred ceiling structure.
					for(double X:{-12.,12.})Round({X,Y,12},{0,Y,30},2.6,true);
					Round({0,Y,30},{0,Y,58},1.6);
					Box({0,Y,31},{6,5,6},true);
					Box({0,Y,59},{4,7,3},true);
				}
				else
				{
					Box({0,Y,-15.5},{33,49,2});
					for(double X:{-12.,12.})Box({X,Y,-11.5},{7,6,7});
				}
			}
		}

		void Column(const FVector& Contact,FVector Axis,double Width,const FVector& Center,double Length)
		{
			// One cabinet-width bar, lug, bow with captive pin, and jacketed
			// steel-core sling per occupied column. Geometry illustrates a load
			// path, not a calculated hitch, drop, WLL or connection design.
			Origin=Contact;
			Axis.Z=0;
			if(!Axis.Normalize())Axis=FVector::YAxisVector;
			const double Half=FMath::Max(3.,Width*.5-.7);
			const FVector Bar(0,0,4.5);
			Beam(Bar-Axis*Half,Bar+Axis*Half,10,7);
			Beam(Bar-Axis*Half+FVector(0,0,3),Bar+Axis*Half+FVector(0,0,3),12,1.5);
			for(double Sign:{-1.,1.})
			{
				const FVector Lug=Axis*(Half*.74*Sign);
				Box(Lug+FVector(0,0,1),{8,4,5});
				Round(Lug+FVector(0,0,8),Lug+FVector(0,0,10),3.);
			}
			Box({0,0,10},{3,6,6});
			Box({0,0,12},{12,1.7,1.7},true);
			Box({6.4,0,12},{2,4,4},true);
			for(double S:{-1.,1.})Round({S*3,0,12},{S*4,0,16},1.8);
			for(int I=0;I<8;++I)
			{
				auto Arc=[](int Index)
				{
					const double A=PI*Index/8.;
					return FVector(4*FMath::Cos(A),0,16+4*FMath::Sin(A));
				};
				Round(Arc(I),Arc(I+1),1.8);
			}
			FVector Station=Center-Contact;
			Station.Y=FMath::Clamp(Contact.Y-Center.Y,-Length*.5+4,Length*.5-4)+Center.Y-Contact.Y;
			// Dark double legs, top wrap and a small colored ID tag.
			for(double S:{-1.,1.})
			{
				Round({1.7*S,0,19.5},Station+FVector(S*16,0,-12),2.6,true);
				Round(Station+FVector(S*16,0,-12),Station+FVector(S*16,0,13),2.6,true);
				Round(Station+FVector(S*16,0,13),Station+FVector(S*12,0,16),2.6,true);
			}
			Round(Station+FVector(-12,0,16),Station+FVector(12,0,16),2.6,true);
			Box(FMath::Lerp(FVector(1.7,0,19.5),Station+FVector(16,0,-12),.24),{3,4,5},true);
		}
	};

	static void Commit(UInstancedStaticMeshComponent* Mesh, const TArray<FTransform>& Transforms, FColor Color)
	{
		Mesh->ClearInstances();
		if (Transforms.IsEmpty()) return;
		if (!Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
		{
			auto* Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
			if (Surface)
			{
				if (auto* MID = Mesh->CreateDynamicMaterialInstance(0, Surface))
				{
					MID->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color));
					MID->SetScalarParameterValue(TEXT("Fill"), .32f);
				}
			}
		}
		Mesh->AddInstances(Transforms, false, false, false);
	}
}

void ATSAVLEDWall::BeginPlay()
{
	Super::BeginPlay();
	SceneRoot->TransformUpdated.AddUObject(this, &ATSAVLEDWall::HandleWallMoved);
	UpdateTowerGeometry();
}

void ATSAVLEDWall::HandleWallMoved(USceneComponent*, EUpdateTransformFlags, ETeleportType)
{
	if (!bUseFantekTowers && !bFlown) return;
	if (!FMath::IsNearlyEqual(GetActorLocation().Z, LastTowerElevation)
		|| !GetActorScale3D().Equals(LastTowerScale) || !GetActorUpVector().Equals(LastTowerUp))
	{
		UpdateTowerGeometry();
	}
	else
	{
		for (auto* Mesh : {TowerFrame.Get(), TowerHardware.Get(), TowerTrim.Get(), TowerRollers.Get(), FlyBars.Get(), TrussChords.Get(), ShacklePins.Get(), SteelSlings.Get()})
			Mesh->SetRelativeRotation(FRotator(0, GetActorRotation().Yaw, 0));
	}
}

USceneComponent* ATSAVLEDWall::SupportFrame() const
{
	return FlyBars.Get();
}

void ATSAVLEDWall::UpdateTowerGeometry()
{
	using namespace TSAVLEDWall::Towers;
	FPreview Preview,Rig;
	HeaderLength=0.;
	HeaderSpread=0.;
	if (!bFlown || bUseFantekTowers || SupportAnchors.IsEmpty())
		UpdateFlownHeader(FVector::ZeroVector,0.);
	if ((bUseFantekTowers||bFlown) && !SupportAnchors.IsEmpty())
	{
		LastTowerElevation = GetActorLocation().Z;
		LastTowerScale = GetActorScale3D();
		LastTowerUp = GetActorUpVector();
		FRotator Tilt = GetActorRotation();
		const FRotator Heading(0, Tilt.Yaw, 0);
		Tilt.Yaw = 0.;
		for (auto* Mesh : {TowerFrame.Get(), TowerHardware.Get(), TowerTrim.Get(), TowerRollers.Get(), FlyBars.Get(), TrussChords.Get(), ShacklePins.Get(), SteelSlings.Get()})
			Mesh->SetRelativeRotation(Heading);
		const FTransform Local(Tilt,FVector::ZeroVector,LastTowerScale);
		const FBox Bounds = ShapedWallMesh->CalcBounds(Local).GetBox();
		const double Width=Bounds.GetSize().Y;
		HeaderSpread=bUseFantekTowers ? FMath::Max(116.5,Width*.4) : Width*.4;
		HeaderCenter=FVector(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Max.Z+HeaderRiseCm);
		if (!bUseFantekTowers)
			HeaderLength=UpdateFlownHeader(HeaderCenter,Width);
		const bool Integrated=HeaderLength>0.;
		if (!Integrated)
			for (const auto& Item:SectionsFor(bUseFantekTowers?FMath::Max(Width,2*HeaderSpread+54):Width))
				HeaderLength+=Item.Length;
		if (bUseFantekTowers)
			Preview.BuildPair(FVector(HeaderCenter.X,HeaderCenter.Y,-LastTowerElevation),HeaderSpread,
				HeaderCenter.Z+LastTowerElevation-16.5);
		if (HeaderLength>0.)
		{
			if (!Integrated) Rig.Header(HeaderCenter,HeaderLength,HeaderSpread,!bUseFantekTowers,!bUseFantekTowers && bBlackFlownTruss);
			for (const auto& Anchor:SupportAnchors)
			{
				const FVector Axis=Local.TransformVector(Anchor.Tangent);
				Rig.Column(Local.TransformPosition(Anchor.Center),Axis,GetEffectivePanelWidthCm()*Axis.Size(),HeaderCenter,HeaderLength);
			}
		}
	}
	Commit(FlyBars,Rig.Frame,FColor(63,70,77));
	Commit(TrussChords,Rig.Hardware,FColor(182,192,206));
	Commit(ShacklePins,Rig.Trim,FColor(231,84,24));
	Commit(SteelSlings,Rig.Rollers,FColor(32,34,41));
	Commit(TowerFrame, Preview.Frame, FColor(58,64,71));
	Commit(TowerHardware, Preview.Hardware, FColor(166,172,180));
	Commit(TowerRollers, Preview.Rollers, FColor(23,27,32));
	Commit(TowerTrim, Preview.Trim, FColor(194,48,34));
}

void ATSAVLEDWall::AppendCeilingPicks(TArray<FVector>& Out) const
{
	if (!bFlown || bUseFantekTowers || SupportAnchors.IsEmpty() || HeaderLength<=0.) return;
	// The horizontal header already accounts for cabinet tilt and scale.
	const FTransform Frame(FRotator(0,GetActorRotation().Yaw,0),GetActorLocation());
	for (const double Side:{-HeaderSpread,HeaderSpread})
		Out.Add(Frame.TransformPosition(HeaderCenter+FVector(0,Side,59.)));
}

void ATSAVLEDWall::AppendSupportDevices(TArray<TSharedPtr<FJsonValue>>& Devices,
	const TSharedRef<FJsonObject>& Parent) const
{
	using namespace TSAVLEDWall::Towers;
	const bool Flown=!bUseFantekTowers && bFlown;
	Parent->SetBoolField(TEXT("flown"),Flown);
	Parent->SetStringField(TEXT("supportMode"),Flown ? TEXT("flown") : bUseFantekTowers ? TEXT("towers") : TEXT("ground"));
	const int32 Count=SupportColumnCount();
	Parent->SetNumberField(TEXT("supportColumns"),Count);
	if (!Count) return;

	const auto Id=Parent->GetStringField(TEXT("id"));
	const auto Name=Parent->GetStringField(TEXT("name"));
	const FTransform Frame(FRotator(0,GetActorRotation().Yaw,0),GetActorLocation());
	const FVector Origin=Frame.TransformPosition(HeaderCenter);
	Parent->SetNumberField(TEXT("headerM"),HeaderLength*.01);
	Parent->SetNumberField(TEXT("headerTrimM"),Origin.Z*.01);
	TArray<FVector> Positions;
	if (Flown) AppendCeilingPicks(Positions);
	else for (double Side:{-HeaderSpread,HeaderSpread})
		Positions.Add(Frame.TransformPosition(HeaderCenter+FVector(0,Side,-16.5)));
	TArray<TSharedPtr<FJsonValue>> Picks;
	for (const FVector& P:Positions)
	{
		auto Out=MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("x"),P.X*.01);
		Out->SetNumberField(TEXT("y"),P.Y*.01);
		Out->SetNumberField(TEXT("z"),P.Z*.01);
		Picks.Add(MakeShared<FJsonValueObject>(Out));
	}
	Parent->SetArrayField(TEXT("supportPoints"),Picks);
	TArray<FString> Review;
	if (bUseFantekTowers && (Origin.Z-16.5>MaxHeight || Origin.Z-16.5<50.))
		Review.Add(TEXT("F34 header outside modeled tower travel. Change height or support."));
	if (bNonContiguous) Review.Add(TEXT("Gaps interrupt a cabinet column. Check separate supports."));
	if (HeaderLength<=0.) Review.Add(TEXT("Unable to size this header."));
	if (!GetActorScale3D().Equals(FVector::OneVector,.001) || !GetActorUpVector().Equals(FVector::UpVector,.001))
		Review.Add(TEXT("Scaled or tilted wall. Confirm section lengths, pick positions and weights."));
	for (const auto& Anchor:SupportAnchors)
		if(FMath::Abs(Anchor.Center.X-HeaderCenter.X)>14.5)
		{
			Review.Add(TEXT("Offset or curved wall. Confirm header alignment and attachment geometry."));
			break;
		}
	if(!Review.IsEmpty())Parent->SetStringField(TEXT("review"),FString::Join(Review,TEXT(" ")));

	auto Part=[&](const FString& Key,const FString& Label,const FString& Group,int32 Quantity,double Mass,
		bool Carried,const FString& Source=TEXT(""))
	{
		auto D=MakeShared<FJsonObject>();
		D->SetStringField(TEXT("id"),Id+TEXT(" / ")+Key);
		D->SetStringField(TEXT("parentId"),Id);
		D->SetStringField(TEXT("name"),Name+TEXT(" / ")+Label);
		D->SetStringField(TEXT("model"),Label);
		D->SetStringField(TEXT("category"),Group);
		D->SetStringField(TEXT("key"),Key);
		D->SetNumberField(TEXT("qty"),Quantity);
		D->SetNumberField(TEXT("massKg"),Mass);
		D->SetNumberField(TEXT("x"),Origin.X*.01);
		D->SetNumberField(TEXT("y"),Origin.Y*.01);
		D->SetNumberField(TEXT("z"),Origin.Z*.01);
		D->SetNumberField(TEXT("yaw"),GetActorRotation().Yaw);
		D->SetBoolField(TEXT("part"),true);
		D->SetBoolField(TEXT("carried"),Carried);
		D->SetBoolField(TEXT("powered"),false);
		if (!Source.IsEmpty()) D->SetStringField(TEXT("source"),Source);
		Devices.Add(MakeShared<FJsonValueObject>(D));
	};
	if (bUseFantekTowers)
		Part(TEXT("prox:xtf-ft8045"),TEXT("ProX Fantek XTF-FT8045"),TEXT("Support"),2,272,false,
			TEXT("https://media.equipson.es/Docs/Manuales/ft_series_en__2025_20250227154955.pdf#page=37"));
	const FString Size=FString::Printf(TEXT("%.1f mm"),GetEffectivePanelWidthCm()*10.);
	// A real fly bar must match the cabinet model. A missing mass stays unknown.
	Part(TEXT("led:flybar:")+Size,TEXT("LED fly bar / ")+Size,TEXT("Support"),Count,0,true);
	Part(TEXT("rig:shackle-5-8"),TEXT("Bow shackle 5/8 in"),TEXT("Rigging"),Count,1.35*.45359237,true,
		TEXT("https://www.christielites.com/shackle-5-8inch/228w2w16w81w334"));
	Part(TEXT("rig:gac-flex-3"),TEXT("GAC Flex steel-core spanset / 3 ft"),TEXT("Rigging"),Count,1.77*.45359237,true,
		TEXT("https://christielites.com/equipment/gac-flex/"));
	if (Flown && AppendFlownHeaderDevices(Devices,Parent))
	{
		// An opening can move the estimated load away from midspan. Each
		// occupied column contributes one sling but can carry many cabinets.
		TArray<int32> Cabinets;
		Cabinets.Init(0,Columns);
		for (const auto& Link : PanelLinks) ++Cabinets[Link.GridPosition.X];
		FRotator Tilt=GetActorRotation();
		Tilt.Yaw=0.;
		const FTransform Local(Tilt,FVector::ZeroVector,GetActorScale3D());
		double CabinetSum=0., HardwareSum=0.;
		for (const auto& Anchor:SupportAnchors)
		{
			const double Y=Local.TransformPosition(Anchor.Center).Y-HeaderCenter.Y;
			const double Station=FMath::Clamp(Y+HeaderLength*.5,4.,HeaderLength-4.)*.01;
			HardwareSum+=Station;
			CabinetSum+=Station*Cabinets[Anchor.Column];
		}
		if (!PanelLinks.IsEmpty()) Parent->SetNumberField(TEXT("cabinetStationM"),CabinetSum/PanelLinks.Num());
		Parent->SetNumberField(TEXT("hardwareStationM"),HardwareSum/Count);
		return;
	}
	const auto Parts=SectionsFor(HeaderLength);
	for (int32 I=0;I<Parts.Num();)
	{
		const auto Item=Parts[I];
		int32 Qty=1;
		while (I+Qty<Parts.Num() && Item.Length==Parts[I+Qty].Length) ++Qty;
		const FString Product=FString(Item.SKU)+(Flown && bBlackFlownTruss ? TEXT(" (black)") : TEXT(""));
		Part(FString(TEXT("f34:"))+Product,Product,TEXT("Truss Section"),Qty,Item.Mass,true,
			TEXT("https://www.globaltruss.com/trussing/f34-square-truss/straight-segments-2"));
		I+=Qty;
	}
}
