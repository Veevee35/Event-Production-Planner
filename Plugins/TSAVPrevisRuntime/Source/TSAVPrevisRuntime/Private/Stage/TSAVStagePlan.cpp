// Copyright TSAV. All Rights Reserved.
#include "Stage/TSAVStage.h"
#include "Core/TSAVUnits.h"
#include "Imports/TSAVModel.h"
#include "Scene/TSAVSceneGenerator.h"
#include "EngineUtils.h"

namespace TSAVStageLayout
{
	constexpr float Tolerance = .01f;
	using FPlan = FTSAVStagePlan;

	static TArray<float> Tile(float Total, float Unit)
	{
		const int32 Whole = FMath::FloorToInt((Total + Tolerance) / Unit);
		TArray<float> Segments;
		Segments.Init(Unit, Whole);
		const float Remainder = Total - Whole * Unit;
		if (Remainder > Tolerance)
		{
			// Avoid a thin leftover strip when the requested overall dimension is just over a multiple.
			if (Whole && Remainder < 2 * FPlan::Foot - Tolerance)
			{
				Segments.Last() = (Remainder + Unit) * .5f;
				Segments.Add((Remainder + Unit) * .5f);
			}
			else Segments.Add(Remainder);
		}
		return Segments;
	}

	static int32 MatchDeck(float Width, float Depth)
	{
		for (int32 Index=0; Index<FPlan::DeckTypes; ++Index)
		{
			const FVector2D Size = FPlan::DeckSize(Index);
			if (FMath::Abs(FMath::Max(Width, Depth) - Size.X * FPlan::Foot) < Tolerance &&
				FMath::Abs(FMath::Min(Width, Depth) - Size.Y * FPlan::Foot) < Tolerance) return Index;
		}
		return INDEX_NONE;
	}

	static bool Has(const FTSAVStageSpec& Spec, int32 Edge)
	{
		for (int32 I=0; I<FMath::Min(Spec.StairCount,4); ++I)
			if (Spec.Edge(I) == Edge) return true;
		return false;
	}
}

FVector2D FTSAVStagePlan::DeckSize(int32 Index)
{
	static const FVector2D Sizes[DeckTypes]={{8,4},{6,4},{4,4},{8,2},{4,2},{2,2}};
	return Sizes[FMath::Clamp(Index,0,DeckTypes-1)];
}

float FTSAVStagePlan::FrontReach(const FTSAVStageSpec& S)
{
	return TSAVStageLayout::Has(S,0) ? S.Steps * TreadCm : 0;
}

float FTSAVStagePlan::RearReach(const FTSAVStageSpec& S)
{
	return TSAVStageLayout::Has(S,3) ? S.Steps * TreadCm : 0;
}

float FTSAVStagePlan::SideReach(const FTSAVStageSpec& S)
{
	return TSAVStageLayout::Has(S,1) || TSAVStageLayout::Has(S,2) ? S.Steps * TreadCm : 0;
}

bool FTSAVStagePlan::Validate(const FTSAVStageSpec& S, FString& Error)
{
	FTSAVStagePlan Temp;
	return Temp.Build(S,Error);
}

