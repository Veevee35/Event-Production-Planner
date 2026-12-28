// Copyright TSAV. All Rights Reserved.

#include "TSAVLEDWall.h"
#include "Algo/Reverse.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TSAVLEDPanelDefinition.h"
#include "TSAVLEDPower.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVLEDWall)

namespace TSAVLEDWall::Private
{
	constexpr int32 RoundCornerSegments = 12;
	constexpr int32 InternalCurveSegmentsPerHalf = 12;
	constexpr double RadiusDecimalScale = 10000000000.0;

	// Keep hinge math and cabinet indices in editor order. Seen from +X,
	// local +Y is audience left, so a backdrop reflects Y at the output.
	FVector ToWallSpace(FVector V, bool bAudienceOrder)
	{
		if (bAudienceOrder) V.Y = -V.Y;
		return V;
	}

	struct FMeshBuffers
	{
		explicit FMeshBuffers(bool bInAudienceOrder) : bAudienceOrder(bInAudienceOrder) {}

		const bool bAudienceOrder;
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;

		int32 AddVertex(const FVector& Position, const FVector& Normal, const FVector2D& UV, const FVector& Tangent)
		{
			const int32 Index = Vertices.Add(ToWallSpace(Position, bAudienceOrder));
			Normals.Add(ToWallSpace(Normal, bAudienceOrder));
			// Reverse U with the geometry to keep video readable. Its tangent
			// then points opposite the reflected original tangent.
			UVs.Emplace(bAudienceOrder ? 1. - UV.X : UV.X, UV.Y);
			Colors.Add(FLinearColor::White);
			Tangents.Emplace(bAudienceOrder ? -ToWallSpace(Tangent, true) : Tangent, false);
			return Index;
		}

		void AddTriangle(int32 A, int32 B, int32 C)
		{
			if (bAudienceOrder) Swap(B, C);
			Triangles.Append({A, B, C});
		}
	};

	float SanitizeAngle(float Angle)
	{
		return FMath::IsFinite(Angle) ? FMath::RoundToFloat(FMath::Clamp(Angle, -90.f, 90.f) * 2.f) * .5f : 0.f;
	}

	void SanitizeBend(FTSAVLEDPanelBend& Bend)
	{
		Bend.Yaw = SanitizeAngle(Bend.Yaw);
		Bend.Pitch = SanitizeAngle(Bend.Pitch);
		Bend.CurveA = SanitizeAngle(Bend.CurveA);
		Bend.CurveB = SanitizeAngle(Bend.CurveB);
	}

	double SanitizeRoundRadiusMeters(double RadiusMeters)
	{
		return FMath::IsFinite(RadiusMeters)
			? FMath::Max(FMath::RoundToDouble(RadiusMeters * RadiusDecimalScale) / RadiusDecimalScale, 0.5)
			: 0.5;
	}

	float ConvertLegacyRadiusToAngleDegrees(double RadiusMeters, float PanelWidthCm)
	{
		if (!FMath::IsFinite(RadiusMeters) || FMath::IsNearlyZero(RadiusMeters))
		{
			return 0.0f;
		}
		const double HalfChordCm = FMath::Max(static_cast<double>(PanelWidthCm) * 0.25, 0.0001);
		const double RadiusCm = FMath::Max(FMath::Abs(RadiusMeters) * 100.0, HalfChordCm);
		const double TangentAngleRadians = FMath::Asin(FMath::Clamp(HalfChordCm / RadiusCm, 0.0, 1.0));
		return SanitizeAngle(static_cast<float>(FMath::Sign(RadiusMeters) * FMath::RadiansToDegrees(TangentAngleRadians * 2.0)));
	}

	float Cross2D(const FVector2D& A, const FVector2D& B)
	{
		return A.X * B.Y - A.Y * B.X;
	}

	void AddCornerSpanningArc(
		TArray<FVector2D>& Points,
		const FVector2D& Start,
		const FVector2D& End,
		const FVector2D& OppositeCorner,
		float WidthCm,
		float HeightCm,
		double RadiusMeters)
	{
		auto ToPhysical = [WidthCm, HeightCm](const FVector2D& Point)
		{
			return FVector2D(Point.X * WidthCm, Point.Y * HeightCm);
		};
		const FVector2D PhysicalStart = ToPhysical(Start);
		const FVector2D PhysicalEnd = ToPhysical(End);
		const FVector2D Midpoint = (PhysicalStart + PhysicalEnd) * 0.5f;
		const FVector2D Chord = PhysicalEnd - PhysicalStart;
		const double HalfChord = Chord.Size() * 0.5;
		const double RadiusCm = FMath::Max(SanitizeRoundRadiusMeters(RadiusMeters) * 100.0, HalfChord + 0.01);
		FVector2D BulgeDirection = ToPhysical(OppositeCorner) - Midpoint;
		if (!BulgeDirection.Normalize())
		{
			BulgeDirection = FVector2D(-Chord.Y, Chord.X).GetSafeNormal();
		}
		const double CenterDistance = FMath::Sqrt(FMath::Max(RadiusCm * RadiusCm - HalfChord * HalfChord, 0.0));
		const FVector2D Center = Midpoint - BulgeDirection * CenterDistance;
		const FVector2D StartVector = PhysicalStart - Center;
		const FVector2D EndVector = PhysicalEnd - Center;
		float SweepRadians = FMath::Atan2(Cross2D(StartVector, EndVector), FVector2D::DotProduct(StartVector, EndVector));
		if (FMath::IsNearlyZero(SweepRadians))
		{
			SweepRadians = PI;
		}

		for (int32 Step = 1; Step < RoundCornerSegments; ++Step)
		{
			const float Angle = SweepRadians * static_cast<float>(Step) / RoundCornerSegments;
			const float CosAngle = FMath::Cos(Angle);
			const float SinAngle = FMath::Sin(Angle);
			const FVector2D Rotated(
				StartVector.X * CosAngle - StartVector.Y * SinAngle,
				StartVector.X * SinAngle + StartVector.Y * CosAngle);
			const FVector2D PhysicalPoint = Center + Rotated;
			Points.Emplace(PhysicalPoint.X / WidthCm, PhysicalPoint.Y / HeightCm);
		}
	}

	TArray<FVector2D> MakePanelPolygon(ETSAVLEDPanelEdgeStyle Style, float WidthCm, float HeightCm, double RadiusMeters)
	{
		const FVector2D TopLeft(0.0f, 0.0f);
		const FVector2D TopRight(1.0f, 0.0f);
		const FVector2D BottomRight(1.0f, 1.0f);
		const FVector2D BottomLeft(0.0f, 1.0f);
		TArray<FVector2D> Points;
		switch (Style)
		{
		case ETSAVLEDPanelEdgeStyle::DiagonalTopLeft:
			return {TopLeft, TopRight, BottomLeft};
		case ETSAVLEDPanelEdgeStyle::DiagonalTopRight:
			return {TopLeft, TopRight, BottomRight};
		case ETSAVLEDPanelEdgeStyle::DiagonalBottomLeft:
			return {TopLeft, BottomRight, BottomLeft};
		case ETSAVLEDPanelEdgeStyle::DiagonalBottomRight:
			return {TopRight, BottomRight, BottomLeft};
		case ETSAVLEDPanelEdgeStyle::RoundTopLeft:
			Points = {TopLeft, TopRight};
			AddCornerSpanningArc(Points, TopRight, BottomLeft, BottomRight, WidthCm, HeightCm, RadiusMeters);
			Points.Add(BottomLeft);
			return Points;
		case ETSAVLEDPanelEdgeStyle::RoundTopRight:
			Points = {TopLeft, TopRight, BottomRight};
			AddCornerSpanningArc(Points, BottomRight, TopLeft, BottomLeft, WidthCm, HeightCm, RadiusMeters);
			return Points;
		case ETSAVLEDPanelEdgeStyle::RoundBottomLeft:
			Points = {TopLeft};
			AddCornerSpanningArc(Points, TopLeft, BottomRight, TopRight, WidthCm, HeightCm, RadiusMeters);
			Points.Append({BottomRight, BottomLeft});
			return Points;
		case ETSAVLEDPanelEdgeStyle::RoundBottomRight:
			Points = {TopRight, BottomRight, BottomLeft};
			AddCornerSpanningArc(Points, BottomLeft, TopRight, TopLeft, WidthCm, HeightCm, RadiusMeters);
			return Points;
		default:
			return {TopLeft, TopRight, BottomRight, BottomLeft};
		}
	}

	FVector ToWorldPoint(
		const FVector2D& Point,
		const FVector& Center,
		const FVector& Normal,
		const FVector& Horizontal,
		const FVector& VerticalUp,
		float Width,
		float Height,
		float DepthOffset)
	{
		return Center + Normal * DepthOffset + Horizontal * ((Point.X - 0.5f) * Width) + VerticalUp * ((0.5f - Point.Y) * Height);
	}

	FVector MapPanelPoint(
		const FVector2D& Point,
		const FVector& TopLeft,
		const FVector& TopRight,
		const FVector& BottomRight,
		const FVector& BottomLeft)
	{
		const FVector Top = FMath::Lerp(TopLeft, TopRight, Point.X);
		const FVector Bottom = FMath::Lerp(BottomLeft, BottomRight, Point.X);
		return FMath::Lerp(Top, Bottom, Point.Y);
	}

	FVector2D GetArcDisplacementCm(double StartAngleDegrees, double DeltaAngleDegrees, double ArcLengthCm)
	{
		const double DeltaRadians = FMath::DegreesToRadians(DeltaAngleDegrees);
		const double HalfDelta = DeltaRadians * 0.5;
		const double ChordScale = FMath::IsNearlyZero(HalfDelta) ? 1.0 : FMath::Sin(HalfDelta) / HalfDelta;
		const double ChordLength = ArcLengthCm * ChordScale;
		const double MidAngleRadians = FMath::DegreesToRadians(StartAngleDegrees + DeltaAngleDegrees * 0.5);
		return FVector2D(-FMath::Sin(MidAngleRadians) * ChordLength, FMath::Cos(MidAngleRadians) * ChordLength);
	}

	FVector2D GetInternalCurvePathPointCm(double NormalizedX, double PanelWidthCm, float AngleADegrees, float AngleBDegrees)
	{
		const double SafeX = FMath::Clamp(NormalizedX, 0.0, 1.0);
		const double HalfArcLength = PanelWidthCm * 0.5;
		if (SafeX <= 0.5)
		{
			return GetArcDisplacementCm(0.0, AngleADegrees * SafeX * 2.0, HalfArcLength * SafeX * 2.0);
		}
		const FVector2D FirstHalf = GetArcDisplacementCm(0.0, AngleADegrees, HalfArcLength);
		const double SecondAlpha = (SafeX - 0.5) * 2.0;
		return FirstHalf + GetArcDisplacementCm(AngleADegrees, AngleBDegrees * SecondAlpha, HalfArcLength * SecondAlpha);
	}

	FVector MapCurvedPanelPoint(
		const FVector2D& Point,
		const FVector& TopLeft,
		const FVector& TopRight,
		const FVector& BottomRight,
		const FVector& BottomLeft,
		bool bInternalCurveEnabled,
		float AngleADegrees,
		float AngleBDegrees,
		double TopCurveScale,
		double BottomCurveScale,
		float PanelWidthCm,
		const FVector& CurveStartHorizontal)
	{
		const FVector BasePoint = MapPanelPoint(Point, TopLeft, TopRight, BottomRight, BottomLeft);
		if (!bInternalCurveEnabled)
		{
			return BasePoint;
		}

		const FVector2D CurvePoint = GetInternalCurvePathPointCm(Point.X, PanelWidthCm, AngleADegrees, AngleBDegrees);
		const FVector2D CurveEndpoint = GetInternalCurvePathPointCm(1.0, PanelWidthCm, AngleADegrees, AngleBDegrees);
		const FVector Down = ((BottomLeft - TopLeft) + (BottomRight - TopRight)).GetSafeNormal();
		FVector Horizontal = CurveStartHorizontal - Down * FVector::DotProduct(CurveStartHorizontal, Down);
		if (!Horizontal.Normalize())
		{
			Horizontal = (TopRight - TopLeft).GetSafeNormal();
		}
		const FVector Normal = FVector::CrossProduct(Down, Horizontal).GetSafeNormal();
		const double CurveScale = FMath::Lerp(TopCurveScale, BottomCurveScale, Point.Y);
		const FVector TopPredictedEnd = TopLeft + Normal * CurveEndpoint.X + Horizontal * CurveEndpoint.Y;
		const FVector BottomPredictedEnd = BottomLeft + Normal * CurveEndpoint.X + Horizontal * CurveEndpoint.Y;
		const FVector TopCurvePoint = TopLeft + Normal * CurvePoint.X + Horizontal * CurvePoint.Y + (TopRight - TopPredictedEnd) * Point.X;
		const FVector BottomCurvePoint = BottomLeft + Normal * CurvePoint.X + Horizontal * CurvePoint.Y + (BottomRight - BottomPredictedEnd) * Point.X;
		return FMath::Lerp(BasePoint, FMath::Lerp(TopCurvePoint, BottomCurvePoint, Point.Y), CurveScale);
	}

	TArray<FVector2D> ClipPolygonAtX(const TArray<FVector2D>& Input, double BoundaryX, bool bKeepGreater)
	{
		TArray<FVector2D> Output;
		if (Input.IsEmpty())
		{
			return Output;
		}

		auto IsInside = [BoundaryX, bKeepGreater](const FVector2D& Point)
		{
			return bKeepGreater ? Point.X >= BoundaryX - UE_DOUBLE_SMALL_NUMBER : Point.X <= BoundaryX + UE_DOUBLE_SMALL_NUMBER;
		};
		FVector2D Previous = Input.Last();
		bool bPreviousInside = IsInside(Previous);
		for (const FVector2D& Current : Input)
		{
			const bool bCurrentInside = IsInside(Current);
			if (bCurrentInside != bPreviousInside)
			{
				const double Denominator = Current.X - Previous.X;
				const double Alpha = FMath::IsNearlyZero(Denominator) ? 0.0 : (BoundaryX - Previous.X) / Denominator;
				Output.Add(FMath::Lerp(Previous, Current, Alpha));
			}
			if (bCurrentInside)
			{
				Output.Add(Current);
			}
			Previous = Current;
			bPreviousInside = bCurrentInside;
		}
		return Output;
	}

	TArray<FVector2D> ClipPolygonToXRange(const TArray<FVector2D>& Polygon, double MinimumX, double MaximumX)
	{
		return ClipPolygonAtX(ClipPolygonAtX(Polygon, MinimumX, true), MaximumX, false);
	}

