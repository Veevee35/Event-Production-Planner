// Copyright TSAV. All Rights Reserved.
#include "Rigging/TSAVF34.h"
#include "Core/TSAVUnits.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Scene/TSAVScenerySurface.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVF34)

TConstArrayView<FTSAVF34Part> FTSAVF34Catalog::Parts()
{
	// Global Truss America, F34, lengths and masses as listed at
	// https://www.globaltruss.com/trussing/f34-square-truss/straight-segments-2
	// SQ-4112-194 is 1.94 m per individual product sheet.
	static const FTSAVF34Part Catalog[] = {
		{TEXT("SQ-29082P"), 8.2f, 4.09f},
		{TEXT("SQ-29105P"), 10.5f, 4.54f},
		{TEXT("SQ-29125P"), 12.5f, 4.99f},
		{TEXT("SQ-29150P"), 15.f, 5.45f},
		{TEXT("SQ-2917P"), 17.f, 4.54f},
		{TEXT("SQ-2918P"), 18.f, 4.69f},
		{TEXT("SQ-2919P"), 19.f, 4.79f},
		{TEXT("SQ-2920P"), 20.f, 4.84f},
		{TEXT("SQ-2921P"), 21.f, 4.89f},
		{TEXT("SQ-2922P"), 22.f, 4.94f},
		{TEXT("SQ-2923P"), 23.f, 4.99f},
		{TEXT("SQ-2924P"), 24.f, 5.04f},
		{TEXT("SQ-2925P"), 25.f, 5.09f},
		{TEXT("SQ-4109-29"), 29.f, 4.99f},
		{TEXT("SQ-4109"), 50.f, 5.45f},
		{TEXT("SQ-4110-75"), 75.f, 6.36f},
		{TEXT("SQ-4110-875"), 87.5f, 7.72f},
		{TEXT("SQ-4110"), 100.f, 8.17f},
		{TEXT("SQ-4111-1250"), 125.f, 9.08f},
		{TEXT("SQ-4111"), 150.f, 10.44f},
		{TEXT("SQ-4111-175"), 175.f, 11.35f},
		{TEXT("SQ-4112-194"), 194.f, 13.62f},
		{TEXT("SQ-4112"), 200.f, 13.17f},
		{TEXT("SQ-4112-215"), 215.f, 13.62f},
		{TEXT("SQ-4112-225"), 225.f, 13.62f},
		{TEXT("SQ-4113"), 250.f, 15.44f},
		{TEXT("SQ-4112-275"), 275.f, 16.8f},
		{TEXT("SQ-4114"), 300.f, 18.16f},
		{TEXT("SQ-4115"), 350.f, 20.43f},
		{TEXT("SQ-4116"), 400.f, 23.15f},
		// https://www.globaltruss.com/trussing/f34-square-truss
		// Arc masses are the kit mass divided by the published piece count.
		// The 9 m kit OD follows the 29.52 ft OD and 27.62 ft ID on its sheet.
		{TEXT("SQ-C1.5 ARC180"), 150, 26.3f / 2, 180},
		{TEXT("SQ-C2 ARC180"), 200, 65 * .45359237f / 2, 180},
		{TEXT("SQ-C2 ARC90"), 200, 38.1f / 4, 90},
		{TEXT("SQ-C3 ARC90"), 300, 56.2f / 4, 90},
		{TEXT("SQ-C4 ARC90"), 400, 70.8f / 4, 90},
		{TEXT("SQ-C5 ARC45"), 500, 101.6f / 8, 45},
		{TEXT("SQ-C6 ARC45"), 600, 112.5f / 8, 45},
		{TEXT("SQ-C7 ARC45"), 700, 134.3f / 8, 45},
		{TEXT("SQ-C8 ARC45"), 800, 148.8f / 8, 45},
		{TEXT("SQ-C9 ARC30"), 900, 179.6f / 12, 30},
		{TEXT("SQ-C10 ARC30"), 1000, 190.5f / 12, 30},
		// Nominal 50 cm envelopes. Quarter bends shown schematically.
		{TEXT("SQ-4121-CR-L90"), 100, 6.81f, 90, true},
		{TEXT("SQ-4126-CR-L90"), 100, 9.53f, 90, true, true}
	};
	return MakeArrayView(Catalog);
}

