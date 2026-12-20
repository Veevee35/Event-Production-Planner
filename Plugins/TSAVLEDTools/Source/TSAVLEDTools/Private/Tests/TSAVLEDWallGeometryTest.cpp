// Copyright TSAV. All Rights Reserved.

#include "TSAVLEDWall.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTSAVLEDWallGeometryTest, "TSAV.LED.CabinetGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FTSAVLEDWallGeometryTest::RunTest(const FString& Parameters)
{
	FTSAVLEDShape Shape;
	Shape.Columns = Shape.Rows = 3;
	Shape.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square, 9);
	TArray<FVector2D> Path;
	const FBox Flat = ATSAVLEDWall::MeasureWall(Shape, Path);
	TArray<TArray<FVector2D>> Before, Plan, Side;
	ATSAVLEDWall::TraceRow(Shape, 1, Before);
	Shape.PanelBends.SetNum(9);
	FTSAVLEDPanelBend& Center = Shape.PanelBends[4];
	Center.bEnabled = true;
	Center.Yaw = 30.f;
	Center.Pitch = 15.f;
	Center.CurveA = 25.f;
	Center.CurveB = -10.f;
	ATSAVLEDWall::TraceRow(Shape, 1, Plan);
	ATSAVLEDWall::TraceColumn(Shape, 1, Side);
	if (!TestTrue(TEXT("Per-cabinet plan and elevation"), Plan.Num() == 3 && Side.Num() == 3 && Before.Num() == 3 &&
		Plan[1].Num() > 2 && Side[1].Num() == 2)) return false;
	TestTrue(TEXT("Neighboring cabinets stay on the shared grid"), Plan[0] == Before[0] && Plan[2] == Before[2]);
	const FVector2D Chord = Plan[1].Last() - Plan[1][0];
	const FRotator Facing(Center.Pitch, Center.Yaw, 0.);
	const FVector Across = Facing.RotateVector(FVector::YAxisVector);
	const FVector Up = Facing.RotateVector(FVector::ZAxisVector) * Shape.PanelHeightCm;
	TestTrue(TEXT("Two arcs shorten the chord and preserve its local heading"), Chord.Size() < Shape.PanelWidthCm &&
		Chord.GetSafeNormal().Equals(FVector2D(Across.X, Across.Y), .0001));
	TestTrue(TEXT("Local pitch in elevation"), (Side[1][0] - Side[1][1]).Equals(FVector2D(Up.X, Up.Z), .0001));
	const FBox Bent = ATSAVLEDWall::MeasureWall(Shape, Path);
	TestTrue(TEXT("Non-top-row adjustment changes the deck footprint"), Bent.GetSize().X > Flat.GetSize().X);

	Shape.PanelEdgeStyles[4] = ETSAVLEDPanelEdgeStyle::Disabled;
	ATSAVLEDWall::TraceRow(Shape, 1, Plan);
	ATSAVLEDWall::TraceColumn(Shape, 1, Side);
	const FBox Hole = ATSAVLEDWall::MeasureWall(Shape, Path);
	TestTrue(TEXT("A blank has no surface or backing"), Plan[1].IsEmpty() && Side[1].IsEmpty() &&
		Hole.Min.Equals(Flat.Min) && Hole.Max.Equals(Flat.Max));
	Shape.PanelEdgeStyles[4] = ETSAVLEDPanelEdgeStyle::Square;
	TestTrue(TEXT("Unblanking restores local settings"), Shape.GetEffectiveBend(1, 1) == Center);

	// An empty left column and bottom row must not count towards centering or deck contact.
	Shape.PanelBends.Reset();
	Shape.bAudienceOrder = true;
	ATSAVLEDWall::TraceRow(Shape, 0, Plan);
	TestTrue(TEXT("Audience left is local +Y, with columns still indexed from zero"),
		Plan.Num() == 3 && Plan[0].Num() == 2 && Plan[0][0].Y == 75. && Plan[0][1].Y == 25. &&
		Plan[2].Num() == 2 && Plan[2][1].Y == -75.);
	Shape.bAudienceOrder = false;
	for (const int32 Index : {0, 3, 6, 7, 8}) Shape.PanelEdgeStyles[Index] = ETSAVLEDPanelEdgeStyle::Disabled;
	const FBox Partial = ATSAVLEDWall::MeasureWall(Shape, Path);
	TestTrue(TEXT("Asymmetric openings trim the actual footprint"),
		Partial.GetCenter().Equals(FVector(.1, 25., 25.), .001) && Partial.GetSize().Equals(FVector(12.2, 100., 100.), .001));
	Shape.bAudienceOrder = true;
	const FBox Audience = ATSAVLEDWall::MeasureWall(Shape, Path);
	ATSAVLEDWall::TraceRow(Shape, 0, Plan);
	ATSAVLEDWall::TraceColumn(Shape, 0, Side);
	TestTrue(TEXT("First-column opening trims audience left and remains at logical index zero"),
		Audience.GetCenter().Equals(FVector(.1, -25., 25.), .001) && Audience.GetSize().Equals(Partial.GetSize(), .001) &&
		!Path.IsEmpty() && Path[0].Y == 25. && Path.Last().Y == -75. &&
		Plan[0].IsEmpty() && !Plan[2].IsEmpty() && Side[0].IsEmpty() && Side[1].IsEmpty());
	Shape.ColumnInternalCurveEnabled.Init(true, 3);
	Shape.ColumnInternalCurveAngleADegrees.Init(-5.f, 3);
	Shape.ColumnInternalCurveAngleBDegrees.Init(-7.f, 3);
	Shape.RowIgnoreInternalColumnCurves = {false, true, false};
	TestTrue(TEXT("Inherited halves and row flattening"), Shape.GetEffectiveBend(1, 0).CurveB == -7.f &&
		Shape.GetEffectiveBend(1, 1).CurveB == 0.f);
	Shape.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Disabled, 9);
	const FBox Empty = ATSAVLEDWall::MeasureWall(Shape, Path);
	TestTrue(TEXT("Blank wall has no footprint"), !Empty.IsValid && Path.IsEmpty());

	// These rows have exactly the same corner positions up to a translation.
	// Reusing the first row's bounds would lose the second row's rear bulge.
	FTSAVLEDShape Opposed;
	Opposed.Columns = 1;
	Opposed.Rows = 2;
	Opposed.WallDepthCm = 1.f;
	Opposed.PanelBends.SetNum(2);
	for (int32 Row = 0; Row < 2; ++Row)
	{
		FTSAVLEDPanelBend& Bend = Opposed.PanelBends[Row];
		Bend.bEnabled = true;
		Bend.CurveA = Bend.CurveB = Row == 0 ? 45.f : -45.f;
	}
	const FBox Both = ATSAVLEDWall::MeasureWall(Opposed, Path);
	TestTrue(TEXT("Both sides of opposed curves fit on the deck"), Both.Min.X < -8. && Both.Max.X > 9.);

	// Tip the panel so its top-left corner is the unique lateral extreme.
	FTSAVLEDShape Corner;
	Corner.Columns = Corner.Rows = 1;
	Corner.bAudienceOrder = true;
	Corner.PanelBends.SetNum(1);
	Corner.PanelBends[0].bEnabled = true;
	Corner.PanelBends[0].Yaw = Corner.PanelBends[0].Pitch = 30.f;
	const FBox Whole = ATSAVLEDWall::MeasureWall(Corner, Path);
	Corner.PanelEdgeStyles = {ETSAVLEDPanelEdgeStyle::DiagonalBottomRight};
	const FBox Cut = ATSAVLEDWall::MeasureWall(Corner, Path);
	TestTrue(TEXT("Keeping the lower-right triangle removes the audience upper-left corner"),
		Cut.Max.Y < Whole.Max.Y - 1. && FMath::IsNearlyEqual(Cut.Min.Y, Whole.Min.Y, .001));
	return !HasAnyErrors();
}
#endif