	void AppendFrontFace(
		FMeshBuffers& Mesh,
		const TArray<FVector2D>& Polygon,
		const FVector& TopLeft,
		const FVector& TopRight,
		const FVector& BottomRight,
		const FVector& BottomLeft,
		int32 Column,
		int32 Row,
		int32 Columns,
		int32 Rows,
		bool bInternalCurveEnabled,
		float AngleADegrees,
		float AngleBDegrees,
		double TopCurveScale,
		double BottomCurveScale,
		float PanelWidthCm,
		const FVector& CurveStartHorizontal)
	{
		auto AppendPolygon = [&](const TArray<FVector2D>& FacePolygon)
		{
			if (FacePolygon.Num() < 3)
			{
				return;
			}
			const int32 BaseIndex = Mesh.Vertices.Num();
			for (const FVector2D& Point : FacePolygon)
			{
				const FVector2D UV(1.0f - (Column + Point.X) / Columns, (Row + Point.Y) / Rows);
				const double SampleDistance = 0.0001;
				const FVector2D LeftSample(FMath::Max(Point.X - SampleDistance, 0.0), Point.Y);
				const FVector2D RightSample(FMath::Min(Point.X + SampleDistance, 1.0), Point.Y);
				const FVector2D TopSample(Point.X, FMath::Max(Point.Y - SampleDistance, 0.0));
				const FVector2D BottomSample(Point.X, FMath::Min(Point.Y + SampleDistance, 1.0));
				const FVector Left = MapCurvedPanelPoint(LeftSample, TopLeft, TopRight, BottomRight, BottomLeft, bInternalCurveEnabled, AngleADegrees, AngleBDegrees, TopCurveScale, BottomCurveScale, PanelWidthCm, CurveStartHorizontal);
				const FVector Right = MapCurvedPanelPoint(RightSample, TopLeft, TopRight, BottomRight, BottomLeft, bInternalCurveEnabled, AngleADegrees, AngleBDegrees, TopCurveScale, BottomCurveScale, PanelWidthCm, CurveStartHorizontal);
				const FVector Top = MapCurvedPanelPoint(TopSample, TopLeft, TopRight, BottomRight, BottomLeft, bInternalCurveEnabled, AngleADegrees, AngleBDegrees, TopCurveScale, BottomCurveScale, PanelWidthCm, CurveStartHorizontal);
				const FVector Bottom = MapCurvedPanelPoint(BottomSample, TopLeft, TopRight, BottomRight, BottomLeft, bInternalCurveEnabled, AngleADegrees, AngleBDegrees, TopCurveScale, BottomCurveScale, PanelWidthCm, CurveStartHorizontal);
				const FVector Horizontal = (Right - Left).GetSafeNormal();
				const FVector Down = (Bottom - Top).GetSafeNormal();
				const FVector Normal = FVector::CrossProduct(Down, Horizontal).GetSafeNormal();
				const FVector Position = MapCurvedPanelPoint(Point, TopLeft, TopRight, BottomRight, BottomLeft, bInternalCurveEnabled, AngleADegrees, AngleBDegrees, TopCurveScale, BottomCurveScale, PanelWidthCm, CurveStartHorizontal);
				Mesh.AddVertex(Position, Normal, UV, -Horizontal);
			}
			for (int32 Index = 1; Index + 1 < FacePolygon.Num(); ++Index)
			{
				Mesh.AddTriangle(BaseIndex, BaseIndex + Index, BaseIndex + Index + 1);
			}
		};

		if (!bInternalCurveEnabled || (FMath::IsNearlyZero(TopCurveScale) && FMath::IsNearlyZero(BottomCurveScale)) || (FMath::IsNearlyZero(AngleADegrees) && FMath::IsNearlyZero(AngleBDegrees)))
		{
			AppendPolygon(Polygon);
			return;
		}

		const int32 SegmentCount = InternalCurveSegmentsPerHalf * 2;
		for (int32 Segment = 0; Segment < SegmentCount; ++Segment)
		{
			const double MinimumX = static_cast<double>(Segment) / SegmentCount;
			const double MaximumX = static_cast<double>(Segment + 1) / SegmentCount;
			AppendPolygon(ClipPolygonToXRange(Polygon, MinimumX, MaximumX));
		}
	}

	using FSurfaceFrameSampler = TFunctionRef<void(const FVector2D&, FVector&, FVector&, FVector&, FVector&)>;
	float GetMaximumPolygonInset(const TArray<FVector2D>& Polygon, float Width, float Height);
	TArray<FVector2D> MakeInsetPolygon(const TArray<FVector2D>& Polygon, float Width, float Height, float Inset);

	void AppendCurvedCabinetBody(
		FMeshBuffers& Mesh,
		const TArray<FVector2D>& Polygon,
		FSurfaceFrameSampler SampleSurfaceFrame,
		float FrontClearanceCm,
		float RequestedCabinetDepthCm,
		float PanelWidthCm,
		float PanelHeightCm)
	{
		if (Polygon.Num() < 3)
		{
			return;
		}

		// Match the flat cabinet rule: travel inward along the panel surface by
		// exactly the same amount that the rear surface travels backward. Keeping
		// those distances equal produces a 45 degree cabinet face while sampling
		// both outlines from the curved panel preserves the internal arc.
		const float RequestedInset = FMath::Max(RequestedCabinetDepthCm, 0.1f);
		const float MaximumInset = GetMaximumPolygonInset(Polygon, PanelWidthCm, PanelHeightCm);
		const float AppliedInset = FMath::Min(RequestedInset, MaximumInset * 0.9f);
		const TArray<FVector2D> BackPolygon = MakeInsetPolygon(Polygon, PanelWidthCm, PanelHeightCm, AppliedInset);
		const int32 SegmentCount = InternalCurveSegmentsPerHalf * 2;
		auto AppendSurface = [&](const TArray<FVector2D>& SurfacePolygon, float DepthCm, bool bFrontFacing)
		{
			for (int32 Segment = 0; Segment < SegmentCount; ++Segment)
			{
				const double MinimumX = static_cast<double>(Segment) / SegmentCount;
				const double MaximumX = static_cast<double>(Segment + 1) / SegmentCount;
				const TArray<FVector2D> FacePolygon = ClipPolygonToXRange(SurfacePolygon, MinimumX, MaximumX);
				if (FacePolygon.Num() < 3)
				{
					continue;
				}

				const int32 BaseIndex = Mesh.Vertices.Num();
				for (const FVector2D& Point : FacePolygon)
				{
					FVector Position;
					FVector Normal;
					FVector Horizontal;
					FVector Down;
					SampleSurfaceFrame(Point, Position, Normal, Horizontal, Down);
					Mesh.AddVertex(
						Position - Normal * DepthCm,
						bFrontFacing ? Normal : -Normal,
						Point,
						bFrontFacing ? -Horizontal : Horizontal);
				}
				for (int32 Index = 1; Index + 1 < FacePolygon.Num(); ++Index)
				{
					if (bFrontFacing)
					{
						Mesh.AddTriangle(BaseIndex, BaseIndex + Index, BaseIndex + Index + 1);
					}
					else
					{
						Mesh.AddTriangle(BaseIndex, BaseIndex + Index + 1, BaseIndex + Index);
					}
				}
			}
		};

		AppendSurface(Polygon, FrontClearanceCm, true);
		AppendSurface(BackPolygon, FrontClearanceCm + AppliedInset, false);

		// Only the real polygon boundary is joined. Curve-segment boundaries are
		// tessellation seams, so closing each segment independently would create
		// internal walls and prevent the cabinet from reading as one curved bevel.
		for (int32 EdgeIndex = 0; EdgeIndex < Polygon.Num(); ++EdgeIndex)
		{
			const int32 NextEdgeIndex = (EdgeIndex + 1) % Polygon.Num();
			const FVector2D FrontEdgeStart = Polygon[EdgeIndex];
			const FVector2D FrontEdgeEnd = Polygon[NextEdgeIndex];
			const FVector2D BackEdgeStart = BackPolygon[EdgeIndex];
			const FVector2D BackEdgeEnd = BackPolygon[NextEdgeIndex];
			const bool bHorizontalCurvedEdge =
				FMath::IsNearlyEqual(FrontEdgeStart.Y, FrontEdgeEnd.Y)
				&& FMath::IsNearlyEqual(BackEdgeStart.Y, BackEdgeEnd.Y);
			const double BackMinimumX = FMath::Min(BackEdgeStart.X, BackEdgeEnd.X);
			const double BackMaximumX = FMath::Max(BackEdgeStart.X, BackEdgeEnd.X);
			const double CurveSpan = FMath::Max(
				FMath::Abs(FrontEdgeEnd.X - FrontEdgeStart.X),
				FMath::Abs(BackEdgeEnd.X - BackEdgeStart.X));
			const int32 EdgeSegmentCount = FMath::Max(1, FMath::CeilToInt(CurveSpan * SegmentCount));

			for (int32 EdgeSegment = 0; EdgeSegment < EdgeSegmentCount; ++EdgeSegment)
			{
				const double AlphaA = static_cast<double>(EdgeSegment) / EdgeSegmentCount;
				const double AlphaB = static_cast<double>(EdgeSegment + 1) / EdgeSegmentCount;
				const FVector2D FrontPointA = FMath::Lerp(FrontEdgeStart, FrontEdgeEnd, AlphaA);
				const FVector2D FrontPointB = FMath::Lerp(FrontEdgeStart, FrontEdgeEnd, AlphaB);
				FVector2D BackPointA = FMath::Lerp(BackEdgeStart, BackEdgeEnd, AlphaA);
				FVector2D BackPointB = FMath::Lerp(BackEdgeStart, BackEdgeEnd, AlphaB);
				if (bHorizontalCurvedEdge)
				{
					// The curve runs horizontally. Pair the front and rear outlines at
					// the same curve coordinate, clamping only the corner wedges to the
					// inset endpoints. This prevents a shorter rear arc from rotating the
					// top/bottom chamfer away from 45 degrees on tight curves.
					BackPointA.X = FMath::Clamp(FrontPointA.X, BackMinimumX, BackMaximumX);
					BackPointB.X = FMath::Clamp(FrontPointB.X, BackMinimumX, BackMaximumX);
				}

				auto GetOffsetPosition = [&](const FVector2D& Point, float DepthCm)
				{
					FVector Position;
					FVector Normal;
					FVector Horizontal;
					FVector Down;
					SampleSurfaceFrame(Point, Position, Normal, Horizontal, Down);
					return Position - Normal * DepthCm;
				};

				const FVector FrontA = GetOffsetPosition(FrontPointA, FrontClearanceCm);
				const FVector FrontB = GetOffsetPosition(FrontPointB, FrontClearanceCm);
				const FVector BackA = GetOffsetPosition(BackPointA, FrontClearanceCm + AppliedInset);
				const FVector BackB = GetOffsetPosition(BackPointB, FrontClearanceCm + AppliedInset);
				const FVector SideNormal = FVector::CrossProduct(FrontB - FrontA, BackA - FrontA).GetSafeNormal();
				const FVector SideTangent = (FrontB - FrontA).GetSafeNormal();
				const int32 SideBase = Mesh.Vertices.Num();
				Mesh.AddVertex(FrontA, SideNormal, FVector2D(FrontPointA.X, 0.0f), SideTangent);
				Mesh.AddVertex(FrontB, SideNormal, FVector2D(FrontPointB.X, 0.0f), SideTangent);
				Mesh.AddVertex(BackB, SideNormal, FVector2D(BackPointB.X, 1.0f), SideTangent);
				Mesh.AddVertex(BackA, SideNormal, FVector2D(BackPointA.X, 1.0f), SideTangent);
				if (!FVector::CrossProduct(BackB - FrontA, FrontB - FrontA).IsNearlyZero())
				{
					Mesh.AddTriangle(SideBase, SideBase + 2, SideBase + 1);
				}
				if (!FVector::CrossProduct(BackA - FrontA, BackB - FrontA).IsNearlyZero())
				{
					Mesh.AddTriangle(SideBase, SideBase + 3, SideBase + 2);
				}
			}
		}
	}

	float GetMaximumPolygonInset(const TArray<FVector2D>& Polygon, float Width, float Height)
	{
		if (Polygon.Num() < 3)
		{
			return 0.0f;
		}

		TArray<FVector2D> PhysicalPoints;
		PhysicalPoints.Reserve(Polygon.Num());
		FVector2D InteriorPoint = FVector2D::ZeroVector;
		float TwiceArea = 0.0f;
		for (int32 Index = 0; Index < Polygon.Num(); ++Index)
		{
			const FVector2D Point(Polygon[Index].X * Width, Polygon[Index].Y * Height);
			const FVector2D Next(Polygon[(Index + 1) % Polygon.Num()].X * Width, Polygon[(Index + 1) % Polygon.Num()].Y * Height);
			PhysicalPoints.Add(Point);
			InteriorPoint += Point;
			TwiceArea += Cross2D(Point, Next);
		}
		InteriorPoint /= Polygon.Num();
		const float Orientation = TwiceArea >= 0.0f ? 1.0f : -1.0f;
		float MaximumInset = TNumericLimits<float>::Max();
		for (int32 Index = 0; Index < PhysicalPoints.Num(); ++Index)
		{
			const FVector2D Point = PhysicalPoints[Index];
			const FVector2D Edge = PhysicalPoints[(Index + 1) % PhysicalPoints.Num()] - Point;
			const FVector2D InwardNormal = FVector2D(-Edge.Y * Orientation, Edge.X * Orientation).GetSafeNormal();
			MaximumInset = FMath::Min(MaximumInset, FVector2D::DotProduct(InteriorPoint - Point, InwardNormal));
		}
		return FMath::Max(MaximumInset, 0.0f);
	}

	TArray<FVector2D> MakeInsetPolygon(const TArray<FVector2D>& Polygon, float Width, float Height, float Inset)
	{
		TArray<FVector2D> PhysicalPoints;
		PhysicalPoints.Reserve(Polygon.Num());
		float TwiceArea = 0.0f;
		for (int32 Index = 0; Index < Polygon.Num(); ++Index)
		{
			const FVector2D Point(Polygon[Index].X * Width, Polygon[Index].Y * Height);
			const FVector2D Next(Polygon[(Index + 1) % Polygon.Num()].X * Width, Polygon[(Index + 1) % Polygon.Num()].Y * Height);
			PhysicalPoints.Add(Point);
			TwiceArea += Cross2D(Point, Next);
		}
		const float Orientation = TwiceArea >= 0.0f ? 1.0f : -1.0f;

		TArray<FVector2D> InsetPolygon;
		InsetPolygon.SetNumUninitialized(Polygon.Num());
		for (int32 Index = 0; Index < PhysicalPoints.Num(); ++Index)
		{
			const FVector2D Previous = PhysicalPoints[(Index + PhysicalPoints.Num() - 1) % PhysicalPoints.Num()];
			const FVector2D Point = PhysicalPoints[Index];
			const FVector2D Next = PhysicalPoints[(Index + 1) % PhysicalPoints.Num()];
			const FVector2D PreviousDirection = (Point - Previous).GetSafeNormal();
			const FVector2D NextDirection = (Next - Point).GetSafeNormal();
			const FVector2D PreviousNormal(-PreviousDirection.Y * Orientation, PreviousDirection.X * Orientation);
			const FVector2D NextNormal(-NextDirection.Y * Orientation, NextDirection.X * Orientation);
			const FVector2D PreviousLinePoint = Point + PreviousNormal * Inset;
			const FVector2D NextLinePoint = Point + NextNormal * Inset;
			const float Denominator = Cross2D(PreviousDirection, NextDirection);
			FVector2D InsetPoint;
			if (FMath::Abs(Denominator) > KINDA_SMALL_NUMBER)
			{
				const float PreviousDistance = Cross2D(NextLinePoint - PreviousLinePoint, NextDirection) / Denominator;
				InsetPoint = PreviousLinePoint + PreviousDirection * PreviousDistance;
			}
			else
			{
				FVector2D AverageNormal = PreviousNormal + NextNormal;
				if (!AverageNormal.Normalize())
				{
					AverageNormal = PreviousNormal;
				}
				InsetPoint = Point + AverageNormal * Inset;
			}
			InsetPolygon[Index] = FVector2D(InsetPoint.X / Width, InsetPoint.Y / Height);
		}
		return InsetPolygon;
	}