TConstArrayView<FTSAVF34Motor> FTSAVF34Catalog::Motors()
{
	// GIS AG technical data 9500_9111_1 p. 5, LP D8 Plus, 3-phase 1NL,
	// single fall, motor weight as supplied + bare chain kg/m, 8:1 column.
	// Excludes controls, bag, equipping parts etc. Reference only.
	static const FTSAVF34Motor List[] = {
		{TEXT("None"), 0, 0, 0},
		{TEXT("GIS LPM250/1NL.D8+"), 13, .34f, 250},
		{TEXT("GIS LP500/1NL.D8+"), 23, .69f, 500},
		{TEXT("GIS LP1000/1NL.D8+"), 47, 1.37f, 1000},
		{TEXT("GIS LP1600/1NL.D8+"), 75, 2.22f, 1600},
		{TEXT("GIS LP2500/1NL.D8+"), 74, 3.53f, 2500},
		{TEXT("Custom chain hoist"), 0, 0, 0}
	};
	return MakeArrayView(List);
}

FString FTSAVF34Part::Label() const
{
	if (bCorner) return FString::Printf(TEXT("%d-way rounded 90 deg    /    %s"), bThreeWay ? 3 : 2, SKU);
	if (ArcDeg) return FString::Printf(TEXT("%s OD   /   %d deg    /    %s"), *TSAVUnits::Length(LengthCm), ArcDeg, SKU);
	const FString Run=LengthCm<30.f ? TSAVUnits::Number(TSAVUnits::Short(LengthCm),3)+TEXT(" ")+TSAVUnits::DetailUnit() :
		TSAVUnits::Length(LengthCm,3);
	return Run+TEXT("    /    ")+SKU;
}

const FTSAVF34Part* FTSAVF34Catalog::Find(const FString& SKU)
{
	for (const auto& P : Parts()) if (SKU == P.SKU) return &P;
	return nullptr;
}

namespace TSAVF34
{
	struct FLine
	{
		const FTSAVF34Part* Part;
		int32 Qty;
	};

	// Plan first, including material takeoff and the path used by the 3D
	// model, fixture placement, live UI and planner export.
	struct FLayout
	{
		TArray<FLine, TInlineAllocator<4>> Lines;
		float Length = 0, TrussKg = 0, BodyKg = 0, ChainKg = 0, KnownKg = 0;
		int32 Sweep = 0, Picks = 0;
		double Radius = 0, OffsetX = 0;
		bool bCorner = false, bThreeWay = false, bIncomplete = false;
		FVector Size = FVector::ZeroVector;