bool FTSAVStagePlan::Build(const FTSAVStageSpec& S, FString& Error, bool /*bDisplayFeet*/)
{
	using namespace TSAVStageLayout;
	*this = FTSAVStagePlan{};
	Error.Reset();
	auto Fail = [&Error](const FString& Reason) { Error = Reason; return false; };
	if (S.Version!=1 || S.Deck<0 || S.Deck>=DeckTypes) return Fail(TEXT("Select a supported stage deck."));
	auto InRange = [](float N,float Low,float High){ return FMath::IsFinite(N) && N>=Low && N<=High; };
	if (!InRange(S.Width,60,10000) || !InRange(S.Depth,60,10000) || !InRange(S.Height,10,500))
		return Fail(FString::Printf(TEXT("Stage width and depth must be %s to %s. Height must be %s to %s."),
            *TSAVUnits::Length(60),*TSAVUnits::Length(10000),*TSAVUnits::Length(10),*TSAVUnits::Length(500)));
	if (S.StairCount<0 || S.StairCount>4 || S.Steps<1 || S.Steps>20 || !InRange(S.StairWidth,50,500))
		return Fail(FString::Printf(TEXT("Choose up to 4 stair units, 1 to 20 steps and a width of %s to %s."),*TSAVUnits::Length(50),*TSAVUnits::Length(500)));
	for (int32 I=0; I<4; ++I)
	{
		const int32 Edge = S.Edge(I);
		if (Edge<0 || Edge>3 || !InRange(S.Percent(I),0,100)) return Fail(TEXT("Choose an edge and position for each stair unit."));
		if (I>=S.StairCount) continue;
		const float Span = Edge==0 || Edge==3 ? S.Width : S.Depth;
		if (S.StairWidth > Span+Tolerance)
			return Fail(FString::Printf(TEXT("Stairs %d are wider than this edge. Narrow the stairs or choose another edge."),I+1));
		const float Offset = (Span-S.StairWidth)*(S.Percent(I)/100.f-.5f);
		for (int32 J=0; J<I; ++J)
			if (Edge==Stairs[J].Edge && FMath::Abs(Offset-Stairs[J].Offset) < S.StairWidth-Tolerance)
				return Fail(FString::Printf(TEXT("Stairs %d and %d overlap. Change their edge, position or width."),J+1,I+1));
		Stairs.Add(FRun{Edge,Offset,S.StairWidth});
	}
	const FVector2D Nominal = DeckSize(S.Deck) * Foot;
	const TArray<float> Widths = Tile(S.Width, S.bRotate ? Nominal.Y : Nominal.X);
	const TArray<float> Depths = Tile(S.Depth, S.bRotate ? Nominal.X : Nominal.Y);
	if (Widths.Num()*Depths.Num()>2000) return Fail(TEXT("Use larger decks or a smaller stage to stay within 2,000 decks."));

	auto Item = [this](const FString& Id, const FString& Label, int32 Count)
	{
		if (FTSAVStageItem* Existing=Items.FindByPredicate([&Id](const FTSAVStageItem& Row) {return Row.Key==Id;}))
			Existing->Qty+=Count;
		else Items.Add(FTSAVStageItem{Id,Label,Count});
	};
	const double Unit=TSAVUnits::ToCm(1.);
	const TCHAR* Suffix=TSAVUnits::DistanceUnit();
	float X=-S.Depth*.5f;
	for (float D : Depths)
	{
		float Y=-S.Width*.5f;
		for (float W : Widths)
		{
			const int32 Type = MatchDeck(W,D);
			const int32 Count = Type==0 ? 6 : 4;
			Decks.Add(FDeck{X+D*.5f,Y+W*.5f,W,D,Count});
			Legs+=Count;
			if (Type==INDEX_NONE) ++CustomDecks;
			Y+=W;
		}
		const int32 Index=Decks.Num()-Widths.Num();
		// Only the last two widths can differ. Group equal pieces before formatting inventory text.
		for (int32 J=Index; J<Decks.Num();)
		{
			const float W=Decks[J].Width;
			const int32 Type=MatchDeck(W,D);
			int32 End=J+1;
			while(End<Decks.Num() && Decks[End].Width==W) ++End;
			if (Type==INDEX_NONE)
			{
				const float A=FMath::Min(W,D), B=FMath::Max(W,D);
				Item(FString::Printf(TEXT("stage-deck-%0.2fx%0.2fcm"),A,B),
					FString::Printf(TEXT("Custom deck   %.2f x %.2f %s"), A/Unit,B/Unit,Suffix),End-J);
			}
			else
			{
				const FVector2D Size=DeckSize(Type);
				Item(FString::Printf(TEXT("stage-deck-%.0fx%.0fft"),Size.Y,Size.X),
					FString::Printf(TEXT("Stage deck   %s x %s"),*TSAVUnits::Length(Size.Y*Foot,TSAVUnits::Feet()?0:4),*TSAVUnits::Length(Size.X*Foot,TSAVUnits::Feet()?0:4)),End-J);
			}
			J=End;
		}
		X+=D;
	}
	Item(FString::Printf(TEXT("stage-leg-%.2fcm"),S.Height),FString::Printf(TEXT("Leg for %.2f %s stage"),S.Height/Unit,Suffix),Legs);

	for(int32 Edge=0; Edge<4; ++Edge)
	{
		if (!S.HasSkirt(Edge)) continue;
		const float Half=(Edge==0 || Edge==3 ? S.Width : S.Depth)*.5f;
		float Start=-Half;
		auto AddRun = [&](float End)
		{
			const float Length=End-Start;
			if (Length<=Tolerance) return;
			SkirtCm+=Length;
			Skirts.Add(FRun{Edge,(Start+End)*.5f,Length});
			Item(FString::Printf(TEXT("stage-skirt-%.2fx%.2fcm"),Length,S.Height),
				FString::Printf(TEXT("Skirt   %.2f %s run / %.2f %s stage"),Length/Unit,Suffix,S.Height/Unit,Suffix),1);
		};
		TArray<float> Centers;
		for (const FRun& Stair : Stairs) if (Stair.Edge==Edge) Centers.Add(Stair.Offset);
		Centers.Sort();
		for (const float Center : Centers)
		{
			AddRun(Center-S.StairWidth*.5f);
			Start=Center+S.StairWidth*.5f;
		}
		AddRun(Half);
	}
	if (S.StairCount)
	{
		Item(FString::Printf(TEXT("stage-stairs-%d-%.2fx%.2fcm-%d"),S.Steps,S.StairWidth,S.Height,S.bRails?1:0),
			FString::Printf(TEXT("%d-step stairs   %.2f %s wide / %.2f %s stage%s"), S.Steps,S.StairWidth/Unit,Suffix,S.Height/Unit,Suffix,S.bRails ? TEXT(" / rails") : TEXT("")), S.StairCount);
	}
	return true;
}