	void AppendChamferedCabinetBody(
		FMeshBuffers& Mesh,
		const TArray<FVector2D>& Polygon,
		const FVector& Center,
		const FVector& Normal,
		const FVector& Horizontal,
		const FVector& VerticalUp,
		float Width,
		float Height,
		float FrontDepth,
		float RequestedBackDepth)
	{
		// The rear outline is offset from every front edge by exactly the same
		// distance that it travels backward. This makes all cabinet sides true 45
		// degree faces, including internal panel edges and shaped boundaries.
		const float RequestedInset = FMath::Max(FrontDepth - RequestedBackDepth, 0.1f);
		const float MaximumInset = GetMaximumPolygonInset(Polygon, Width, Height);
		const float AppliedInset = FMath::Min(RequestedInset, MaximumInset * 0.9f);
		const float BackDepth = FrontDepth - AppliedInset;
		const TArray<FVector2D> BackPolygon = MakeInsetPolygon(Polygon, Width, Height, AppliedInset);
		const int32 BackBase = Mesh.Vertices.Num();
		for (const FVector2D& Point : BackPolygon)
		{
			Mesh.AddVertex(ToWorldPoint(Point, Center, Normal, Horizontal, VerticalUp, Width, Height, BackDepth), -Normal, Point, -Horizontal);
		}
		for (int32 Index = 1; Index + 1 < BackPolygon.Num(); ++Index)
		{
			Mesh.AddTriangle(BackBase, BackBase + Index + 1, BackBase + Index);
		}

		for (int32 Index = 0; Index < Polygon.Num(); ++Index)
		{
			const FVector2D A = Polygon[Index];
			const FVector2D B = Polygon[(Index + 1) % Polygon.Num()];
			const FVector2D BackA2D = BackPolygon[Index];
			const FVector2D BackB2D = BackPolygon[(Index + 1) % BackPolygon.Num()];
			const FVector FrontA = ToWorldPoint(A, Center, Normal, Horizontal, VerticalUp, Width, Height, FrontDepth);
			const FVector FrontB = ToWorldPoint(B, Center, Normal, Horizontal, VerticalUp, Width, Height, FrontDepth);
			const FVector BackA = ToWorldPoint(BackA2D, Center, Normal, Horizontal, VerticalUp, Width, Height, BackDepth);
			const FVector BackB = ToWorldPoint(BackB2D, Center, Normal, Horizontal, VerticalUp, Width, Height, BackDepth);
			const FVector SideNormal = FVector::CrossProduct(FrontB - FrontA, BackA - FrontA).GetSafeNormal();
			const FVector SideTangent = (FrontB - FrontA).GetSafeNormal();
			const int32 SideBase = Mesh.Vertices.Num();
			Mesh.AddVertex(FrontA, SideNormal, FVector2D(0.0f, 0.0f), SideTangent);
			Mesh.AddVertex(FrontB, SideNormal, FVector2D(1.0f, 0.0f), SideTangent);
			Mesh.AddVertex(BackB, SideNormal, FVector2D(1.0f, 1.0f), SideTangent);
			Mesh.AddVertex(BackA, SideNormal, FVector2D(0.0f, 1.0f), SideTangent);
			Mesh.AddTriangle(SideBase, SideBase + 2, SideBase + 1);
			Mesh.AddTriangle(SideBase, SideBase + 3, SideBase + 2);
		}
	}

	void AppendChamferedEdge(
		FMeshBuffers& Mesh,
		const FVector& FrontA,
		const FVector& FrontB,
		const FVector& SurfaceNormal,
		const FVector& InwardDirection,
		float ChamferSize)
	{
		const FVector RearA = FrontA - SurfaceNormal * ChamferSize + InwardDirection * ChamferSize;
		const FVector RearB = FrontB - SurfaceNormal * ChamferSize + InwardDirection * ChamferSize;
		const FVector Tangent = (FrontB - FrontA).GetSafeNormal();
		const FVector FaceNormal = FVector::CrossProduct(RearB - FrontA, FrontB - FrontA).GetSafeNormal();
		const int32 BaseIndex = Mesh.Vertices.Num();
		Mesh.AddVertex(FrontA, FaceNormal, FVector2D(0.0f, 0.0f), Tangent);
		Mesh.AddVertex(FrontB, FaceNormal, FVector2D(1.0f, 0.0f), Tangent);
		Mesh.AddVertex(RearB, FaceNormal, FVector2D(1.0f, 1.0f), Tangent);
		Mesh.AddVertex(RearA, FaceNormal, FVector2D(0.0f, 1.0f), Tangent);
		Mesh.AddTriangle(BaseIndex, BaseIndex + 1, BaseIndex + 2);
		Mesh.AddTriangle(BaseIndex, BaseIndex + 2, BaseIndex + 3);
	}

	void AppendChamferedEdgeVariable(
		FMeshBuffers& Mesh,
		const FVector& FrontA,
		const FVector& FrontB,
		const FVector& SurfaceNormalA,
		const FVector& SurfaceNormalB,
		const FVector& InwardDirectionA,
		const FVector& InwardDirectionB,
		float ChamferSize)
	{
		const FVector RearA = FrontA - SurfaceNormalA * ChamferSize + InwardDirectionA * ChamferSize;
		const FVector RearB = FrontB - SurfaceNormalB * ChamferSize + InwardDirectionB * ChamferSize;
		const FVector Tangent = (FrontB - FrontA).GetSafeNormal();
		const FVector FaceNormal = FVector::CrossProduct(RearB - FrontA, FrontB - FrontA).GetSafeNormal();
		const int32 BaseIndex = Mesh.Vertices.Num();
		Mesh.AddVertex(FrontA, FaceNormal, FVector2D(0.0f, 0.0f), Tangent);
		Mesh.AddVertex(FrontB, FaceNormal, FVector2D(1.0f, 0.0f), Tangent);
		Mesh.AddVertex(RearB, FaceNormal, FVector2D(1.0f, 1.0f), Tangent);
		Mesh.AddVertex(RearA, FaceNormal, FVector2D(0.0f, 1.0f), Tangent);
		Mesh.AddTriangle(BaseIndex, BaseIndex + 1, BaseIndex + 2);
		Mesh.AddTriangle(BaseIndex, BaseIndex + 2, BaseIndex + 3);
	}

	struct FPanelGrid : FTSAVLEDShape
	{
		TArray<FVector> FrontGrid, FlatOverrideGrid;
		TArray<bool> FlatOverrideGridValid;
		TArray<float> ColumnStartYaws, ColumnYaws, SeamOnlyColumnYaws, RowPitches;

		explicit FPanelGrid(const ATSAVLEDWall& Wall) { ReadShape(Wall); }
		explicit FPanelGrid(const FTSAVLEDShape& Shape) : FTSAVLEDShape(Shape)
		{
			PanelWidthCm = FMath::Max(10.f, Shape.PanelWidthCm);
			PanelHeightCm = FMath::Max(10.f, Shape.PanelHeightCm);
			WallDepthCm = FMath::Max(1.f, Shape.WallDepthCm);
			BorderCm = FMath::Max(0.f, Shape.BorderCm);
			PanelGapCm = FMath::Max(0.f, Shape.PanelGapCm);
		}

		static bool CanPreview(const FTSAVLEDShape& Shape)
		{
			return Shape.Columns >= 1 && Shape.Rows >= 1 && Shape.Columns <= 64 && Shape.Rows <= 64 &&
				FMath::IsFinite(Shape.PanelWidthCm) && FMath::IsFinite(Shape.PanelHeightCm) &&
				FMath::IsFinite(Shape.WallDepthCm) && FMath::IsFinite(Shape.BorderCm) && FMath::IsFinite(Shape.PanelGapCm);
		}
		void BuildColumnTransforms(TArray<FVector>& OutFrontCenters, TArray<float>& OutYawDegrees) const;
		void BuildColumnPath(TArray<FVector>& OutEdgePositions, TArray<float>& OutStartYawDegrees, TArray<float>& OutEndYawDegrees, bool bIncludeInternalCurves) const;
		void BuildRowTransforms(TArray<FVector>& OutFrontCenters, TArray<float>& OutPitchDegrees) const;
		void BuildGrid();

		bool DoesRowIgnoreColumnCurves(int32 Row) const
		{
			return RowIgnoreInternalColumnCurves.IsValidIndex(Row) && RowIgnoreInternalColumnCurves[Row];
		}

		int32 GridIndex(int32 EdgeColumn, int32 EdgeRow) const { return EdgeRow * (Columns + 1) + EdgeColumn; }

		ETSAVLEDPanelEdgeStyle Style(int32 Column, int32 Row) const
		{
			if (Column < 0 || Column >= Columns || Row < 0 || Row >= Rows) return ETSAVLEDPanelEdgeStyle::Disabled;
			const int32 Index = Row * Columns + Column;
			return PanelEdgeStyles.IsValidIndex(Index) ? PanelEdgeStyles[Index] : ETSAVLEDPanelEdgeStyle::Square;
		}

		bool IsPanelEnabled(int32 Column, int32 Row) const { return Style(Column, Row) != ETSAVLEDPanelEdgeStyle::Disabled; }

		bool UseRectangularTrim(int32 Column, int32 Row) const
		{
			// Shaped backdrop cabinets already have a chamfer following their
			// polygon. A full straight trim would cross the missing corner.
			return !bAudienceOrder || Style(Column, Row) == ETSAVLEDPanelEdgeStyle::Square;
		}

		bool HasOverride(int32 Column, int32 Row) const
		{
			const int32 Index = Row * Columns + Column;
			return PanelBends.IsValidIndex(Index) && PanelBends[Index].bEnabled;
		}

		/** A rotated cabinet no longer shares its neighbors' edges. Close the exposed trim on both sides. */
		bool Connected(int32 Column, int32 Row, int32 AdjColumn, int32 AdjRow) const
		{
			return IsPanelEnabled(AdjColumn, AdjRow) && !HasOverride(Column, Row) && !HasOverride(AdjColumn, AdjRow)
				&& DoesRowIgnoreColumnCurves(Row) == DoesRowIgnoreColumnCurves(AdjRow);
		}
	};

	/** One occupied cabinet in the shared hinge grid. The renderer and planner use the same surface samples. */
	struct FPanelSample
	{
		FVector TopLeft, TopRight, BottomRight, BottomLeft, CurveStartHorizontal;
		float Width, AngleA, AngleB;
		bool bCurved;

		FPanelSample(const FPanelGrid& Grid, int32 Column, int32 Row)
		{
			const int32 TL = Grid.GridIndex(Column, Row);
			const int32 BL = Grid.GridIndex(Column, Row + 1);
			const bool bFlat = Grid.DoesRowIgnoreColumnCurves(Row);
			const auto& Points = bFlat && Grid.FlatOverrideGridValid[TL] && Grid.FlatOverrideGridValid[TL+1] &&
				Grid.FlatOverrideGridValid[BL] && Grid.FlatOverrideGridValid[BL+1] ? Grid.FlatOverrideGrid : Grid.FrontGrid;
			TopLeft = Points[TL];
			TopRight = Points[TL+1];
			BottomLeft = Points[BL];
			BottomRight = Points[BL+1];
			Width = Grid.PanelWidthCm;
			const FTSAVLEDPanelBend Bend = Grid.GetEffectiveBend(Column, Row);
			AngleA = Bend.CurveA;
			AngleB = Bend.CurveB;
			bCurved = !FMath::IsNearlyZero(AngleA) || !FMath::IsNearlyZero(AngleB);
			CurveStartHorizontal = FRotator(0.f, Grid.ColumnStartYaws[Column], 0.f).RotateVector(FVector::YAxisVector);
			if (!Bend.bEnabled) return;

			// Keep the grid untouched. A local override pivots about the cabinet
			// body center, so no edit can propagate across a row or an opening.
			FVector Across = (TopRight - TopLeft) + (BottomRight - BottomLeft);
			if (!Across.Normalize()) Across = CurveStartHorizontal;
			FVector Up = (TopLeft - BottomLeft) + (TopRight - BottomRight);
			if (!Up.Normalize()) Up = FVector::ZAxisVector;
			const FQuat Basis = FRotationMatrix::MakeFromYZ(Across, Up).ToQuat();
			const FQuat Rotation = Basis * FRotator(Bend.Pitch, Bend.Yaw, 0.f).Quaternion();
			const FVector FrontOffset(Grid.WallDepthCm * .5 + .2, 0., 0.);
			const FVector Center = (TopLeft + TopRight + BottomLeft + BottomRight) * .25
				- Basis.RotateVector(FrontOffset) + Rotation.RotateVector(FrontOffset);

			// Preserve the developed width of both circular halves. Align their
			// chord, rather than the incoming tangent, to the local cabinet yaw.
			const FVector2D End = GetInternalCurvePathPointCm(1., Width, AngleA, AngleB);
			const double ChordYaw = FMath::RadiansToDegrees(FMath::Atan2(-End.X, End.Y));
			CurveStartHorizontal = Rotation.RotateVector(FRotator(0., -ChordYaw, 0.).RotateVector(FVector::YAxisVector));
			const FVector HalfWidth = Rotation.RotateVector(FVector::YAxisVector) * (.5 * End.Size());
			const FVector HalfHeight = Rotation.RotateVector(FVector::ZAxisVector) * (.5 * Grid.PanelHeightCm);
			TopLeft = Center + HalfHeight - HalfWidth;
			TopRight = Center + HalfHeight + HalfWidth;
			BottomLeft = Center - HalfHeight - HalfWidth;
			BottomRight = Center - HalfHeight + HalfWidth;
		}

		FVector PointAt(const FVector2D& UV) const
		{
			return MapCurvedPanelPoint(UV, TopLeft, TopRight, BottomRight, BottomLeft, bCurved, AngleA, AngleB, 1., 1., Width, CurveStartHorizontal);
		}

		void FrameAt(const FVector2D& UV, FVector& Position, FVector& Normal, FVector& Horizontal, FVector& Down) const
		{
			const double Step = .0001;
			Position = PointAt(UV);
			Horizontal = (PointAt({FMath::Min(UV.X + Step, 1.), UV.Y}) - PointAt({FMath::Max(UV.X - Step, 0.), UV.Y})).GetSafeNormal();
			Down = (PointAt({UV.X, FMath::Min(UV.Y + Step, 1.)}) - PointAt({UV.X, FMath::Max(UV.Y - Step, 0.)})).GetSafeNormal();
			Normal = FVector::CrossProduct(Down, Horizontal).GetSafeNormal();
		}
	};