		bool Resolve(const FTSAVF34Settings& S, float WidthCm, FString& Error)
		{
			auto Fail = [&](const TCHAR* Why) { Error = Why; return false; };
			// Auto-fit also serves integrated headers across the full drape width range.
			if (S.Version != 1 || !FMath::IsFinite(WidthCm) || WidthCm < 0 || WidthCm > 100000 ||
				!(S.TargetM >= .25f && S.TargetM <= 1000) || S.Count < 1 || S.Count > 128)
				return Fail(*FString::Printf(TEXT("Choose a width from %s to %s or up to 128 straight sections."),
					*TSAVUnits::Length(25.,3),*TSAVUnits::Length(100000.,3)));
			if (S.SKU == TEXT("AUTO"))
			{
				// Round up to the next 25 cm using long sections. Avoid a short
				// spacer at the end when a pair of standard sections can fit.
				const float Wanted = WidthCm > 0 ? WidthCm : S.TargetM*100;
				int32 Remaining = FMath::Max(1, FMath::CeilToInt(Wanted/25 - .0001f)) * 25;
				while (Remaining)
				{
					const FTSAVF34Part* Best = nullptr;
					for (const auto& P : FTSAVF34Catalog::Parts())
					{
						const int32 Cm = FMath::RoundToInt(P.LengthCm);
						if (!P.ArcDeg && P.LengthCm == Cm && Cm % 25 == 0 && Cm <= Remaining &&
							Remaining - Cm != 25 && (!Best || Best->LengthCm < Cm)) Best = &P;
					}
					if (!Best) return Fail(TEXT("No matching F34 sections."));
					if (!Lines.IsEmpty() && Lines.Last().Part == Best) ++Lines.Last().Qty;
					else Lines.Add(FLine{Best, 1});
					Remaining -= FMath::RoundToInt(Best->LengthCm);
				}
			}
			else
			{
				const auto* P = FTSAVF34Catalog::Find(S.SKU);
				if (!P || S.Count > P->MaxCount())
					return Fail(TEXT("Choose a listed F34 size. Curves may extend to one complete circle."));
				Lines.Add(FLine{P, S.Count});
				Sweep = P->ArcDeg*S.Count;
				bCorner = P->bCorner;
				bThreeWay = P->bThreeWay;
			}
			for (auto& L : Lines)
			{
				TrussKg += L.Qty * L.Part->MassKg;
				if (!Sweep) Length += L.Qty * L.Part->LengthCm;
			}
			if (Sweep)
			{
				const double Outer = Lines[0].Part->LengthCm*.5;
				Radius = Outer - 14.5;
				Length = Radius*FMath::DegreesToRadians(double(Sweep));
				const double Half = FMath::DegreesToRadians(.5*Sweep);
				const double Left = FMath::Cos(Half)*(Sweep <= 180 ? Outer-29 : Outer);
				OffsetX = (Outer+Left)*.5;
				Size = bCorner ? FVector(50,50,bThreeWay ? 50 : 29) :
					FVector(Outer-Left, 2*Outer*(Sweep >= 180 ? 1. : FMath::Sin(Half)), 29);
			}
			else Size = FVector(29, Length, 29);

			const auto Motors = FTSAVF34Catalog::Motors();
			if (!Motors.ContainsByPredicate([&](const FTSAVF34Motor& M){return S.Motor == M.Model;}) ||
				S.Picks < 1 || S.Picks > FTSAVF34Settings::MaxPicks || !(S.EndInsetPercent >= 0 && S.EndInsetPercent <= 45) ||
				!(S.BodyKg >= 0 && S.BodyKg <= 5000) || !(S.WLLKg >= 0 && S.WLLKg <= 100000) ||
				!(S.ChainKgPerM >= 0 && S.ChainKgPerM <= 100) || !(S.ChainM >= 0 && S.ChainM <= 500) ||
				!(S.ExtraKg >= 0 && S.ExtraKg <= 100000))
				return Fail(TEXT("Check the hoist, points, chain length and masses."));
			if (S.Motor != TEXT("None"))
			{
				Picks = S.Picks;
				BodyKg = S.BodyKg;
				ChainKg = S.ChainM*S.ChainKgPerM;
				bIncomplete = BodyKg <= 0 || ChainKg <= 0;
			}
			KnownKg = TrussKg + Picks*(BodyKg + ChainKg) + S.ExtraKg;
			Error.Reset();
			return true;
		}

		float Pick(const FTSAVF34Settings& S, int32 Index) const
		{
			if (Sweep == 360) return float(Index)/Picks;
			const float F = S.EndInsetPercent*.01f;
			return Picks == 1 ? .5f : F+(1-2*F)*Index/(Picks-1);
		}
		FVector At(double Fraction, double Out = 0, double Z = 0) const
		{
			if (!Sweep) return FVector(Out, (Fraction-.5)*Length, Z);
			const double A = FMath::DegreesToRadians(Sweep*(Fraction-(bCorner ? 0. : .5)));
			const FVector C = bCorner ? FVector(-25,-25,bThreeWay ? 10.5 : 0) : FVector(-OffsetX,0,0);
			return C + FVector((Radius+Out)*FMath::Cos(A), (Radius+Out)*FMath::Sin(A), Z);
		}
	};
}

void FTSAVF34Catalog::Diagram(const FTSAVF34Settings& Settings, float AutoWidthCm,
	TArray<FVector2f>& Line, TArray<FVector2f>& Picks)
{
	Line.Reset();
	Picks.Reset();
	TSAVF34::FLayout Layout;
	FString Error;
	if (!Layout.Resolve(Settings, AutoWidthCm, Error)) return;
	auto Plot=[&](float T)
	{
		const FVector P=Layout.At(T);
		return FVector2f(float(P.Y),float(-P.X));
	};
	const int32 Steps=FMath::Max(1,Layout.Sweep/5);
	for (int32 I=0; I<=Steps; ++I) Line.Add(Plot(float(I)/Steps));
	for (int32 I=0; I<Layout.Picks; ++I) Picks.Add(Plot(Layout.Pick(Settings,I)));
}