bool FTSAVStagePlan::FindLargest(UWorld* World, FTransform& OutOrigin, FVector& OutDimensions)
{
	if (!World) return false;
	double Largest=0;
	auto Consider = [&Largest,&OutOrigin,&OutDimensions](const AActor* Stage,const FVector& Size)
	{
		const FVector Scale=Stage->GetActorScale3D();
		const double Width=FMath::Abs(Scale.Y)*Size.Y;
		if (Stage->IsHidden() || Width<=Largest) return;
		Largest=Width;
		OutOrigin=FTransform(Stage->GetActorQuat()*FRotator(0,-90,0).Quaternion(),Stage->GetActorLocation(),FVector(Scale.Y,Scale.X,Scale.Z));
		OutDimensions=FVector(Size.Y,Size.X,Size.Z);
	};
	for (TActorIterator<ATSAVStage> It(World); It; ++It)
	{
		const auto& S=It->GetSpec();
		Consider(*It,FVector(S.Depth,S.Width,S.Height));
	}
	for (TActorIterator<ATSAVModel> It(World); It; ++It)
		if (It->GetSpec().bStage) Consider(*It,It->GetSpec().SizeCm());
	for (TActorIterator<ATSAVSceneGenerator> It(World); It; ++It)
	{
		const auto& S=It->Settings;
		const double Width=FMath::Abs(It->GetActorScale3D().X)*S.Width;
		if (It->IsHidden() || S.Kind!=ETSAVScenicKind::Stage || Width<=Largest) continue;
		Largest=Width;
		OutOrigin=It->GetActorTransform();
		OutDimensions=FVector(S.Width,S.Depth,S.Height);
	}
	return Largest>0;
}