	// Cabinet faces are linear between successive vertical slices in the mesh.
	// Only their perimeter points are needed for bounds, never an index buffer.
	FBox MeasurePanel(const FPanelGrid& Grid, const FPanelSample& Sample, int32 Column, int32 Row)
	{
		FBox Box(ForceInit);
		const float Width = Grid.PanelWidthCm, Height = Grid.PanelHeightCm, Depth = Grid.WallDepthCm;
		const float Chamfer = FMath::Min3(Grid.BorderCm, Depth, FMath::Min(Width, Height)*.45f);
		const auto Polygon = MakePanelPolygon(Grid.Style(Column, Row), Width, Height, Grid.RoundEdgeRadiusMeters);
		const float BodyW = Sample.bCurved ? Width : FMath::Max(1.f, Width - Grid.PanelGapCm);
		const float BodyH = Sample.bCurved ? Height : FMath::Max(1.f, Height - Grid.PanelGapCm);
		const float Inset = FMath::Min(Depth, GetMaximumPolygonInset(Polygon, BodyW, BodyH) * .9f);
		const auto Rear = MakeInsetPolygon(Polygon, BodyW, BodyH, Inset);
		const FVector& TL = Sample.TopLeft;
		const FVector& TR = Sample.TopRight;
		const FVector& BL = Sample.BottomLeft;
		const FVector& BR = Sample.BottomRight;
		const FVector Horizontal = ((TR - TL) + (BR - BL)).GetSafeNormal();
		const FVector Down = ((BL - TL) + (BR - TR)).GetSafeNormal();
		const FVector Normal = FVector::CrossProduct(Down, Horizontal).GetSafeNormal();
		const int32 Segments = InternalCurveSegmentsPerHalf * 2;
		if (!Sample.bCurved)
		{
			const FVector Center = (TL + TR + BL + BR)*.25 - Normal*(Depth*.5f + .2f);
			for (int32 I = 0; I < Polygon.Num(); ++I)
			{
				Box += Sample.PointAt(Polygon[I]);
				Box += ToWorldPoint(Polygon[I], Center, Normal, Horizontal, -Down, BodyW, BodyH, Depth*.5f);
				Box += ToWorldPoint(Rear[I], Center, Normal, Horizontal, -Down, BodyW, BodyH, Depth*.5f-Inset);
			}
		}
		else
		{
			// Include the exact cut points from the same 24 slices as the curved
			// body as well as the end points of each rounded or diagonal edge.
			auto Outline = [&](const TArray<FVector2D>& Points, float Offset)
			{
				auto Include = [&](FVector2D UV)
				{
					FVector P,N,H,D;
					Sample.FrameAt(UV,P,N,H,D);
					if (Offset == 0.f) Box += P;
					Box += P - N*(Offset + .2f);
				};
				for (int32 I = 0; I < Points.Num(); ++I)
				{
					const FVector2D A = Points[I], B = Points[(I+1)%Points.Num()];
					Include(A);
					const int32 First = FMath::FloorToInt(FMath::Min(A.X,B.X)*Segments)+1;
					const int32 Last = FMath::CeilToInt(FMath::Max(A.X,B.X)*Segments)-1;
					for (int32 J = First; J <= Last; ++J)
						Include(FMath::Lerp(A,B,(double(J)/Segments-A.X)/(B.X-A.X)));
					// The bevel strips subdivide sloping edges independently of
					// the face cuts. Horizontal strips already use those cuts.
					if (!FMath::IsNearlyEqual(A.Y,B.Y))
					{
						const int32 Next = (I + 1) % Polygon.Num();
						const double Span = FMath::Max(FMath::Abs(Polygon[Next].X - Polygon[I].X), FMath::Abs(Rear[Next].X - Rear[I].X));
						const int32 Steps = FMath::CeilToInt(Span*Segments);
						for (int32 J = 1; J < Steps; ++J) Include(FMath::Lerp(A,B,double(J)/Steps));
					}
				}
			};
			Outline(Polygon,0.f);
			Outline(Rear,Inset);
		}

		if (Chamfer <= 0.f || !Grid.UseRectangularTrim(Column, Row)) return Box;
		auto Edge = [&](bool bVertical, bool bFar)
		{
			const int32 Count = !bVertical && Sample.bCurved ? Segments : 1;
			for (int32 I = 0; I <= Count; ++I)
			{
				const double U = double(I)/Count, End = bFar ? 1. : 0.;
				const FVector2D UV = bVertical ? FVector2D(End,U) : FVector2D(U,End);
				FVector P, N = Normal, H = Horizontal, D = Down;
				if (Sample.bCurved) Sample.FrameAt(UV,P,N,H,D);
				else P = Sample.PointAt(UV);
				Box += P;
				Box += P - N*Chamfer + (bVertical ? H : D)*(bFar ? -Chamfer : Chamfer);
			}
		};
		if (!Grid.Connected(Column,Row,Column,Row-1)) Edge(false,false);
		if (!Grid.Connected(Column,Row,Column,Row+1)) Edge(false,true);
		if (!Grid.Connected(Column,Row,Column-1,Row)) Edge(true,false);
		if (!Grid.Connected(Column,Row,Column+1,Row)) Edge(true,true);
		return Box;
	}

	// Follow the rear of each occupied base edge. Subdivide curved cabinets
	// and constrain every rotated shoe to the footprint used by stage fit.
	static void AddRail(const FPanelGrid& Grid, const FPanelSample& Sample, int32 Column, int32 Row,
		const TArray<FVector2D>& Polygon, TArray<FTransform>& Rails)
	{
		double Left = 1., Right = 0.;
		for (const auto& UV : Polygon)
			if (FMath::IsNearlyEqual(UV.Y,1.))
			{
				Left = FMath::Min(Left, UV.X);
				Right = FMath::Max(Right, UV.X);
			}
		if (Right <= Left) return;
		const FBox Bounds = MeasurePanel(Grid, Sample, Column, Row);
		const int32 Segments = Sample.bCurved ? 8 : 1;
		const double Width = (Right - Left) * Grid.PanelWidthCm / Segments;
		const double Height = FMath::Min(3., Grid.PanelHeightCm * .12);
		const double Depth = FMath::Min(5., Grid.WallDepthCm * .55);
		const FVector Size(Depth, Width * .95, Height);
		for (int32 I=0; I<Segments; ++I)
		{
			FVector P,N,H,D;
			Sample.FrameAt({FMath::Lerp(Left,Right,(I+.5)/Segments),1.},P,N,H,D);
			if (N.IsNearlyZero()) continue;
			const FQuat Rotation = FRotationMatrix::MakeFromYZ(H,-D).ToQuat();
			const FVector Half = FBox(Size * -.5, Size * .5).TransformBy(FTransform(Rotation)).GetExtent();
			const FVector Min = Bounds.Min + Half, Max = Bounds.Max - Half;
			if (Min.X>Max.X || Min.Y>Max.Y || Min.Z>Max.Z) continue;
			const FVector Center = P - N*(Grid.WallDepthCm - Depth*.5) - D*(Height*.5);
			const FVector Clamped = FBox(Min,Max).GetClosestPointTo(Center);
			// Y reflection on both sides of the rail rotation preserves positive scale.
			const FQuat Orientation = Grid.bAudienceOrder ? FQuat(-Rotation.X, Rotation.Y, -Rotation.Z, Rotation.W) : Rotation;
			Rails.Emplace(Orientation, ToWallSpace(Clamped, Grid.bAudienceOrder), Size * .01);
		}
	}
}

FTSAVLEDPanelBend FTSAVLEDShape::GetEffectiveBend(int32 Column, int32 Row) const
{
	using namespace TSAVLEDWall::Private;
	FTSAVLEDPanelBend Bend;
	if (Column < 0 || Column >= Columns || Row < 0 || Row >= Rows) return Bend;
	const int32 Index = Row * Columns + Column;
	if (PanelBends.IsValidIndex(Index) && PanelBends[Index].bEnabled)
	{
		Bend = PanelBends[Index];
	}
	else if (ColumnInternalCurveEnabled.IsValidIndex(Column) && ColumnInternalCurveEnabled[Column] &&
		!(RowIgnoreInternalColumnCurves.IsValidIndex(Row) && RowIgnoreInternalColumnCurves[Row]))
	{
		if (ColumnInternalCurveAngleADegrees.IsValidIndex(Column)) Bend.CurveA = ColumnInternalCurveAngleADegrees[Column];
		if (ColumnInternalCurveAngleBDegrees.IsValidIndex(Column)) Bend.CurveB = ColumnInternalCurveAngleBDegrees[Column];
	}
	SanitizeBend(Bend);
	return Bend;
}

bool FTSAVLEDShape::PixelMapFits(int32 W,int32 H,FIntPoint Pixels,FIntPoint Canvas,FIntPoint Origin,
	const TArray<FIntPoint>& Offsets,const TArray<ETSAVLEDPanelEdgeStyle>& Styles)
{
	if (W<1 || W>64 || H<1 || H>64 || Pixels.X<1 || Pixels.Y<1 || Origin.X<0 || Origin.Y<0 ||
		Canvas.X<1 || Canvas.Y<1) return false;
	if (Offsets.IsEmpty()) return int64(Origin.X)+int64(W)*Pixels.X<=Canvas.X && int64(Origin.Y)+int64(H)*Pixels.Y<=Canvas.Y;
	if (Offsets.Num()!=W*H) return false;
	for (int32 I=0; I<Offsets.Num(); ++I)
	{
		if (Styles.IsValidIndex(I) && Styles[I]==ETSAVLEDPanelEdgeStyle::Disabled) continue;
		const int64 X=int64(Origin.X)+Offsets[I].X, Y=int64(Origin.Y)+Offsets[I].Y;
		if (X<0 || Y<0 || X+Pixels.X>Canvas.X || Y+Pixels.Y>Canvas.Y) return false;
	}
	return true;
}

bool ATSAVLEDWall::IsCanvasMappingValid() const
{
	return !bUseCanvasMapping || FTSAVLEDShape::PixelMapFits(Columns,Rows,GetEffectivePanelResolution(),
		CanvasResolution,CanvasPosition,CabinetPixelOffsets,PanelEdgeStyles);
}

void FTSAVLEDShape::ReadShape(const ATSAVLEDWall& Wall)
{
	Columns = Wall.Columns;
	Rows = Wall.Rows;
	PanelWidthCm = Wall.GetEffectivePanelWidthCm();
	PanelHeightCm = Wall.GetEffectivePanelHeightCm();
	WallDepthCm = Wall.GetEffectivePanelDepthCm();
	BorderCm = Wall.GetEffectiveBorderCm();
	PanelGapCm = Wall.PanelGapCm;
	RoundEdgeRadiusMeters = Wall.RoundEdgeRadiusMeters;
	ColumnSeamAnglesDegrees = Wall.ColumnSeamAnglesDegrees;
	RowSeamAnglesDegrees = Wall.RowSeamAnglesDegrees;
	ColumnInternalCurveEnabled = Wall.ColumnInternalCurveEnabled;
	ColumnInternalCurveAngleADegrees = Wall.ColumnInternalCurveAngleADegrees;
	ColumnInternalCurveAngleBDegrees = Wall.ColumnInternalCurveAngleBDegrees;
	RowIgnoreInternalColumnCurves = Wall.RowIgnoreInternalColumnCurves;
	PanelEdgeStyles = Wall.PanelEdgeStyles;
	StylesBeforeBlank = Wall.StylesBeforeBlank;
	PanelBends = Wall.PanelBends;
	CabinetPixelOffsets = Wall.CabinetPixelOffsets;
	CabinetDataLinks = Wall.CabinetDataLinks;
	bAudienceOrder = Wall.bAudienceOrder;
}

void FTSAVLEDShape::ApplyShape(ATSAVLEDWall& Wall) const
{
	Wall.bUsePanelDefinition = false;
	Wall.ColumnAnglesDegrees.Reset();
	Wall.ColumnInternalCurveRadiusAMeters.Reset();
	Wall.ColumnInternalCurveRadiusBMeters.Reset();
	Wall.Columns = Columns;
	Wall.Rows = Rows;
	Wall.PanelWidthCm = PanelWidthCm;
	Wall.PanelHeightCm = PanelHeightCm;
	Wall.WallDepthCm = WallDepthCm;
	Wall.BorderCm = BorderCm;
	Wall.PanelGapCm = PanelGapCm;
	Wall.RoundEdgeRadiusMeters = RoundEdgeRadiusMeters;
	Wall.ColumnSeamAnglesDegrees = ColumnSeamAnglesDegrees;
	Wall.RowSeamAnglesDegrees = RowSeamAnglesDegrees;
	Wall.ColumnInternalCurveEnabled = ColumnInternalCurveEnabled;
	Wall.ColumnInternalCurveAngleADegrees = ColumnInternalCurveAngleADegrees;
	Wall.ColumnInternalCurveAngleBDegrees = ColumnInternalCurveAngleBDegrees;
	Wall.RowIgnoreInternalColumnCurves = RowIgnoreInternalColumnCurves;
	Wall.PanelEdgeStyles = PanelEdgeStyles;
	Wall.StylesBeforeBlank = StylesBeforeBlank;
	Wall.PanelBends = PanelBends;
	Wall.CabinetPixelOffsets = CabinetPixelOffsets;
	Wall.CabinetDataLinks = CabinetDataLinks;
	Wall.bAudienceOrder = bAudienceOrder;
	// Empty curve values in legacy layouts have a special 30-degree fallback.
	// A new draft uses zero for any unfilled half, just like the plan trace.
	Wall.ColumnInternalCurveAngleADegrees.SetNum(FMath::Clamp(Columns,1,64));
	Wall.ColumnInternalCurveAngleBDegrees.SetNum(FMath::Clamp(Columns,1,64));
}

ATSAVLEDWall::ATSAVLEDWall()
{
	Backing = CreateGeometryComponent(TEXT("Wall Backing"), true);
	TopBorder = CreateGeometryComponent(TEXT("Top Border"), false);
	BottomBorder = CreateGeometryComponent(TEXT("Bottom Border"), false);
	LeftBorder = CreateGeometryComponent(TEXT("Left Border"), false);
	RightBorder = CreateGeometryComponent(TEXT("Right Border"), false);

	PanelSeams = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("Panel Seams"));
	PanelSeams->SetupAttachment(SceneRoot);
	PanelSeams->SetMobility(EComponentMobility::Movable);
	PanelSeams->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PanelSeams->SetGenerateOverlapEvents(false);

	ShapedWallMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Shaped Wall Mesh"));
	ShapedWallMesh->SetupAttachment(SceneRoot);
	ShapedWallMesh->SetMobility(EComponentMobility::Movable);
	ShapedWallMesh->SetGenerateOverlapEvents(false);
	ShapedWallMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	ShapedWallMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		PanelSeams->SetStaticMesh(CubeMesh.Object);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	TowerFrame = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FT8045 frame"));
	TowerHardware = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FT8045 hardware"));
	TowerTrim = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FT8045 safety pins"));
	TowerRollers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FT8045 rollers"));
	FlyBars = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LED fly bars"));
	TrussChords = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LED F34 chords and shackles"));
	ShacklePins = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LED shackle pins"));
	SteelSlings = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LED GAC Flex wire rope cores"));
	for (auto* Mesh : { TowerFrame.Get(), TowerHardware.Get(), TowerTrim.Get(), TowerRollers.Get(),
		FlyBars.Get(), TrussChords.Get(), ShacklePins.Get(), SteelSlings.Get() })
	{
		Mesh->SetupAttachment(SceneRoot);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCanEverAffectNavigation(false);
		// Tilting or resizing a screen cannot tip or scale the real-world towers.
		Mesh->SetAbsolute(false, true, true);
		Mesh->SetStaticMesh(Mesh == TowerFrame.Get() || Mesh == TowerTrim.Get() || Mesh == FlyBars.Get() || Mesh == ShacklePins.Get() ? CubeMesh.Object : Cylinder.Object);
	}
}

void ATSAVLEDWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateGeometry();
}

float ATSAVLEDWall::GetWallWidthCm() const
{
	const int32 SafeColumns = FMath::Clamp(Columns, 1, 64);
	return SafeColumns * GetEffectivePanelWidthCm() + 2.0f * GetEffectiveBorderCm();
}

float ATSAVLEDWall::GetWallHeightCm() const
{
	const int32 SafeRows = FMath::Clamp(Rows, 1, 64);
	return SafeRows * GetEffectivePanelHeightCm() + 2.0f * GetEffectiveBorderCm();
}