FString FTSAVF34Catalog::Summary(const FTSAVF34Settings& Settings, float AutoWidthCm)
{
	TSAVF34::FLayout Layout;
	FString Info;
	if (!Layout.Resolve(Settings, AutoWidthCm, Info)) return Info;
	for (auto& L : Layout.Lines)
	{
		if (!Info.IsEmpty()) Info += TEXT("  +  ");
		Info += FString::Printf(TEXT("%d x %s"), L.Qty, L.Part->SKU);
	}
	if (Layout.Sweep) Info += FString::Printf(TEXT("   /   %d deg%s"), Layout.Sweep, Layout.Sweep==360 ? TEXT(" ring") : TEXT(""));
	Info += FString::Printf(TEXT("\n%s run   /   %s span\n%s truss  +  %s hoists  +  %s chain  +  %s extra"),
		*TSAVUnits::Length(Layout.Length,3), *TSAVUnits::Length(Layout.Size.Y), *TSAVUnits::Weight(Layout.TrussKg,2),
		*TSAVUnits::Weight(Layout.Picks*Layout.BodyKg,2), *TSAVUnits::Weight(Layout.Picks*Layout.ChainKg,2), *TSAVUnits::Weight(Settings.ExtraKg,2));
	Info += FString::Printf(TEXT("\n%s per assembly    %s"),
		Layout.bIncomplete ? TEXT("Known subtotal") : TEXT("Dead weight"), *TSAVUnits::Weight(Layout.KnownKg,2));
	if (Layout.bIncomplete) Info += TEXT("\nMissing motor or chain mass. Enter each value.");
	if (Layout.Picks && !Settings.WLLKg) Info += TEXT("\nEnter the motor working load limit for planner checks.");
	if (Layout.Picks>1)
	{
		const float Pitch=Layout.Length*(Layout.Pick(Settings,1)-Layout.Pick(Settings,0));
		Info+=FString::Printf(TEXT("\n%d motors   /   %s between points along the run"),Layout.Picks,*TSAVUnits::Length(Pitch));
		if (Pitch<52) Info+=TEXT("\nMotor symbols overlap. Check the point spacing.");
	}
	if (Layout.Sweep) Info += Layout.bCorner ? TEXT("\nRounded bend geometry is approximate.") : TEXT("\nArc mass uses the kit average per section.");
	return Info;
}

bool ATSAVF34Rig::Validate(const FTSAVF34Settings& S, float AutoWidthCm, FString& Error)
{
	return TSAVF34::FLayout().Resolve(S, AutoWidthCm, Error);
}

FVector ATSAVF34Rig::SizeCm(const FTSAVF34Settings& S, float AutoWidthCm)
{
	TSAVF34::FLayout Layout;
	FString Error;
	return Layout.Resolve(S, AutoWidthCm, Error) ? Layout.Size : FVector::ZeroVector;
}

FVector ATSAVF34Rig::Point(float Fraction01) const
{
	TSAVF34::FLayout Layout;
	FString Error;
	if (!Layout.Resolve(Settings, 0, Error)) return FVector::ZeroVector;
	return Layout.At(FMath::Clamp(Fraction01, 0.f, 1.f));
}

ATSAVF34Rig::ATSAVF34Rig()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("Scene identity"))->ObjectType = ETSAVObjectType::Truss;
	Assembly.Create(*this);
}

void FTSAVF34Assembly::Create(AActor& Owner, USceneComponent* Parent)
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	Tubes = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("F34 tubes"));
	Connectors = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("End fittings and chains"));
	Cases = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Motors"));
	Stripes = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Identification bands"));
	Drives = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Drives and gearbox"));
	Hooks = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Lift hooks"));
	for (auto* Mesh : {Tubes.Get(), Connectors.Get(), Cases.Get(), Stripes.Get(), Drives.Get(), Hooks.Get()})
	{
		Mesh->SetupAttachment(Parent ? Parent : Owner.GetRootComponent());
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh((Mesh == Cases || Mesh == Stripes) ? Cube.Object : Cylinder.Object);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->SetCollisionEnabled((Mesh==Tubes || Mesh==Cases) ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
	}
}

bool ATSAVF34Rig::Configure(const FTSAVF34Settings& S, float AutoWidthCm)
{
	if (!Assembly.Configure(S, AutoWidthCm)) return false;
	Settings = S;
	if (S.SKU == TEXT("AUTO") && AutoWidthCm > 0) Settings.TargetM = FMath::Max(.25f, AutoWidthCm*.01f);
	return true;
}