FIntPoint ATSAVLEDWall::GetWallResolutionPixels() const
{
	return GetNativePixelResolution();
}

FVector2D ATSAVLEDWall::GetPanelPixelPitchMm() const
{
	const FIntPoint PanelResolution = GetEffectivePanelResolution();
	return FVector2D(
		GetEffectivePanelWidthCm() * 10.0f / PanelResolution.X,
		GetEffectivePanelHeightCm() * 10.0f / PanelResolution.Y);
}

float ATSAVLEDWall::GetColumnAngleDegrees(int32 Column) const
{
	TArray<FVector> ColumnCenters;
	TArray<float> ColumnYaws;
	TSAVLEDWall::Private::FPanelGrid(*this).BuildColumnTransforms(ColumnCenters, ColumnYaws);
	return ColumnYaws.IsValidIndex(Column) ? (bAudienceOrder ? -ColumnYaws[Column] : ColumnYaws[Column]) : 0.0f;
}

float ATSAVLEDWall::GetRowAngleDegrees(int32 Row) const
{
	TArray<FVector> RowCenters;
	TArray<float> RowPitches;
	TSAVLEDWall::Private::FPanelGrid(*this).BuildRowTransforms(RowCenters, RowPitches);
	return RowPitches.IsValidIndex(Row) ? RowPitches[Row] : 0.0f;
}

ETSAVLEDPanelEdgeStyle ATSAVLEDWall::GetPanelEdgeStyle(int32 Column, int32 Row) const
{
	const int32 Index = Row * FMath::Clamp(Columns, 1, 64) + Column;
	return PanelEdgeStyles.IsValidIndex(Index) ? PanelEdgeStyles[Index] : ETSAVLEDPanelEdgeStyle::Square;
}

TArray<FVector2D> ATSAVLEDWall::ProofFace(int32 Column, int32 Row) const
{
	if (!IsPanelEnabled(Column, Row)) return {};
	auto Face = TSAVLEDWall::Private::MakePanelPolygon(GetPanelEdgeStyle(Column, Row),
		GetEffectivePanelWidthCm(), GetEffectivePanelHeightCm(), RoundEdgeRadiusMeters);
	if (!bAudienceOrder)
	{
		for (auto& Point : Face) Point.X = 1. - Point.X;
		Algo::Reverse(Face);
	}
	return Face;
}

bool ATSAVLEDWall::IsPanelEnabled(int32 Column, int32 Row) const
{
	return Column >= 0 && Column < FMath::Clamp(Columns, 1, 64) &&
		Row >= 0 && Row < FMath::Clamp(Rows, 1, 64) &&
		GetPanelEdgeStyle(Column, Row) != ETSAVLEDPanelEdgeStyle::Disabled;
}

void ATSAVLEDWall::SetDiagnosticTexture(UTexture* Texture)
{
	// Diagnostic plates address physical cabinets, independent of input video offsets.
	const bool bRebuildUVs = HasDiagnosticTexture() != (Texture != nullptr)
		&& bUseCanvasMapping && CabinetPixelOffsets.Num() == Columns * Rows;
	Super::SetDiagnosticTexture(Texture);
	if (bRebuildUVs) UpdateGeometry();
}

void ATSAVLEDWall::RebuildPanelLayout()
{
#if WITH_EDITOR
	RerunConstructionScripts();
#else
	RefreshMedia();
	UpdateGeometry();
#endif
}

void ATSAVLEDWall::WriteSupportState(FJsonObject& Root) const
{
	Root.SetBoolField(TEXT("blackFlownTruss"), bBlackFlownTruss);
}

bool ATSAVLEDWall::ReadSupportState(const FJsonObject& Root)
{
	// Previous stock LED headers were always silver.
	bool bBlack = false;
	if (Root.HasField(TEXT("blackFlownTruss")) && !Root.TryGetBoolField(TEXT("blackFlownTruss"), bBlack)) return false;
	bBlackFlownTruss = bBlack;
	return true;
}

FString ATSAVLEDWall::CaptureTSAVState() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("surface"), Super::CaptureTSAVState());
	Root->SetStringField(TEXT("panelDefinition"), PanelDefinition ? PanelDefinition->GetPathName() : FString());
	Root->SetBoolField(TEXT("usePanelDefinition"), bUsePanelDefinition);
	TSAVLEDPower::Write(*Root, *this);
	WriteSupportState(*Root);
	Root->SetBoolField(TEXT("useFantekTowers"), bUseFantekTowers);
	Root->SetBoolField(TEXT("flownSupport"), bFlown && !bUseFantekTowers);
	if (bAudienceOrder) Root->SetBoolField(TEXT("audienceOrder"), true);
	Root->SetNumberField(TEXT("columns"), Columns);
	Root->SetNumberField(TEXT("rows"), Rows);
	Root->SetNumberField(TEXT("panelWidthCm"), PanelWidthCm);
	Root->SetNumberField(TEXT("panelHeightCm"), PanelHeightCm);
	Root->SetNumberField(TEXT("panelResolutionX"), PanelResolutionX);
	Root->SetNumberField(TEXT("panelResolutionY"), PanelResolutionY);
	Root->SetNumberField(TEXT("panelGapCm"), PanelGapCm);
	Root->SetNumberField(TEXT("wallDepthCm"), WallDepthCm);
	Root->SetNumberField(TEXT("borderCm"), BorderCm);
	Root->SetBoolField(TEXT("showPanelSeams"), bShowPanelSeams);
	Root->SetNumberField(TEXT("roundEdgeRadiusMeters"), RoundEdgeRadiusMeters);
	Root->SetNumberField(TEXT("linkPattern"), static_cast<uint8>(LinkPattern));
	auto WritePairs=[&](const TCHAR* Name,const TArray<FIntPoint>& Values)
	{
		if (Values.IsEmpty()) return;
		TArray<TSharedPtr<FJsonValue>> Pairs;
		Pairs.Reserve(Values.Num()*2);
		for (const FIntPoint& Value : Values)
		{
			Pairs.Add(MakeShared<FJsonValueNumber>(Value.X));
			Pairs.Add(MakeShared<FJsonValueNumber>(Value.Y));
		}
		Root->SetArrayField(Name,Pairs);
	};
	WritePairs(TEXT("cabinetPixelOffsets"),CabinetPixelOffsets);
	WritePairs(TEXT("cabinetDataLinks"),CabinetDataLinks);

	auto AddFloatArray = [&Root](const TCHAR* Name, const TArray<float>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> JsonValues;
		JsonValues.Reserve(Values.Num());
		for (const float Value : Values) { JsonValues.Add(MakeShared<FJsonValueNumber>(Value)); }
		Root->SetArrayField(Name, JsonValues);
	};
	auto AddBoolArray = [&Root](const TCHAR* Name, const TArray<bool>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> JsonValues;
		JsonValues.Reserve(Values.Num());
		for (const bool Value : Values) { JsonValues.Add(MakeShared<FJsonValueBoolean>(Value)); }
		Root->SetArrayField(Name, JsonValues);
	};
	AddFloatArray(TEXT("columnSeamAngles"), ColumnSeamAnglesDegrees);
	AddFloatArray(TEXT("rowSeamAngles"), RowSeamAnglesDegrees);
	AddBoolArray(TEXT("internalCurveEnabled"), ColumnInternalCurveEnabled);
	AddFloatArray(TEXT("internalCurveAngleA"), ColumnInternalCurveAngleADegrees);
	AddFloatArray(TEXT("internalCurveAngleB"), ColumnInternalCurveAngleBDegrees);
	AddBoolArray(TEXT("ignoreColumnCurvesByRow"), RowIgnoreInternalColumnCurves);

	TArray<TSharedPtr<FJsonValue>> EdgeValues;
	TArray<TSharedPtr<FJsonValue>> RestoreValues;
	EdgeValues.Reserve(PanelEdgeStyles.Num());
	for (int32 Index = 0; Index < PanelEdgeStyles.Num(); ++Index)
	{
		const ETSAVLEDPanelEdgeStyle Style = PanelEdgeStyles[Index];
		EdgeValues.Add(MakeShared<FJsonValueNumber>(static_cast<uint8>(Style)));
		if (Style != ETSAVLEDPanelEdgeStyle::Disabled) continue;
		// Emit in grid order so identical edits produce identical undo snapshots.
		const auto Before = StylesBeforeBlank.FindRef(Index);
		if (Before == ETSAVLEDPanelEdgeStyle::Square || Before >= ETSAVLEDPanelEdgeStyle::Disabled) continue;
		const auto Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("index"), Index);
		Object->SetNumberField(TEXT("style"), static_cast<uint8>(Before));
		RestoreValues.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("panelEdgeStyles"), EdgeValues);
	if (!RestoreValues.IsEmpty()) Root->SetArrayField(TEXT("stylesBeforeBlank"), RestoreValues);

	// Save only overrides. Blanking hides an edit without discarding it.
	TArray<TSharedPtr<FJsonValue>> BendValues;
	for (int32 Index = 0; Index < PanelBends.Num(); ++Index)
	{
		const FTSAVLEDPanelBend& Bend = PanelBends[Index];
		if (!Bend.bEnabled) continue;
		const auto Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("index"), Index);
		Object->SetNumberField(TEXT("yaw"), Bend.Yaw);
		Object->SetNumberField(TEXT("pitch"), Bend.Pitch);
		Object->SetNumberField(TEXT("curveA"), Bend.CurveA);
		Object->SetNumberField(TEXT("curveB"), Bend.CurveB);
		BendValues.Add(MakeShared<FJsonValueObject>(Object));
	}
	if (!BendValues.IsEmpty()) Root->SetArrayField(TEXT("panelBends"), BendValues);

	FString Result;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
	return Result;
}