void FTSAVF34Assembly::Clear()
{
	UpperEyes.Reset();
	for (auto* Mesh : {Tubes.Get(), Connectors.Get(), Cases.Get(), Stripes.Get(), Drives.Get(), Hooks.Get()})
		Mesh->ClearInstances();
}

void FTSAVF34Assembly::AppendCeilingPicks(const FTransform& World,TArray<FVector>& Out) const
{
	for (const auto& Eye:UpperEyes) Out.Add(World.TransformPosition(Eye));
}

bool FTSAVF34Assembly::Configure(const FTSAVF34Settings& S, float AutoWidthCm, FVector AssemblyOffset)
{
	TSAVF34::FLayout Layout;
	FString Error;
	if (!Layout.Resolve(S, AutoWidthCm, Error)) return false;
	for (auto* Mesh : {Tubes.Get(), Connectors.Get(), Cases.Get(), Stripes.Get(), Drives.Get(), Hooks.Get()})
		if (!Mesh->GetStaticMesh()) return false;

	TArray<FTransform> Rails, Fittings, Bodies, Bands, Motors, LiftHooks;
	auto Rod = [](TArray<FTransform>& List, FVector A, FVector B, double Diameter)
	{
		const FVector D = B-A;
		if (D.IsNearlyZero()) return;
		List.Emplace(FRotationMatrix::MakeFromZ(D).ToQuat(), (A+B)*.5, FVector(Diameter,Diameter,D.Size())*.01);
	};
	// 290 mm overall: four 50 mm chords, 240 mm on center.
	// Use short chords on bends and independent 20 mm webbing on each face.
	const double Out[] = {12,12,-12,-12};
	const double Up[] = {-12,12,12,-12};
	auto Corner = [&](double T, int32 Side) { return Layout.At(T, Out[Side%4], Up[Side%4]); };
	double Start = 0;
	for (auto& L : Layout.Lines)
	{
		const double Step = Layout.Sweep ? 1./L.Qty : L.Part->LengthCm/Layout.Length;
		const double Run = Layout.Length*Step;
		const int32 Chords = FMath::Max(1, FMath::CeilToInt(L.Part->ArcDeg/4.));
		const int32 Webs = Run < 30 ? 0 : FMath::Max(2, 2*FMath::RoundToInt((Run-10)/63.));
		const double Margin = Step*FMath::Min(.3,5./Run);
		for (int32 N=0; N<L.Qty; ++N, Start+=Step)
		{
			const double End = Start+Step;
			for (int32 Face=0; Face<4; ++Face)
			{
				for (int32 J=0; J<Chords; ++J)
					Rod(Rails, Corner(Start+Step*J/Chords,Face), Corner(Start+Step*(J+1)/Chords,Face), 5);
				for (double T : {Start+Margin, End-Margin})
					Rod(Rails, Corner(T,Face), Corner(T,Face+1), 2);
				Rod(Fittings, Corner(Start,Face), Corner(Start+Margin,Face), 5.25);
				Rod(Fittings, Corner(End-Margin,Face), Corner(End,Face), 5.25);
				for (int32 J=0; J<Webs; ++J)
				{
					const double Segment = (Step-2*Margin)/Webs;
					const int32 Offset = (J+Face)%2;
					Rod(Rails, Corner(Start+Margin+J*Segment,Face+Offset),
						Corner(Start+Margin+(J+1)*Segment,Face+1-Offset), 2);
				}
			}
		}
	}
	if (Layout.bThreeWay)
	{
		for (int32 I=0; I<4; ++I)
		{
			const FVector A(Out[I],Up[I],-25), B(Out[(I+1)%4],Up[(I+1)%4],-25);
			Rod(Rails,A,A+FVector(0,0,23.5),5);
			Rod(Fittings,A,A+FVector(0,0,4),5.25);
			Rod(Rails,A+FVector(0,0,4),B+FVector(0,0,4),2);
			Rod(Rails,A+FVector(0,0,23.5),B+FVector(0,0,23.5),2);
		}
	}

	UpperEyes.Reset(Layout.Picks);
	for (int32 I=0; I<Layout.Picks; ++I)
	{
		// Compact visual marker for the pick. Full supplied chain is counted
		// even when most of it would remain in the bag.
		const double T = Layout.Pick(S,I);
		const FVector P = Layout.At(T);
		const auto Rot = FRotationMatrix::MakeFromX(Layout.At(T,1)-P).ToQuat();
		auto At = [&](double X,double Y,double Z) { return P+Rot.RotateVector(FVector(X,Y,Z)); };
		// The load-bearing axis passes through the gearbox. A ribbed drive
		// projects to one side and a soft chain bag hangs on the other.
		auto Box = [&](TArray<FTransform>& Parts,double Y,double Z,double W,double D,double H)
		{
			Parts.Emplace(Rot,At(0,Y,Z),FVector(W,D,H)*.01);
		};
		Box(Bodies,0,48,19,16,23);
		Box(Bodies,-9,48,17,6,20);
		Box(Bands,-10,48,17.3,2.8,20.4);
		Rod(Motors,At(0,-12,48),At(0,-25,48),15);
		for (int Rib=13; Rib<=23; Rib+=2)
			Rod(Fittings,At(0,-Rib,48),At(0,-Rib-.55,48),16.6);
		Rod(Motors,At(0,-24.5,48),At(0,-26,48),16.6);
		Rod(Fittings,At(0,-26,48),At(0,-26.5,48),11.5);
		for (int Side : {-1,1})
		{
			Rod(Motors,At(9*Side,0,48),At(11*Side,0,48),15.5);
			Rod(LiftHooks,At(11*Side,0,48),At(11.5*Side,0,48),12);
			Rod(Motors,At(11.5*Side,0,48),At(12*Side,0,48),9.5);
			Rod(Fittings,At(12*Side,0,48),At(12.4*Side,0,48),3.5);
			Rod(Fittings,At(12*Side,0,12),At(0,0,27),1.6);
			Rod(Fittings,At(7*Side,6,53),At(7*Side,18,47),1.5);
		}
		Box(Bodies,17,36,16,14,22);
		Box(Bodies,17,22,13,12,6);
		Box(Bands,17,46,16.5,14.5,1.6);
		Box(Bodies,17,44,16.8,14.8,2);
		Rod(Fittings,At(0,0,32),At(0,0,38),3.8);
		// A calibrated room continues this chain vertically from the upper hook.
		// Inventory and weights always use the supplied chain length.
		UpperEyes.Add(AssemblyOffset+At(0,0,83.5));
		for (int J=0; J<5; ++J)
		{
			const double A=59.+J*3.8;
			auto Link=[&](double Offset,double Rise)
			{
				return J%2 ? At(Offset,0,A+Rise) : At(0,Offset,A+Rise);
			};
			for (int Side : {-1,1})
			{
				Rod(Fittings,Link(Side,1),Link(Side,4),.85);
				Rod(Fittings,Link(0,0),Link(Side,1),.85);
				Rod(Fittings,Link(Side,4),Link(0,5),.85);
			}
		}
		for (int Hook : {-1,1})
		{
			auto Bend=[&](double A)
			{
				return At(0,Hook*3*FMath::Sin(A),Hook>0 ? 81-3*FMath::Cos(A) : 30+3*FMath::Cos(A));
			};
			for (int Segment=0; Segment<10; ++Segment)
				Rod(LiftHooks,Bend(Segment*.49),Bend((Segment+1)*.49),2.1-.07*Segment);
			Rod(Fittings,Bend(4.9),Bend(0),.65);
		}
	}

	auto Fill = [AssemblyOffset](UInstancedStaticMeshComponent* Mesh,const TArray<FTransform>& Items,FColor Color,float Ambient=.16f)
	{
		Mesh->ClearInstances();
		Mesh->SetRelativeLocation(AssemblyOffset);
		if (Items.IsEmpty()) return;
		TSAVScenery::Tint(Mesh,Color,Ambient);
		Mesh->AddInstances(Items,false,false,false);
	};
	Fill(Tubes,Rails,S.bBlack ? FColor(40,44,49) : FColor(189,198,207));
	Fill(Connectors,Fittings,S.bBlack ? FColor(65,71,79) : FColor(100,111,121));
	Fill(Cases,Bodies,FColor(46,52,59),.58f);
	Fill(Drives,Motors,FColor(57,65,76),.62f);
	Fill(Stripes,Bands,FColor(234,156,42),.88f);
	Fill(Hooks,LiftHooks,FColor(239,155,32),.88f);
	return true;
}