bool ATSAVLEDWall::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (State.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State), Root) || !Root)
	{
		return false;
	}
	if (!ReadSupportState(*Root)) return false;
	TSAVLEDPower::Read(*Root, *this);
	// Previous event generators saved the stands as separate scene actors.
	bUseFantekTowers = false;
	Root->TryGetBoolField(TEXT("useFantekTowers"), bUseFantekTowers);
	bFlown = false;
	if (!bUseFantekTowers) Root->TryGetBoolField(TEXT("flownSupport"), bFlown);
	// A legacy or unedited wall loaded over a custom one inherits only its shared grid.
	CabinetPixelOffsets.Reset();
	CabinetDataLinks.Reset();
	PanelBends.Reset();
	StylesBeforeBlank.Reset();
	bAudienceOrder = false;
	Root->TryGetBoolField(TEXT("audienceOrder"), bAudienceOrder);
	FString SurfaceState;
	if (!Root->TryGetStringField(TEXT("surface"), SurfaceState))
	{
		// Projects written before the runtime configurator stored only the base surface state.
		UpdateGeometry();
		return Super::RestoreTSAVState(State);
	}
	Super::RestoreTSAVState(SurfaceState);

	FString PanelDefinitionPath;
	Root->TryGetStringField(TEXT("panelDefinition"), PanelDefinitionPath);
	PanelDefinition = PanelDefinitionPath.IsEmpty() ? nullptr : LoadObject<UTSAVLEDPanelDefinition>(nullptr, *PanelDefinitionPath);
	Root->TryGetBoolField(TEXT("usePanelDefinition"), bUsePanelDefinition);
	auto ReadInt = [&Root](const TCHAR* Name, int32& Value)
	{
		double Number = Value;
		if (Root->TryGetNumberField(Name, Number)) { Value = FMath::RoundToInt(Number); }
	};
	auto ReadFloat = [&Root](const TCHAR* Name, float& Value)
	{
		double Number = Value;
		if (Root->TryGetNumberField(Name, Number)) { Value = static_cast<float>(Number); }
	};
	ReadInt(TEXT("columns"), Columns);
	ReadInt(TEXT("rows"), Rows);
	ReadFloat(TEXT("panelWidthCm"), PanelWidthCm);
	ReadFloat(TEXT("panelHeightCm"), PanelHeightCm);
	ReadInt(TEXT("panelResolutionX"), PanelResolutionX);
	ReadInt(TEXT("panelResolutionY"), PanelResolutionY);
	ReadFloat(TEXT("panelGapCm"), PanelGapCm);
	ReadFloat(TEXT("wallDepthCm"), WallDepthCm);
	ReadFloat(TEXT("borderCm"), BorderCm);
	Root->TryGetBoolField(TEXT("showPanelSeams"), bShowPanelSeams);
	double Radius = RoundEdgeRadiusMeters;
	if (Root->TryGetNumberField(TEXT("roundEdgeRadiusMeters"), Radius)) { RoundEdgeRadiusMeters = Radius; }
	int32 LinkValue = static_cast<int32>(LinkPattern);
	ReadInt(TEXT("linkPattern"), LinkValue);
	LinkPattern = static_cast<ETSAVLEDLinkPattern>(FMath::Clamp(LinkValue, 0, 1));
	auto ReadPairs=[&](const TCHAR* Name,TArray<FIntPoint>& Values)
	{
		const TArray<TSharedPtr<FJsonValue>>* Pairs=nullptr;
		if (!Root->HasField(Name)) return true;
		if (!Root->TryGetArrayField(Name,Pairs) || !Pairs || Columns<1 || Columns>64 || Rows<1 || Rows>64 ||
			Pairs->Num()!=2*Columns*Rows) return false;
		for (int32 I=0; I<Pairs->Num(); I+=2)
		{
			FIntPoint Value;
			if (!(*Pairs)[I]->TryGetNumber(Value.X) || !(*Pairs)[I+1]->TryGetNumber(Value.Y)) return false;
			Values.Add(Value);
		}
		return true;
	};
	if (!ReadPairs(TEXT("cabinetPixelOffsets"),CabinetPixelOffsets) ||
		!ReadPairs(TEXT("cabinetDataLinks"),CabinetDataLinks)) return false;

	auto ReadFloatArray = [&Root](const TCHAR* Name, TArray<float>& Values)
	{
		const TArray<TSharedPtr<FJsonValue>>* JsonValues = nullptr;
		if (!Root->TryGetArrayField(Name, JsonValues) || !JsonValues) { return; }
		Values.Reset(JsonValues->Num());
		for (const TSharedPtr<FJsonValue>& Value : *JsonValues) { Values.Add(static_cast<float>(Value->AsNumber())); }
	};
	auto ReadBoolArray = [&Root](const TCHAR* Name, TArray<bool>& Values)
	{
		const TArray<TSharedPtr<FJsonValue>>* JsonValues = nullptr;
		if (!Root->TryGetArrayField(Name, JsonValues) || !JsonValues) { return; }
		Values.Reset(JsonValues->Num());
		for (const TSharedPtr<FJsonValue>& Value : *JsonValues) { Values.Add(Value->AsBool()); }
	};
	ReadFloatArray(TEXT("columnSeamAngles"), ColumnSeamAnglesDegrees);
	ReadFloatArray(TEXT("rowSeamAngles"), RowSeamAnglesDegrees);
	ReadBoolArray(TEXT("internalCurveEnabled"), ColumnInternalCurveEnabled);
	ReadFloatArray(TEXT("internalCurveAngleA"), ColumnInternalCurveAngleADegrees);
	ReadFloatArray(TEXT("internalCurveAngleB"), ColumnInternalCurveAngleBDegrees);
	ReadBoolArray(TEXT("ignoreColumnCurvesByRow"), RowIgnoreInternalColumnCurves);
	const TArray<TSharedPtr<FJsonValue>>* EdgeValues = nullptr;
	if (Root->TryGetArrayField(TEXT("panelEdgeStyles"), EdgeValues) && EdgeValues)
	{
		PanelEdgeStyles.Reset(EdgeValues->Num());
		for (const TSharedPtr<FJsonValue>& Value : *EdgeValues)
		{
			PanelEdgeStyles.Add(static_cast<ETSAVLEDPanelEdgeStyle>(FMath::Clamp(FMath::RoundToInt(Value->AsNumber()), 0, static_cast<int32>(ETSAVLEDPanelEdgeStyle::Disabled))));
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* RestoreValues = nullptr;
	if (Root->TryGetArrayField(TEXT("stylesBeforeBlank"), RestoreValues) && RestoreValues)
	{
		for (const auto& Value : *RestoreValues)
		{
			if (!Value.IsValid() || Value->Type != EJson::Object) continue;
			const auto& Object = Value->AsObject();
			int32 Index = INDEX_NONE, Style = 0;
			if (Object && Object->TryGetNumberField(TEXT("index"), Index) && PanelEdgeStyles.IsValidIndex(Index) &&
				PanelEdgeStyles[Index] == ETSAVLEDPanelEdgeStyle::Disabled && Object->TryGetNumberField(TEXT("style"), Style) &&
				Style > 0 && Style < static_cast<int32>(ETSAVLEDPanelEdgeStyle::Disabled))
				StylesBeforeBlank.Add(Index, static_cast<ETSAVLEDPanelEdgeStyle>(Style));
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* BendValues = nullptr;
	if (Root->TryGetArrayField(TEXT("panelBends"), BendValues) && BendValues)
	{
		PanelBends.SetNum(FMath::Clamp(Columns, 1, 64) * FMath::Clamp(Rows, 1, 64));
		for (const auto& Value : *BendValues)
		{
			if (!Value.IsValid() || Value->Type != EJson::Object) continue;
			const TSharedPtr<FJsonObject>& Object = Value->AsObject();
			int32 Index = INDEX_NONE;
			if (!Object || !Object->TryGetNumberField(TEXT("index"), Index) || !PanelBends.IsValidIndex(Index)) continue;
			FTSAVLEDPanelBend& Bend = PanelBends[Index];
			Bend.bEnabled = true;
			Object->TryGetNumberField(TEXT("yaw"), Bend.Yaw);
			Object->TryGetNumberField(TEXT("pitch"), Bend.Pitch);
			Object->TryGetNumberField(TEXT("curveA"), Bend.CurveA);
			Object->TryGetNumberField(TEXT("curveB"), Bend.CurveB);
		}
	}

	UpdateGeometry();
	RefreshMedia();
	return true;
}

void ATSAVLEDWall::OnDisplayMaterialUpdated(UMaterialInterface* AppliedMaterial)
{
	if (ShapedWallMesh)
	{
		ShapedWallMesh->SetMaterial(0, AppliedMaterial);
	}
}

void TSAVLEDWall::Private::FPanelGrid::BuildColumnTransforms(TArray<FVector>& OutFrontCenters, TArray<float>& OutYawDegrees) const
{
	const int32 SafeColumns = FMath::Clamp(Columns, 1, 64);
	OutFrontCenters.SetNumZeroed(SafeColumns);
	OutYawDegrees.SetNumZeroed(SafeColumns);
	TArray<FVector> EdgePositions;
	TArray<float> StartYaws;
	TArray<float> EndYaws;
	BuildColumnPath(EdgePositions, StartYaws, EndYaws, true);
	for (int32 Column = 0; Column < SafeColumns; ++Column)
	{
		OutFrontCenters[Column] = (EdgePositions[Column] + EdgePositions[Column + 1]) * 0.5f;
		const FVector Chord = (EdgePositions[Column + 1] - EdgePositions[Column]).GetSafeNormal();
		OutYawDegrees[Column] = Chord.IsNearlyZero()
			? (StartYaws[Column] + EndYaws[Column]) * 0.5f
			: FMath::RadiansToDegrees(FMath::Atan2(-Chord.X, Chord.Y));
	}
}

void TSAVLEDWall::Private::FPanelGrid::BuildColumnPath(TArray<FVector>& OutEdgePositions, TArray<float>& OutStartYawDegrees, TArray<float>& OutEndYawDegrees, bool bIncludeInternalCurves) const
{
	const int32 SafeColumns = FMath::Clamp(Columns, 1, 64);
	const float PanelWidth = FMath::Max(10.f, PanelWidthCm);
	OutEdgePositions.SetNumZeroed(SafeColumns + 1);
	OutStartYawDegrees.SetNumZeroed(SafeColumns);
	OutEndYawDegrees.SetNumZeroed(SafeColumns);

	float CurrentYaw = 0.0f;
	for (int32 Column = 0; Column < SafeColumns; ++Column)
	{
		OutStartYawDegrees[Column] = CurrentYaw;
		const bool bInternalCurveEnabled = bIncludeInternalCurves && ColumnInternalCurveEnabled.IsValidIndex(Column) && ColumnInternalCurveEnabled[Column];
		const float AngleA = bInternalCurveEnabled && ColumnInternalCurveAngleADegrees.IsValidIndex(Column)
			? TSAVLEDWall::Private::SanitizeAngle(ColumnInternalCurveAngleADegrees[Column]) : 0.0f;
		const float AngleB = bInternalCurveEnabled && ColumnInternalCurveAngleBDegrees.IsValidIndex(Column)
			? TSAVLEDWall::Private::SanitizeAngle(ColumnInternalCurveAngleBDegrees[Column]) : 0.0f;
		const FVector2D LocalEndpoint = TSAVLEDWall::Private::GetInternalCurvePathPointCm(1.0, PanelWidth, AngleA, AngleB);
		OutEdgePositions[Column + 1] = OutEdgePositions[Column]
			+ FRotator(0.0f, CurrentYaw, 0.0f).RotateVector(FVector(LocalEndpoint.X, LocalEndpoint.Y, 0.0f));
		CurrentYaw += AngleA + AngleB;
		OutEndYawDegrees[Column] = CurrentYaw;
		if (Column + 1 < SafeColumns)
		{
			CurrentYaw += ColumnSeamAnglesDegrees.IsValidIndex(Column)
				? TSAVLEDWall::Private::SanitizeAngle(ColumnSeamAnglesDegrees[Column]) : 0.0f;
		}
	}

	const float FacingCenter = (OutStartYawDegrees[0] + OutEndYawDegrees.Last()) * 0.5f;
	const FRotator CenteringRotation(0.0f, -FacingCenter, 0.0f);
	for (FVector& Edge : OutEdgePositions)
	{
		Edge = CenteringRotation.RotateVector(Edge);
	}
	const FVector CenterOffset = (OutEdgePositions[0] + OutEdgePositions.Last()) * 0.5f;
	for (FVector& Edge : OutEdgePositions)
	{
		Edge -= CenterOffset;
	}
	for (int32 Column = 0; Column < SafeColumns; ++Column)
	{
		OutStartYawDegrees[Column] -= FacingCenter;
		OutEndYawDegrees[Column] -= FacingCenter;
	}
}

void TSAVLEDWall::Private::FPanelGrid::BuildRowTransforms(TArray<FVector>& OutFrontCenters, TArray<float>& OutPitchDegrees) const
{
	const int32 SafeRows = FMath::Clamp(Rows, 1, 64);
	const float PanelHeight = FMath::Max(10.f, PanelHeightCm);

	OutFrontCenters.SetNumZeroed(SafeRows);
	OutPitchDegrees.SetNumZeroed(SafeRows);
	for (int32 Row = 1; Row < SafeRows; ++Row)
	{
		const float SeamAngle = RowSeamAnglesDegrees.IsValidIndex(Row - 1)
			? TSAVLEDWall::Private::SanitizeAngle(RowSeamAnglesDegrees[Row - 1])
			: 0.0f;
		OutPitchDegrees[Row] = OutPitchDegrees[Row - 1] + SeamAngle;
	}

	// Keep the first row on the actor's front plane. A +90/-90 seam therefore
	// folds the following row all the way under/over without tilting the main
	// wall by half the requested bend.
	for (int32 Row = 1; Row < SafeRows; ++Row)
	{
		const FVector PreviousDown = FRotator(OutPitchDegrees[Row - 1], 0.0f, 0.0f).RotateVector(-FVector::ZAxisVector);
		const FVector CurrentDown = FRotator(OutPitchDegrees[Row], 0.0f, 0.0f).RotateVector(-FVector::ZAxisVector);
		OutFrontCenters[Row] = OutFrontCenters[Row - 1]
			+ PreviousDown * (PanelHeight * 0.5f)
			+ CurrentDown * (PanelHeight * 0.5f);
	}

	const FVector FirstDown = FRotator(OutPitchDegrees[0], 0.0f, 0.0f).RotateVector(-FVector::ZAxisVector);
	const FVector LastDown = FRotator(OutPitchDegrees.Last(), 0.0f, 0.0f).RotateVector(-FVector::ZAxisVector);
	const FVector FirstEdge = OutFrontCenters[0] - FirstDown * (PanelHeight * 0.5f);
	const FVector LastEdge = OutFrontCenters.Last() + LastDown * (PanelHeight * 0.5f);
	const FVector CenterOffset = (FirstEdge + LastEdge) * 0.5f;
	for (FVector& Center : OutFrontCenters)
	{
		Center -= CenterOffset;
	}
}

void TSAVLEDWall::Private::FPanelGrid::BuildGrid()
{
	const float EffectivePanelWidth = PanelWidthCm;
	const float EffectivePanelHeight = PanelHeightCm;
	const float DisplayFrontDepth = WallDepthCm * .5f + .2f;
	TArray<FVector> ColumnEdgePositions;
	TArray<float> ColumnEndYaws;
	BuildColumnPath(ColumnEdgePositions, ColumnStartYaws, ColumnEndYaws, true);
	ColumnYaws.SetNumZeroed(Columns);
	TArray<FVector> UnusedRowFrontCenters;
	BuildRowTransforms(UnusedRowFrontCenters, RowPitches);
	TArray<FVector> ColumnHorizontals;
	ColumnHorizontals.Reserve(Columns);
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		FVector ChordHorizontal = (ColumnEdgePositions[Column + 1] - ColumnEdgePositions[Column]).GetSafeNormal();
		if (ChordHorizontal.IsNearlyZero())
		{
			ColumnYaws[Column] = (ColumnStartYaws[Column] + ColumnEndYaws[Column]) * 0.5f;
			ChordHorizontal = FRotator(0.0f, ColumnYaws[Column], 0.0f).RotateVector(FVector::YAxisVector);
		}
		else
		{
			ColumnYaws[Column] = FMath::RadiansToDegrees(FMath::Atan2(-ChordHorizontal.X, ChordHorizontal.Y));
		}
		ColumnHorizontals.Add(ChordHorizontal);
	}

	// Build one shared front vertex grid. Each vertical grid line projects the
	// requested row direction perpendicular to its local horizontal hinge. That
	// prevents a panel from collapsing when simultaneous 90-degree row and
	// column bends would otherwise align both of its axes.
	FrontGrid.SetNumZeroed((Columns + 1) * (Rows + 1));
	for (int32 EdgeColumn = 0; EdgeColumn <= Columns; ++EdgeColumn)
	{
		FrontGrid[GridIndex(EdgeColumn, 0)] = ColumnEdgePositions[EdgeColumn];
	}
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		const FVector RequestedDown = FRotator(RowPitches[Row], 0.0f, 0.0f).RotateVector(-FVector::ZAxisVector);
		for (int32 EdgeColumn = 0; EdgeColumn <= Columns; ++EdgeColumn)
		{
			FVector LocalHorizontal;
			const bool bEnabledOnLeft = EdgeColumn > 0 && IsPanelEnabled(EdgeColumn - 1, Row);
			const bool bEnabledOnRight = EdgeColumn < Columns && IsPanelEnabled(EdgeColumn, Row);
			if (bEnabledOnLeft && !bEnabledOnRight)
			{
				LocalHorizontal = ColumnHorizontals[EdgeColumn - 1];
			}
			else if (bEnabledOnRight && !bEnabledOnLeft)
			{
				LocalHorizontal = ColumnHorizontals[EdgeColumn];
			}
			else if (EdgeColumn == 0)
			{
				LocalHorizontal = ColumnHorizontals[0];
			}
			else if (EdgeColumn == Columns)
			{
				LocalHorizontal = ColumnHorizontals.Last();
			}
			else
			{
				LocalHorizontal = (ColumnHorizontals[EdgeColumn - 1] + ColumnHorizontals[EdgeColumn]).GetSafeNormal();
				if (LocalHorizontal.IsNearlyZero())
				{
					LocalHorizontal = ColumnHorizontals[EdgeColumn - 1];
				}
			}
			FVector SafeDown = RequestedDown - LocalHorizontal * FVector::DotProduct(RequestedDown, LocalHorizontal);
			if (!SafeDown.Normalize())
			{
				SafeDown = -FVector::ZAxisVector;
			}
			if (FVector::DotProduct(SafeDown, RequestedDown) < 0.0f)
			{
				SafeDown *= -1.0f;
			}
			FrontGrid[GridIndex(EdgeColumn, Row + 1)] = FrontGrid[GridIndex(EdgeColumn, Row)] + SafeDown * EffectivePanelHeight;
		}
	}
	const FVector SurfaceCenter = (
		FrontGrid[GridIndex(0, 0)] +
		FrontGrid[GridIndex(Columns, 0)] +
		FrontGrid[GridIndex(0, Rows)] +
		FrontGrid[GridIndex(Columns, Rows)]) * 0.25f;
	for (FVector& Point : FrontGrid)
	{
		Point += FVector::XAxisVector * DisplayFrontDepth - SurfaceCenter;
	}

	// Consecutive override rows form an independent planar surface from only
	// their enabled panel footprint. This is important for caps: a six-column
	// octagonal bottom on a sixteen-column perimeter must not flatten ten empty
	// columns or pull the perimeter wall into long transition triangles.
	FlatOverrideGrid.SetNumZeroed(FrontGrid.Num());
	FlatOverrideGridValid.Init(false, FrontGrid.Num());
	TArray<FVector> SeamOnlyEdgePositions;
	TArray<float> SeamOnlyStartYaws;
	TArray<float> SeamOnlyEndYaws;
	BuildColumnPath(SeamOnlyEdgePositions, SeamOnlyStartYaws, SeamOnlyEndYaws, false);
	SeamOnlyColumnYaws.SetNumZeroed(Columns);
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		const FVector Chord = (SeamOnlyEdgePositions[Column + 1] - SeamOnlyEdgePositions[Column]).GetSafeNormal();
		SeamOnlyColumnYaws[Column] = Chord.IsNearlyZero()
			? (SeamOnlyStartYaws[Column] + SeamOnlyEndYaws[Column]) * 0.5f
			: FMath::RadiansToDegrees(FMath::Atan2(-Chord.X, Chord.Y));
	}
	float FlatSurfaceYawDegrees = 0.0f;
	float NearestYawMagnitude = TNumericLimits<float>::Max();
	for (const float ColumnYaw : SeamOnlyColumnYaws)
	{
		const float YawMagnitude = FMath::Abs(ColumnYaw);
		if (YawMagnitude < NearestYawMagnitude - UE_KINDA_SMALL_NUMBER
			|| (FMath::IsNearlyEqual(YawMagnitude, NearestYawMagnitude) && ColumnYaw < FlatSurfaceYawDegrees))
		{
			NearestYawMagnitude = YawMagnitude;
			FlatSurfaceYawDegrees = ColumnYaw;
		}
	}
	const FRotator FlatSurfaceYawRotation(0.0f, FlatSurfaceYawDegrees, 0.0f);
	const FVector FlatHorizontal = FlatSurfaceYawRotation.RotateVector(FVector::YAxisVector);
	for (int32 GroupStartRow = 0; GroupStartRow < Rows;)
	{
		if (!DoesRowIgnoreColumnCurves(GroupStartRow))
		{
			++GroupStartRow;
			continue;
		}

		int32 GroupEndRow = GroupStartRow + 1;
		while (GroupEndRow < Rows && DoesRowIgnoreColumnCurves(GroupEndRow))
		{
			++GroupEndRow;
		}

		int32 MinimumEnabledColumn = Columns;
		int32 MaximumEnabledColumn = INDEX_NONE;
		for (int32 GroupRow = GroupStartRow; GroupRow < GroupEndRow; ++GroupRow)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				if (IsPanelEnabled(Column, GroupRow))
				{
					MinimumEnabledColumn = FMath::Min(MinimumEnabledColumn, Column);
					MaximumEnabledColumn = FMath::Max(MaximumEnabledColumn, Column);
				}
			}
		}
		if (MaximumEnabledColumn == INDEX_NONE)
		{
			GroupStartRow = GroupEndRow;
			continue;
		}

		FVector BoundaryCenter = FVector::ZeroVector;
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			BoundaryCenter += (FrontGrid[GridIndex(Column, GroupStartRow)] + FrontGrid[GridIndex(Column + 1, GroupStartRow)]) * 0.5f;
		}
		BoundaryCenter /= Columns;

		TArray<FVector> GroupRowOffsets;
		GroupRowOffsets.SetNumZeroed(GroupEndRow - GroupStartRow + 1);
		for (int32 GroupRow = GroupStartRow; GroupRow < GroupEndRow; ++GroupRow)
		{
			const FVector RequestedDown = FRotator(RowPitches[GroupRow], 0.0f, 0.0f).RotateVector(-FVector::ZAxisVector);
			FVector FlatDown = FlatSurfaceYawRotation.RotateVector(RequestedDown);
			if (!FlatDown.Normalize())
			{
				FlatDown = -FVector::ZAxisVector;
			}
			const int32 LocalRow = GroupRow - GroupStartRow;
			GroupRowOffsets[LocalRow + 1] = GroupRowOffsets[LocalRow] + FlatDown * EffectivePanelHeight;
		}
		const FVector GroupOffsetCenter = (GroupRowOffsets[0] + GroupRowOffsets.Last()) * 0.5f;
		const double HorizontalEdgeCenter = (MinimumEnabledColumn + MaximumEnabledColumn + 1) * 0.5;
		for (int32 EdgeRow = GroupStartRow; EdgeRow <= GroupEndRow; ++EdgeRow)
		{
			const FVector RowOffset = GroupRowOffsets[EdgeRow - GroupStartRow] - GroupOffsetCenter;
			for (int32 EdgeColumn = MinimumEnabledColumn; EdgeColumn <= MaximumEnabledColumn + 1; ++EdgeColumn)
			{
				const int32 Index = GridIndex(EdgeColumn, EdgeRow);
				FlatOverrideGrid[Index] = BoundaryCenter
					+ FlatHorizontal * ((EdgeColumn - HorizontalEdgeCenter) * EffectivePanelWidth)
					+ RowOffset;
				FlatOverrideGridValid[Index] = true;
			}
		}

		GroupStartRow = GroupEndRow;
	}
}