FString ATSAVF34Rig::CaptureTSAVState() const
{
	FString Json;
	FJsonObjectConverter::UStructToJsonObjectString(Settings, Json);
	return Json;
}

bool ATSAVF34Rig::RestoreTSAVState(const FString& State)
{
	FTSAVF34Settings Input;
	return FJsonObjectConverter::JsonObjectStringToUStruct(State, &Input, 0, 0, true) && Configure(Input);
}

void ATSAVF34Rig::AppendPlannerDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const FString& Id, const FString& Title) const
{
	FTSAVF34Assembly::AppendPlannerDevices(Devices,Id,Title,Settings,GetActorTransform());
}

void FTSAVF34Assembly::MotorPositions(const FTSAVF34Settings& S, const FTransform& World, TArray<FVector>& OutWorldCm)
{
	OutWorldCm.Reset();
	TSAVF34::FLayout Layout;
	FString Error;
	if (!Layout.Resolve(S,0,Error)) return;
	for (int32 I=0; I<Layout.Picks; ++I)
		OutWorldCm.Add(World.TransformPosition(Layout.At(Layout.Pick(S,I),0,49)));
}

void FTSAVF34Assembly::AppendPlannerDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const FString& Id, const FString& Title,
	const FTSAVF34Settings& Settings, const FTransform& World, TSharedPtr<FJsonObject> ExistingParent)
{
	TSAVF34::FLayout Layout;
	FString Error;
	if (!Layout.Resolve(Settings,0,Error)) return;
	auto Position = [&](FVector Local)
	{
		const FVector M = World.TransformPosition(Local)*.01;
		auto Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("x"),M.X);
		Row->SetNumberField(TEXT("y"),M.Y);
		Row->SetNumberField(TEXT("z"),M.Z);
		return Row;
	};
	auto Add = [&](const FString& Category, const FString& Model, const FString& Suffix,
		int32 Qty, double UnitMass, FVector P, bool bPowered = false)
	{
		auto D = Position(P);
		D->SetStringField(TEXT("id"), Id+Suffix);
		D->SetStringField(TEXT("name"), Title+Suffix);
		D->SetStringField(TEXT("category"), Category);
		D->SetStringField(TEXT("key"), TEXT("f34:")+Model);
		D->SetStringField(TEXT("model"), Model);
		D->SetNumberField(TEXT("qty"), Qty);
		D->SetNumberField(TEXT("yaw"), World.Rotator().Yaw);
		D->SetNumberField(TEXT("massKg"),UnitMass);
		D->SetBoolField(TEXT("powered"),bPowered);
		if (!Suffix.IsEmpty())
		{
			D->SetBoolField(TEXT("part"),true);
			D->SetStringField(TEXT("rigId"),Id);
		}
		Devices.Add(MakeShared<FJsonValueObject>(D));
		return D;
	};
	auto Size = [](TSharedRef<FJsonObject> Row, FVector Cm)
	{
		Row->SetNumberField(TEXT("width"),Cm.Y*.01);
		Row->SetNumberField(TEXT("depth"),Cm.X*.01);
		Row->SetNumberField(TEXT("height"),Cm.Z*.01);
	};
	const FVector Origin = FVector::ZeroVector;
	// Parent is a location and load summary. Only children have stock quantities.
	auto Parent = ExistingParent.IsValid() ? ExistingParent.ToSharedRef() : Add(TEXT("Truss"),TEXT("Global Truss F34"),TEXT(""),0,0,Origin);
	if (!ExistingParent.IsValid()) Size(Parent,Layout.Size);
	auto Rig = MakeShared<FJsonObject>();
	Parent->SetObjectField(TEXT("rig"),Rig);
	Rig->SetNumberField(TEXT("length"),Layout.Length*.01);
	Rig->SetNumberField(TEXT("span"),Layout.Size.Y*.01);
	Rig->SetNumberField(TEXT("diameter"),Layout.Sweep && !Layout.bCorner ? Layout.Lines[0].Part->LengthCm*.01 : 0);
	Rig->SetNumberField(TEXT("arcDeg"),Layout.Sweep);
	Rig->SetObjectField(TEXT("start"),Position(Layout.At(0)));
	Rig->SetObjectField(TEXT("end"),Position(Layout.At(1)));
	Rig->SetStringField(TEXT("motor"),Settings.Motor);
	Rig->SetNumberField(TEXT("motorWLL"),Layout.Picks ? Settings.WLLKg : 0);
	Rig->SetNumberField(TEXT("bodyKg"),Layout.BodyKg);
	Rig->SetNumberField(TEXT("chainKg"),Layout.ChainKg);
	Rig->SetNumberField(TEXT("chainM"),Layout.Picks ? Settings.ChainM : 0);
	Rig->SetNumberField(TEXT("extraKg"),Settings.ExtraKg);
	Rig->SetNumberField(TEXT("knownKg"),Layout.KnownKg);
	const bool Scaled = !World.GetScale3D().Equals(FVector::OneVector,.001);
	Rig->SetBoolField(TEXT("scaled"),Scaled);
	Rig->SetBoolField(TEXT("incomplete"),Layout.bIncomplete || Scaled);
	TArray<TSharedPtr<FJsonValue>> Parts, Picks;
	double RunM=0, FirstMoment=0;
	for (auto& L : Layout.Lines)
	{
		const double UnitM=Layout.Sweep ? Layout.Length*.01/L.Qty : L.Part->LengthCm*.01;
		FirstMoment+=(RunM+.5*UnitM*L.Qty)*L.Part->MassKg*L.Qty;
		RunM+=UnitM*L.Qty;
		auto Part = MakeShared<FJsonObject>();
		Part->SetStringField(TEXT("sku"), L.Part->SKU);
		Part->SetNumberField(TEXT("qty"), L.Qty);
		Part->SetNumberField(TEXT("length"),UnitM);
		Part->SetNumberField(TEXT("massKg"), L.Part->MassKg);
		Parts.Add(MakeShared<FJsonValueObject>(Part));
		const FString Product = FString(L.Part->SKU)+(Settings.bBlack ? TEXT(" (black)") : TEXT(""));
		auto Row = Add(TEXT("Truss Section"),Product,TEXT(" / ")+Product,L.Qty,L.Part->MassKg,Origin);
		Row->SetStringField(TEXT("brand"),TEXT("Global Truss"));
		Row->SetStringField(TEXT("source"),L.Part->ArcDeg ? TEXT("https://www.globaltruss.com/trussing/f34-square-truss") :
			TEXT("https://www.globaltruss.com/trussing/f34-square-truss/straight-segments-2"));
		Row->SetBoolField(TEXT("estimated"),L.Part->ArcDeg != 0 || Scaled);
		FTSAVF34Settings Single;
		Single.SKU = L.Part->SKU;
		Size(Row,ATSAVF34Rig::SizeCm(Single,0));
	}
	if (!Layout.Sweep) Rig->SetNumberField(TEXT("centerM"),FirstMoment/Layout.TrussKg);
	for (int32 I=0; I<Layout.Picks; ++I)
	{
		const float T = Layout.Pick(Settings,I);
		const FVector P = Layout.At(T);
		auto Pick = Position(P);
		Pick->SetNumberField(TEXT("station"),Layout.Length*T*.01);
		Picks.Add(MakeShared<FJsonValueObject>(Pick));
		// Preserve existing inventory keys across display changes and saved shows.
		const FString Kit = FString::Printf(TEXT("%s + %.2f m chain"),*Settings.Motor,Settings.ChainM);
		auto Row = Add(TEXT("Hoist"),Kit,FString::Printf(TEXT(" / Motor %d"),I+1),1,
			Layout.BodyKg+Layout.ChainKg,P+FVector(0,0,49),true);
		Row->SetStringField(TEXT("model"),Settings.Motor+TEXT(" + ")+TSAVUnits::Length(Settings.ChainM*100.)+TEXT(" chain"));
		if (Settings.Motor.StartsWith(TEXT("GIS ")))
		{
			Row->SetStringField(TEXT("source"),TEXT("GIS AG 9500_9111_1 p. 5, 3-phase D8+ 1NL, 8:1. Verify actual configuration."));
		}
		Row->SetBoolField(TEXT("estimated"),true);
	}
	if (Settings.ExtraKg>0)
		Add(TEXT("Rigging"),TEXT("Additional rigging"),TEXT(" / Accessories"),1,Settings.ExtraKg,Origin);
	Rig->SetArrayField(TEXT("parts"),Parts);
	Rig->SetArrayField(TEXT("picks"),Picks);
}