void ATSAVLEDWall::TraceRow(const FTSAVLEDShape& Shape, int32 Row, TArray<TArray<FVector2D>>& OutCabinets)
{
	using namespace TSAVLEDWall::Private;
	OutCabinets.Reset();
	if (!FPanelGrid::CanPreview(Shape) || Row < 0 || Row >= Shape.Rows) return;
	FPanelGrid Grid(Shape);
	Grid.BuildGrid();
	OutCabinets.SetNum(Grid.Columns);
	for (int32 Column = 0; Column < Grid.Columns; ++Column)
	{
		if (!Grid.IsPanelEnabled(Column, Row)) continue;
		const FPanelSample Sample(Grid, Column, Row);
		const int32 Steps = Sample.bCurved ? InternalCurveSegmentsPerHalf * 2 : 1;
		OutCabinets[Column].Reserve(Steps + 1);
		for (int32 I = 0; I <= Steps; ++I)
		{
			const FVector P = ToWallSpace(Sample.PointAt({double(I)/Steps, .5}), Grid.bAudienceOrder);
			OutCabinets[Column].Emplace(P.X, P.Y);
		}
	}
}

void ATSAVLEDWall::TraceColumn(const FTSAVLEDShape& Shape, int32 Column, TArray<TArray<FVector2D>>& OutCabinets)
{
	using namespace TSAVLEDWall::Private;
	OutCabinets.Reset();
	if (!FPanelGrid::CanPreview(Shape) || Column < 0 || Column >= Shape.Columns) return;
	FPanelGrid Grid(Shape);
	Grid.BuildGrid();
	OutCabinets.SetNum(Grid.Rows);
	for (int32 Row = 0; Row < Grid.Rows; ++Row)
	{
		if (!Grid.IsPanelEnabled(Column, Row)) continue;
		const FPanelSample Sample(Grid, Column, Row);
		const FVector Top = Sample.PointAt({.5, 0.}), Bottom = Sample.PointAt({.5, 1.});
		OutCabinets[Row].Emplace(Top.X, Top.Z);
		OutCabinets[Row].Emplace(Bottom.X, Bottom.Z);
	}
}

FBox ATSAVLEDWall::MeasureWall(const FTSAVLEDShape& Shape, TArray<FVector2D>& Path)
{
	using namespace TSAVLEDWall::Private;
	Path.Reset();
	FBox Bounds(ForceInit);
	if (!FPanelGrid::CanPreview(Shape)) return Bounds;
	FPanelGrid Grid(Shape);
	Grid.BuildGrid();

	for (int32 Column = 0; Column < Grid.Columns; ++Column)
	{
		bool bTrace = true;
		TOptional<FPanelSample> Previous;
		FBox PreviousBounds(ForceInit);
		int32 LastRow = INDEX_NONE;
		for (int32 Row = 0; Row < Grid.Rows; ++Row)
		{
			if (!Grid.IsPanelEnabled(Column,Row)) continue;
			const FPanelSample Sample(Grid,Column,Row);
			if (bTrace)
			{
				const int32 Count = Sample.bCurved ? InternalCurveSegmentsPerHalf * 2 : 1;
				for (int32 I = 0; I <= Count; ++I)
				{
					const FVector Front = ToWallSpace(Sample.PointAt({double(I)/Count, 0.}), Grid.bAudienceOrder);
					const FVector2D XY(Front.X, Front.Y);
					if (Path.IsEmpty() || !Path.Last().Equals(XY, UE_KINDA_SMALL_NUMBER)) Path.Add(XY);
				}
				bTrace = false;
			}
			// A uniform wall repeats the same geometry up to a translation.
			// Check both curve halves and exposed trim before reusing bounds.
			if (Previous.IsSet() &&
				Sample.bCurved == Previous->bCurved && Grid.Style(Column,Row) == Grid.Style(Column,LastRow) &&
				(!Sample.bCurved || (Sample.AngleA == Previous->AngleA && Sample.AngleB == Previous->AngleB &&
					Sample.CurveStartHorizontal.Equals(Previous->CurveStartHorizontal, UE_DOUBLE_SMALL_NUMBER))) &&
				Grid.Connected(Column,Row,Column,Row-1) == Grid.Connected(Column,LastRow,Column,LastRow-1) &&
				Grid.Connected(Column,Row,Column,Row+1) == Grid.Connected(Column,LastRow,Column,LastRow+1) &&
				Grid.Connected(Column,Row,Column-1,Row) == Grid.Connected(Column,LastRow,Column-1,LastRow) &&
				Grid.Connected(Column,Row,Column+1,Row) == Grid.Connected(Column,LastRow,Column+1,LastRow))
			{
				const FVector Shift = Sample.TopLeft - Previous->TopLeft;
				if ((Previous->TopRight + Shift).Equals(Sample.TopRight) &&
					(Previous->BottomLeft + Shift).Equals(Sample.BottomLeft) &&
					(Previous->BottomRight + Shift).Equals(Sample.BottomRight))
				{
					Bounds += PreviousBounds.ShiftBy(Shift);
					continue;
				}
			}
			Previous = Sample;
			LastRow = Row;
			PreviousBounds = MeasurePanel(Grid, Sample, Column, Row);
			Bounds += PreviousBounds;
		}
	}
	if (Grid.bAudienceOrder && Bounds.IsValid)
	{
		const double MinY = Bounds.Min.Y;
		Bounds.Min.Y = -Bounds.Max.Y;
		Bounds.Max.Y = -MinY;
	}
	return Bounds;
}

void ATSAVLEDWall::UpdateGeometry()
{
	using namespace TSAVLEDWall::Private;

	Columns = FMath::Clamp(Columns, 1, 64);
	Rows = FMath::Clamp(Rows, 1, 64);
	TSAVLEDPower::Normalize(*this);
	PanelGapCm = FMath::Max(PanelGapCm, 0.0f);
	NormalizeShapeSettings();
	const float EffectivePanelWidth = GetEffectivePanelWidthCm();
	const float EffectivePanelHeight = GetEffectivePanelHeightCm();
	const float EffectiveDepth = GetEffectivePanelDepthCm();
	const float EffectiveBorder = GetEffectiveBorderCm();
	const float CabinetWidth = FMath::Max(EffectivePanelWidth - PanelGapCm, 1.0f);
	const float CabinetHeight = FMath::Max(EffectivePanelHeight - PanelGapCm, 1.0f);
	const float CabinetFrontDepth = EffectiveDepth * 0.5f;
	const float DisplayFrontDepth = CabinetFrontDepth + 0.2f;
	const float BackDepth = -EffectiveDepth * 0.5f;

	DisplaySurface->SetVisibility(false);
	DisplaySurface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	for (UStaticMeshComponent* LegacyComponent : {Backing.Get(), TopBorder.Get(), BottomBorder.Get(), LeftBorder.Get(), RightBorder.Get()})
	{
		LegacyComponent->SetVisibility(false);
		LegacyComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	PanelSeams->ClearInstances();
	PanelSeams->SetVisibility(false);

	FPanelGrid Grid(*this);
	Grid.BuildGrid();

	FMeshBuffers DisplayMesh(bAudienceOrder);
	const FIntPoint PixelSize=GetEffectivePanelResolution();
	const bool bMapped=!HasDiagnosticTexture() && bUseCanvasMapping && CabinetPixelOffsets.Num()==Columns*Rows;
	FMeshBuffers FrameMesh(bAudienceOrder);
	auto* Bases = GroundRails();
	TArray<FTransform> Rails;
	int32 BaseRow = INDEX_NONE;
	if (Bases && !bFlown && !bUseFantekTowers)
		for (int32 R = Rows - 1; R >= 0 && BaseRow == INDEX_NONE; --R)
			for (int32 C = 0; C < Columns; ++C)
				if (IsPanelEnabled(C,R)) { BaseRow = R; break; }
	TArray<FVector2f> PanelAngles;
	PanelAngles.SetNum(Columns * Rows);
	TArray<FVector> Sockets;
	Sockets.SetNumZeroed(Columns * Rows);
	SupportAnchors.Reset();
	bNonContiguous = false;
	TArray<int32> LastRow;
	LastRow.Init(INDEX_NONE,Columns);
	const float ChamferSize = FMath::Min3(EffectiveBorder, EffectiveDepth, FMath::Min(EffectivePanelWidth, EffectivePanelHeight) * 0.45f);
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			if (!IsPanelEnabled(Column, Row))
			{
				continue;
			}

			const FPanelSample Sample(Grid, Column, Row);
			const FVector& TopLeft = Sample.TopLeft;
			const FVector& TopRight = Sample.TopRight;
			const FVector& BottomLeft = Sample.BottomLeft;
			const FVector& BottomRight = Sample.BottomRight;
			const FVector Horizontal = ((TopRight - TopLeft) + (BottomRight - BottomLeft)).GetSafeNormal();
			const FVector Down = ((BottomLeft - TopLeft) + (BottomRight - TopRight)).GetSafeNormal();
			const FVector VerticalUp = -Down;
			const FVector Normal = FVector::CrossProduct(Down, Horizontal).GetSafeNormal();
			const FVector FrontCenter = (TopLeft + TopRight + BottomRight + BottomLeft) * 0.25f;
			if (Grid.HasOverride(Column, Row))
			{
				const FRotator Facing = Normal.Rotation();
				// A vertical normal has no heading. Retain the cabinet's horizontal axis at +/-90 degrees.
				const double Yaw = Normal.SizeSquared2D() < UE_DOUBLE_SMALL_NUMBER
					? FMath::RadiansToDegrees(FMath::Atan2(-Horizontal.X, Horizontal.Y)) : Facing.Yaw;
				PanelAngles[Row * Columns + Column] = FVector2f(float(Yaw), float(Facing.Pitch));
			}
			else
			{
				const float Yaw = Grid.DoesRowIgnoreColumnCurves(Row) ? Grid.SeamOnlyColumnYaws[Column] : Grid.ColumnYaws[Column];
				PanelAngles[Row * Columns + Column] = FVector2f(Yaw, Grid.RowPitches[Row]);
			}
			auto IsConnectedNeighbor = [&](int32 NeighborColumn, int32 NeighborRow)
			{
				return Grid.Connected(Column, Row, NeighborColumn, NeighborRow);
			};
			const bool bHasInternalArc = Sample.bCurved;
			auto GetSurfaceFrame = [&](const FVector2D& Point, FVector& P, FVector& N, FVector& H, FVector& D)
			{
				Sample.FrameAt(Point,P,N,H,D);
			};
			// Follow the actual top seam of each occupied column, including bent
			// rows and cutouts. Never count a completely empty grid column.
			if (LastRow[Column]==INDEX_NONE)
			{
				if (Row>0) bNonContiguous=true;
				FVector Contact, Face, Across, V;
				GetSurfaceFrame(FVector2D(.5,0),Contact,Face,Across,V);
				SupportAnchors.Add({ToWallSpace(Contact-Face*(EffectiveDepth*.5), bAudienceOrder),
					ToWallSpace(Across, bAudienceOrder), Column});
			}
			else if (LastRow[Column]!=Row-1) bNonContiguous = true;
			LastRow[Column]=Row;
			FVector Socket, FacingNormal, RightAxis, DownAxis;
			GetSurfaceFrame(FVector2D(.5,.5),Socket,FacingNormal,RightAxis,DownAxis);
			Sockets[Row * Columns + Column] = ToWallSpace(Socket-FacingNormal*(EffectiveDepth+.5), bAudienceOrder);
			const FVector CabinetCenter = FrontCenter - Normal * DisplayFrontDepth;
			const TArray<FVector2D> Polygon = MakePanelPolygon(GetPanelEdgeStyle(Column, Row), EffectivePanelWidth, EffectivePanelHeight, RoundEdgeRadiusMeters);
			if (Row == BaseRow)
				AddRail(Grid, Sample, Column, Row, Polygon, Rails);
			const int32 FirstUV=DisplayMesh.UVs.Num();
			AppendFrontFace(DisplayMesh, Polygon, TopLeft, TopRight, BottomRight, BottomLeft, Column, Row, Columns, Rows,
				bHasInternalArc, Sample.AngleA, Sample.AngleB, 1., 1., EffectivePanelWidth, Sample.CurveStartHorizontal);
			if (bMapped)
			{
				// Preserve the cabinet's local direction and curved subdivisions. The material
				// still applies the canvas origin and samples the center of each LED pixel.
				const FIntPoint Source=CabinetPixelOffsets[Row*Columns+Column];
				const FVector2D Shift((double(Source.X)/PixelSize.X-(bAudienceOrder?Column:Columns-1-Column))/Columns,
					(double(Source.Y)/PixelSize.Y-Row)/Rows);
				for (int32 I=FirstUV; I<DisplayMesh.UVs.Num(); ++I) DisplayMesh.UVs[I]+=Shift;
			}
			if (bHasInternalArc)
			{
				AppendCurvedCabinetBody(FrameMesh, Polygon, GetSurfaceFrame, 0.2f, EffectiveDepth, EffectivePanelWidth, EffectivePanelHeight);
			}
			else
			{
				AppendChamferedCabinetBody(FrameMesh, Polygon, CabinetCenter, Normal, Horizontal, VerticalUp, CabinetWidth, CabinetHeight, CabinetFrontDepth, BackDepth);
			}

			if (ChamferSize > 0.0f && Grid.UseRectangularTrim(Column, Row))
			{
				if (bHasInternalArc)
				{
					if (!IsConnectedNeighbor(Column, Row - 1) || !IsConnectedNeighbor(Column, Row + 1))
					{
						const int32 SegmentCount = InternalCurveSegmentsPerHalf * 2;
						for (int32 Segment = 0; Segment < SegmentCount; ++Segment)
						{
							const double X0 = static_cast<double>(Segment) / SegmentCount;
							const double X1 = static_cast<double>(Segment + 1) / SegmentCount;
							if (!IsConnectedNeighbor(Column, Row - 1))
							{
								FVector PositionA, NormalA, HorizontalA, DownA;
								FVector PositionB, NormalB, HorizontalB, DownB;
								GetSurfaceFrame(FVector2D(X0, 0.0), PositionA, NormalA, HorizontalA, DownA);
								GetSurfaceFrame(FVector2D(X1, 0.0), PositionB, NormalB, HorizontalB, DownB);
								AppendChamferedEdgeVariable(FrameMesh, PositionA, PositionB, NormalA, NormalB, DownA, DownB, ChamferSize);
							}
							if (!IsConnectedNeighbor(Column, Row + 1))
							{
								FVector PositionA, NormalA, HorizontalA, DownA;
								FVector PositionB, NormalB, HorizontalB, DownB;
								GetSurfaceFrame(FVector2D(X0, 1.0), PositionA, NormalA, HorizontalA, DownA);
								GetSurfaceFrame(FVector2D(X1, 1.0), PositionB, NormalB, HorizontalB, DownB);
								AppendChamferedEdgeVariable(FrameMesh, PositionA, PositionB, NormalA, NormalB, -DownA, -DownB, ChamferSize);
							}
						}
					}
					if (!IsConnectedNeighbor(Column - 1, Row))
					{
						FVector PositionA, NormalA, HorizontalA, DownA;
						FVector PositionB, NormalB, HorizontalB, DownB;
						GetSurfaceFrame(FVector2D(0.0, 0.0), PositionA, NormalA, HorizontalA, DownA);
						GetSurfaceFrame(FVector2D(0.0, 1.0), PositionB, NormalB, HorizontalB, DownB);
						AppendChamferedEdgeVariable(FrameMesh, PositionA, PositionB, NormalA, NormalB, HorizontalA, HorizontalB, ChamferSize);
					}
					if (!IsConnectedNeighbor(Column + 1, Row))
					{
						FVector PositionA, NormalA, HorizontalA, DownA;
						FVector PositionB, NormalB, HorizontalB, DownB;
						GetSurfaceFrame(FVector2D(1.0, 0.0), PositionA, NormalA, HorizontalA, DownA);
						GetSurfaceFrame(FVector2D(1.0, 1.0), PositionB, NormalB, HorizontalB, DownB);
						AppendChamferedEdgeVariable(FrameMesh, PositionA, PositionB, NormalA, NormalB, -HorizontalA, -HorizontalB, ChamferSize);
					}
				}
				else
				{
					if (!IsConnectedNeighbor(Column, Row - 1))
					{
						AppendChamferedEdge(FrameMesh, TopLeft, TopRight, Normal, Down, ChamferSize);
					}
					if (!IsConnectedNeighbor(Column, Row + 1))
					{
						AppendChamferedEdge(FrameMesh, BottomLeft, BottomRight, Normal, VerticalUp, ChamferSize);
					}
					if (!IsConnectedNeighbor(Column - 1, Row))
					{
						AppendChamferedEdge(FrameMesh, TopLeft, BottomLeft, Normal, Horizontal, ChamferSize);
					}
					if (!IsConnectedNeighbor(Column + 1, Row))
					{
						AppendChamferedEdge(FrameMesh, TopRight, BottomRight, Normal, -Horizontal, ChamferSize);
					}
				}
			}
		}
	}

	if (Bases)
	{
		Bases->ClearInstances();
		if (!Rails.IsEmpty()) Bases->AddInstances(Rails, false, false, false);
	}
	ShapedWallMesh->ClearAllMeshSections();
	if (!DisplayMesh.Vertices.IsEmpty())
	{
		ShapedWallMesh->CreateMeshSection_LinearColor(0, DisplayMesh.Vertices, DisplayMesh.Triangles, DisplayMesh.Normals, DisplayMesh.UVs, DisplayMesh.Colors, DisplayMesh.Tangents, false);
	}
	if (!FrameMesh.Vertices.IsEmpty())
	{
		ShapedWallMesh->CreateMeshSection_LinearColor(1, FrameMesh.Vertices, FrameMesh.Triangles, FrameMesh.Normals, FrameMesh.UVs, FrameMesh.Colors, FrameMesh.Tangents, true);
	}
	ShapedWallMesh->SetMaterial(0, DisplayMaterialInstance ? DisplayMaterialInstance.Get() : DisplaySurface->GetMaterial(0));
	ShapedWallMesh->SetMaterial(1, ResolveFrameMaterial());
	ShapedWallMesh->SetVisibility(true);

	UpdatePanelLinks(PanelAngles, Sockets);
	UpdateTowerGeometry();
}

FIntPoint ATSAVLEDWall::GetNativePixelResolution() const
{
	const FIntPoint PanelResolution = GetEffectivePanelResolution();
	return FIntPoint(
		FMath::Clamp(Columns, 1, 64) * PanelResolution.X,
		FMath::Clamp(Rows, 1, 64) * PanelResolution.Y);
}

void ATSAVLEDWall::UpdatePanelLinks(const TArray<FVector2f>& PanelAngles, const TArray<FVector>& Sockets)
{
	PanelLinks.Reset(Columns * Rows);
	const FIntPoint PanelResolution = GetEffectivePanelResolution();
	int32 LinkIndex = 1;

	for (int32 Row = 0; Row < Rows; ++Row)
	{
		for (int32 PositionInRow = 0; PositionInRow < Columns; ++PositionInRow)
		{
			const bool bReverseRow = LinkPattern == ETSAVLEDLinkPattern::RowsSerpentine && (Row % 2) == 1;
			const int32 Column = bReverseRow ? Columns - PositionInRow - 1 : PositionInRow;
			if (!IsPanelEnabled(Column, Row))
			{
				continue;
			}

			FTSAVLEDPanelLink& Link = PanelLinks.AddDefaulted_GetRef();
			Link.LinkIndex = LinkIndex++;
			Link.RearSocket = Sockets[Row * Columns + Column];
			Link.CircuitNumber = 1 + (Link.LinkIndex - 1) / PanelsPerCircuit;
			Link.PanelWatts = PanelWatts;
			Link.GridPosition = FIntPoint(Column, Row);
			const FIntPoint Origin=bUseCanvasMapping && CabinetPixelOffsets.Num()==Columns*Rows
				? CabinetPixelOffsets[Row*Columns+Column] : FIntPoint((bAudienceOrder?Column:Columns-1-Column)*PanelResolution.X,Row*PanelResolution.Y);
			Link.CanvasPixelPosition = CanvasPosition + Origin;
			Link.CabinetResolution = PanelResolution;
			// Reuse the angles already evaluated for the mesh. Large grids used
			// to reconstruct both entire paths for each active cabinet.
			const FVector2f& Angles = PanelAngles[Row * Columns + Column];
			Link.ColumnAngleDegrees = bAudienceOrder ? -Angles.X : Angles.X;
			Link.RowAngleDegrees = Angles.Y;
			Link.EdgeStyle = GetPanelEdgeStyle(Column, Row);
		}
	}
}

void ATSAVLEDWall::NormalizeShapeSettings()
{
	const int32 RequiredSeams = FMath::Max(Columns - 1, 0);
	if (ColumnSeamAnglesDegrees.IsEmpty() && !ColumnAnglesDegrees.IsEmpty())
	{
		ColumnSeamAnglesDegrees.SetNum(RequiredSeams);
		if (ColumnAnglesDegrees.Num() == Columns)
		{
			// Migrate walls saved by the initial implementation, where the legacy
			// values were absolute column headings.
			for (int32 Seam = 0; Seam < RequiredSeams; ++Seam)
			{
				ColumnSeamAnglesDegrees[Seam] = TSAVLEDWall::Private::SanitizeAngle(ColumnAnglesDegrees[Seam + 1] - ColumnAnglesDegrees[Seam]);
			}
		}
		else
		{
			// Also accept experimental assets that already stored one value per seam
			// under the legacy property name.
			for (int32 Seam = 0; Seam < RequiredSeams; ++Seam)
			{
				ColumnSeamAnglesDegrees[Seam] = ColumnAnglesDegrees.IsValidIndex(Seam) ? ColumnAnglesDegrees[Seam] : 0.0f;
			}
		}
		ColumnAnglesDegrees.Reset();
	}
	ColumnSeamAnglesDegrees.SetNum(RequiredSeams);
	for (float& Angle : ColumnSeamAnglesDegrees)
	{
		Angle = TSAVLEDWall::Private::SanitizeAngle(Angle);
	}
	RowSeamAnglesDegrees.SetNum(FMath::Max(Rows - 1, 0));
	for (float& Angle : RowSeamAnglesDegrees)
	{
		Angle = TSAVLEDWall::Private::SanitizeAngle(Angle);
	}
	RoundEdgeRadiusMeters = TSAVLEDWall::Private::SanitizeRoundRadiusMeters(RoundEdgeRadiusMeters);
	ColumnInternalCurveEnabled.SetNum(Columns);
	const int32 PreviousAngleACount = ColumnInternalCurveAngleADegrees.Num();
	const int32 PreviousAngleBCount = ColumnInternalCurveAngleBDegrees.Num();
	const bool bMigrateLegacyRadiusA = PreviousAngleACount == 0 && !ColumnInternalCurveRadiusAMeters.IsEmpty();
	const bool bMigrateLegacyRadiusB = PreviousAngleBCount == 0 && !ColumnInternalCurveRadiusBMeters.IsEmpty();
	ColumnInternalCurveAngleADegrees.SetNum(Columns);
	ColumnInternalCurveAngleBDegrees.SetNum(Columns);
	RowIgnoreInternalColumnCurves.SetNum(Rows);
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		if (Column >= PreviousAngleACount)
		{
			ColumnInternalCurveAngleADegrees[Column] = bMigrateLegacyRadiusA && ColumnInternalCurveRadiusAMeters.IsValidIndex(Column)
				? TSAVLEDWall::Private::ConvertLegacyRadiusToAngleDegrees(ColumnInternalCurveRadiusAMeters[Column], GetEffectivePanelWidthCm())
				: 30.0f;
		}
		if (Column >= PreviousAngleBCount)
		{
			ColumnInternalCurveAngleBDegrees[Column] = bMigrateLegacyRadiusB && ColumnInternalCurveRadiusBMeters.IsValidIndex(Column)
				? TSAVLEDWall::Private::ConvertLegacyRadiusToAngleDegrees(ColumnInternalCurveRadiusBMeters[Column], GetEffectivePanelWidthCm())
				: 30.0f;
		}
		ColumnInternalCurveAngleADegrees[Column] = TSAVLEDWall::Private::SanitizeAngle(ColumnInternalCurveAngleADegrees[Column]);
		ColumnInternalCurveAngleBDegrees[Column] = TSAVLEDWall::Private::SanitizeAngle(ColumnInternalCurveAngleBDegrees[Column]);
	}
	if (bMigrateLegacyRadiusA)
	{
		ColumnInternalCurveRadiusAMeters.Reset();
	}
	if (bMigrateLegacyRadiusB)
	{
		ColumnInternalCurveRadiusBMeters.Reset();
	}

	if (!PanelBends.IsEmpty())
	{
		PanelBends.SetNum(Columns * Rows);
		for (FTSAVLEDPanelBend& Bend : PanelBends) TSAVLEDWall::Private::SanitizeBend(Bend);
	}
	PanelEdgeStyles.SetNum(Columns * Rows);
	for (ETSAVLEDPanelEdgeStyle& Style : PanelEdgeStyles)
	{
		if (static_cast<uint8>(Style) > static_cast<uint8>(ETSAVLEDPanelEdgeStyle::Disabled))
		{
			Style = ETSAVLEDPanelEdgeStyle::Square;
		}
	}
	for (auto It = StylesBeforeBlank.CreateIterator(); It; ++It)
	{
		if (!PanelEdgeStyles.IsValidIndex(It.Key()) || PanelEdgeStyles[It.Key()] != ETSAVLEDPanelEdgeStyle::Disabled ||
			It.Value() == ETSAVLEDPanelEdgeStyle::Square || It.Value() >= ETSAVLEDPanelEdgeStyle::Disabled)
			It.RemoveCurrent();
	}
}

float ATSAVLEDWall::GetEffectivePanelWidthCm() const
{
	return FMath::Max(bUsePanelDefinition && PanelDefinition ? PanelDefinition->WidthCm : PanelWidthCm, 10.0f);
}

float ATSAVLEDWall::GetEffectivePanelHeightCm() const
{
	return FMath::Max(bUsePanelDefinition && PanelDefinition ? PanelDefinition->HeightCm : PanelHeightCm, 10.0f);
}

float ATSAVLEDWall::GetEffectivePanelDepthCm() const
{
	return FMath::Max(bUsePanelDefinition && PanelDefinition ? PanelDefinition->DepthCm : WallDepthCm, 1.0f);
}

float ATSAVLEDWall::GetEffectiveBorderCm() const
{
	if (bUsePanelDefinition && PanelDefinition)
	{
		return FMath::Max(PanelDefinition->BezelCm, 0.0f);
	}

	return FMath::Max(BorderCm, 0.0f);
}

FIntPoint ATSAVLEDWall::GetEffectivePanelResolution() const
{
	if (bUsePanelDefinition && PanelDefinition)
	{
		return PanelDefinition->GetResolution();
	}

	return FIntPoint(FMath::Max(PanelResolutionX, 1), FMath::Max(PanelResolutionY, 1));
}

void ATSAVLEDWall::SetBox(UStaticMeshComponent* Component, const FVector& SizeCm, const FVector& LocationCm) const
{
	if (!Component)
	{
		return;
	}

	Component->SetRelativeLocation(LocationCm);
	Component->SetRelativeRotation(FRotator::ZeroRotator);
	Component->SetRelativeScale3D(SizeCm / 100.0f);
}
