// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// =============================================================================
// PCG Trapezoidal Decomposition Element Tests
//
// Tests for UPCGTrapezoidalDecompositionSettings
// (Engine/Plugins/PCG/Source/PCG/Private/Elements/Spline/PCGTrapezoidalDecomposition.cpp).
//
// The element takes a closed, planar spline or 2D polygon (UPCGPolygon2DData, holes supported),
// passes it through unchanged on the default output, and emits one point per decomposed tile on
// "DecomposedPoints". Each point's transform scale encodes the tile size (leg length / UnitMeshSize)
// and an int32 "ShapeType" attribute classifies the tile (0 none, 1 triangle, 2 rectangle).
//
// Tests use axis-aligned and simple convex Linear splines / polygons on the Z=0 plane so the
// decomposition is hand-computable, plus an area-conservation invariant (sum of tile areas == polygon
// net area) for the general / rotated / subdivided / holed cases.
//
// Test summary:
//
// Geometry / exact:
//  - Square_SingleRectangle:        a 1000x1000 square -> exactly one rectangle tile.
//  - RightTriangle_TwoTriangles:    a right triangle -> two right-triangle tiles, area preserved.
//  - UnitMeshSize_ScalesTransform:  the transform scale is leg length / UnitMeshSize.
//
// Area conservation:
//  - AreaConserved_GeneralTriangle: a non-axis-aligned triangle conserves area within tolerance.
//  - Subdivisions_PreserveArea:     densifying segments keeps the total tiled area.
//  - OrientedBounds_ReducesShapes:  OrientedBounds tiles a rotated rectangle with fewer shapes.
//
// Passthrough / control flow:
//  - SplinePassthrough_Unchanged:   the original spline is forwarded on "Spline Out".
//  - NotClosed_SkipsDecomposition:  an open spline is forwarded but produces no points (warns).
//  - TooFewVertices_SkipsDecomposition: a closed 2-point spline produces no points (warns).
//
// Settings:
//  - ShapeTypeAttributeName_Override: the ShapeType attribute name is configurable.
//
// Polygon2D / holes:
//  - Polygon2D_Square_SingleRectangle:   a hole-free polygon square decomposes like the spline square.
//  - Polygon2D_SquareWithHole_ExcludesHole: a centred hole is left empty (net area, no pivot inside).
//  - Polygon2D_TwoHoles_NetArea:         two disjoint holes are both excluded (net area).
//  - Polygon2D_Passthrough_Unchanged:    the original polygon is forwarded on the default output.
// =============================================================================

#include "PCGTestsCommon.h"

#include "PCGCommon.h"
#include "PCGContext.h"
#include "Components/SplineComponent.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGSplineData.h"
#include "Data/PCGPolygon2DData.h"
#include "Elements/Spline/PCGTrapezoidalDecomposition.h"
#include "Curve/GeneralPolygon2.h"
#include "Polygon2.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"

#include "Math/UnrealMathUtility.h"

#include <catch2/catch_test_macros.hpp>

#include "TestHarness.h"

class FPCGTrapezoidalDecompositionTest : public PCGTests::FPCGSingleElementBaseTest<UPCGTrapezoidalDecompositionSettings>
{
public:
	// Mirror the pin labels (private to PCGTrapezoidalDecomposition.cpp).
	inline static const FName SplineInLabel = PCGPinConstants::DefaultInputLabel;
	inline static const FName SplineOutLabel = PCGPinConstants::DefaultOutputLabel;
	inline static const FName DecomposedPointsLabel = TEXT("DecomposedPoints");

	// Mirror PCGTrapezoidalDecomposition::EShapeType.
	static constexpr int32 ShapeNone = 0;
	static constexpr int32 ShapeTriangle = 1;
	static constexpr int32 ShapeRectangle = 2;

	/** Linear spline with one control point per location; keys 0..N-1. */
	UPCGSplineData* MakeLinearSpline(const TArray<FVector>& ControlPoints, bool bClosedLoop)
	{
		TArray<FSplinePoint> SplinePoints;
		SplinePoints.Reserve(ControlPoints.Num());
		for (int32 i = 0; i < ControlPoints.Num(); ++i)
		{
			SplinePoints.Emplace_GetRef(static_cast<float>(i), ControlPoints[i]).Type = ESplinePointType::Linear;
		}

		UPCGSplineData* SplineData = NewObject<UPCGSplineData>();
		SplineData->Initialize(SplinePoints, bClosedLoop, FTransform::Identity);
		return SplineData;
	}

	/** Axis-aligned square of the given side length on the Z=0 plane, centred at the origin. */
	UPCGSplineData* MakeSquare(double Side)
	{
		const double H = Side * 0.5;
		return MakeLinearSpline({ FVector(-H, -H, 0.0), FVector(H, -H, 0.0), FVector(H, H, 0.0), FVector(-H, H, 0.0) }, /*bClosedLoop=*/true);
	}

	void AddSplineInput(UPCGSplineData* SplineData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = SplineData;
		Tagged.Pin = SplineInLabel;
	}

	/** Axis-aligned square ring of the given side, centred at the origin. CCW by default (outer), CW for holes. */
	static TArray<FVector2D> SquareRing(double Side, bool bClockwise = false)
	{
		const double H = Side * 0.5;
		if (bClockwise)
		{
			return { FVector2D(-H, -H), FVector2D(-H, H), FVector2D(H, H), FVector2D(H, -H) };
		}
		return { FVector2D(-H, -H), FVector2D(H, -H), FVector2D(H, H), FVector2D(-H, H) };
	}

	/** Build a UPCGPolygon2DData on the Z=0 plane (identity transform) from an outer ring (CCW) and
	 *  optional holes (CW). */
	UPCGPolygon2DData* MakePolygon2D(const TArray<FVector2D>& Outer, const TArray<TArray<FVector2D>>& Holes = {})
	{
		auto MakeContour = [](const TArray<FVector2D>& Verts)
		{
			UE::Geometry::FPolygon2d Contour;
			for (const FVector2D& V : Verts)
			{
				Contour.AppendVertex(FVector2d(V.X, V.Y));
			}
			return Contour;
		};

		UE::Geometry::FGeneralPolygon2d GeneralPolygon;
		GeneralPolygon.SetOuter(MakeContour(Outer));
		for (const TArray<FVector2D>& Hole : Holes)
		{
			GeneralPolygon.AddHole(MakeContour(Hole), /*bCheckContainment=*/false, /*bCheckOrientation=*/false);
		}

		UPCGPolygon2DData* PolygonData = NewObject<UPCGPolygon2DData>();
		PolygonData->SetTransform(FTransform::Identity);
		PolygonData->SetPolygon(GeneralPolygon);
		return PolygonData;
	}

	void AddPolygonInput(UPCGPolygon2DData* PolygonData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = PolygonData;
		Tagged.Pin = SplineInLabel; // shared DefaultInputLabel
	}

	TArray<FPCGTaggedData> GetSplineOutputs() const
	{
		return Context->OutputData.GetInputsByPin(SplineOutLabel);
	}

	TArray<FPCGTaggedData> GetPointOutputs() const
	{
		return Context->OutputData.GetInputsByPin(DecomposedPointsLabel);
	}

	/** The single point data emitted on "Decomposed Points" (nullptr if not exactly one). */
	const UPCGBasePointData* GetSinglePointOutput() const
	{
		const TArray<FPCGTaggedData> Outputs = GetPointOutputs();
		return Outputs.Num() == 1 ? Cast<UPCGBasePointData>(Outputs[0].Data) : nullptr;
	}

	template <typename T>
	TArray<T> ReadAttribute(const UPCGData* Data, FName AttributeName) const
	{
		TArray<T> Result;
		const FPCGAttributePropertySelector Selector = FPCGAttributePropertySelector::CreateAttributeSelector(AttributeName);
		const TUniquePtr<const IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateConstAccessor(Data, Selector);
		const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(Data, Selector);
		if (!Accessor.IsValid() || !Keys.IsValid())
		{
			return Result;
		}
		Result.SetNumUninitialized(Keys->GetNum());
		Accessor->GetRange<T>(Result, 0, *Keys);
		return Result;
	}

	bool HasAttribute(const UPCGData* Data, FName AttributeName) const
	{
		const FPCGAttributePropertySelector Selector = FPCGAttributePropertySelector::CreateAttributeSelector(AttributeName);
		return PCGAttributeAccessorHelpers::CreateConstAccessor(Data, Selector).IsValid();
	}

	/** World area covered by all tiles, reconstructed from each point's transform scale + ShapeType.
	 *  Legs are perpendicular, so a tile's world footprint is (scale.X * UnitMeshSize) x (scale.Y * UnitMeshSize),
	 *  halved for triangles. */
	double SumTiledArea(const UPCGBasePointData* Data) const
	{
		const TArray<int32> Types = ReadAttribute<int32>(Data, TypedSettings->ShapeTypeAttributeName);
		const TConstPCGValueRange<FTransform> Transforms = Data->GetConstTransformValueRange();
		const double UnitMeshSize = TypedSettings->UnitMeshSize;

		double Total = 0.0;
		for (int32 i = 0; i < Data->GetNumPoints(); ++i)
		{
			const FVector Scale = Transforms[i].GetScale3D();
			const double RectArea = (Scale.X * UnitMeshSize) * (Scale.Y * UnitMeshSize);
			if (Types[i] == ShapeTriangle)
			{
				Total += 0.5 * RectArea;
			}
			else if (Types[i] == ShapeRectangle)
			{
				Total += RectArea;
			}
		}
		return Total;
	}

	/** Shoelace area of a polygon's X/Y (valid for Z=0 inputs). */
	static double PolygonAreaXY(const TArray<FVector>& Pts)
	{
		double Sum = 0.0;
		const int32 N = Pts.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const FVector& A = Pts[i];
			const FVector& B = Pts[(i + 1) % N];
			Sum += A.X * B.Y - B.X * A.Y;
		}
		return FMath::Abs(Sum) * 0.5;
	}
};

/**
 * A 1000x1000 axis-aligned square has a single vertical strip with a flat top and bottom, so the
 * decomposition collapses to exactly one rectangle covering the whole square. The rectangle's pivot
 * is the square's lower-left corner (the square is centred on the origin, so that is (-500,-500,0))
 * and the transform scale is the side length divided by the default UnitMeshSize (1000 / 100 = 10).
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::Square_SingleRectangle", "[PCG][TrapezoidalDecomposition]")
{
	AddSplineInput(MakeSquare(1000.0));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 1);

	const TArray<int32> Types = ReadAttribute<int32>(OutData, TEXT("ShapeType"));
	REQUIRE(Types.Num() == 1);
	CHECK(Types[0] == ShapeRectangle);

	const TConstPCGValueRange<FTransform> Transforms = OutData->GetConstTransformValueRange();
	CHECK(Transforms[0].GetLocation().Equals(FVector(-500.0, -500.0, 0.0), /*Tolerance=*/1.0));

	const FVector Scale = Transforms[0].GetScale3D();
	CHECK(FMath::IsNearlyEqual(Scale.X, 10.0, /*Tolerance=*/0.01));
	CHECK(FMath::IsNearlyEqual(Scale.Y, 10.0, /*Tolerance=*/0.01));

	// Area must be conserved exactly for an axis-aligned square.
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), 1000.0 * 1000.0, /*Tolerance=*/1.0));
}

/**
 * A right triangle (legs 1000 along +X and +Y) forms a single "spike" strip with no horizontal
 * band, so it is triangulated into two right triangles (altitude dropped from the right-angle apex
 * to the hypotenuse). Both tiles are triangles and together they conserve the triangle's area.
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::RightTriangle_TwoTriangles", "[PCG][TrapezoidalDecomposition]")
{
	const TArray<FVector> Verts = { FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0), FVector(0.0, 1000.0, 0.0) };
	AddSplineInput(MakeLinearSpline(Verts, /*bClosedLoop=*/true));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 2);

	const TArray<int32> Types = ReadAttribute<int32>(OutData, TEXT("ShapeType"));
	REQUIRE(Types.Num() == 2);
	CHECK(Types[0] == ShapeTriangle);
	CHECK(Types[1] == ShapeTriangle);

	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), PolygonAreaXY(Verts), /*Tolerance=*/PolygonAreaXY(Verts) * 0.01));
}

/**
 * A non-axis-aligned convex triangle exercises the spike-triangulation path with arbitrarily
 * oriented legs. The sum of tile areas must match the polygon area within a small tolerance
 * (only sliver tiles at sharp tips are culled).
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::AreaConserved_GeneralTriangle", "[PCG][TrapezoidalDecomposition]")
{
	const TArray<FVector> Verts = { FVector(0.0, 0.0, 0.0), FVector(1000.0, 200.0, 0.0), FVector(300.0, 1000.0, 0.0) };
	AddSplineInput(MakeLinearSpline(Verts, /*bClosedLoop=*/true));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() >= 1);

	const double PolyArea = PolygonAreaXY(Verts);
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), PolyArea, /*Tolerance=*/PolyArea * 0.02));
}

/**
 * The transform scale is the world leg length divided by UnitMeshSize, so halving UnitMeshSize
 * doubles the scale for the same geometry. Square side 1000 with UnitMeshSize 50 -> scale 20.
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::UnitMeshSize_ScalesTransform", "[PCG][TrapezoidalDecomposition]")
{
	TypedSettings->UnitMeshSize = 50.0;
	AddSplineInput(MakeSquare(1000.0));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 1);

	const FVector Scale = OutData->GetConstTransformValueRange()[0].GetScale3D();
	CHECK(FMath::IsNearlyEqual(Scale.X, 20.0, /*Tolerance=*/0.01));
	CHECK(FMath::IsNearlyEqual(Scale.Y, 20.0, /*Tolerance=*/0.01));
}

/**
 * Densifying each segment must not change the tiled area: a subdivided square still tiles to the
 * same total area (just split across more strips).
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::Subdivisions_PreserveArea", "[PCG][TrapezoidalDecomposition]")
{
	TypedSettings->SubdivisionsPerSegment = 2;
	AddSplineInput(MakeSquare(1000.0));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), 1000.0 * 1000.0, /*Tolerance=*/1000.0 * 1000.0 * 0.01));
}

/**
 * OrientedBounds aligns the local basis to a rotated rectangle's edges, so it tiles it with far fewer
 * shapes than WorldAxes (which slices the slanted rectangle into many triangles). Area is conserved
 * either way. (Regression: OrientedBounds previously under-covered such rectangles by ~half due to a
 * fragile left-boundary crossing sample in BuildTrapezoids -- see the +Eps left bias fix.)
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::OrientedBounds_ReducesShapes", "[PCG][TrapezoidalDecomposition]")
{
	// A 1000 x 400 rectangle rotated 30 degrees about Z, on the Z=0 plane.
	const double Angle = FMath::DegreesToRadians(30.0);
	const double C = FMath::Cos(Angle);
	const double S = FMath::Sin(Angle);
	auto Rotate = [C, S](double X, double Y) { return FVector(X * C - Y * S, X * S + Y * C, 0.0); };
	const TArray<FVector> Verts = { Rotate(-500.0, -200.0), Rotate(500.0, -200.0), Rotate(500.0, 200.0), Rotate(-500.0, 200.0) };
	const double PolyArea = PolygonAreaXY(Verts);

	AddSplineInput(MakeLinearSpline(Verts, /*bClosedLoop=*/true));

	// WorldAxes (default): many shapes, full area coverage.
	TypedSettings->LocalOrientation = EPCGTrapezoidLocalOrientation::WorldAxes;
	ExecuteElement();
	CHECK(NumErrors == 0);
	const UPCGBasePointData* WorldData = GetSinglePointOutput();
	REQUIRE(WorldData != nullptr);
	const int32 WorldShapeCount = WorldData->GetNumPoints();
	CHECK(WorldShapeCount > 1);
	CHECK(FMath::IsNearlyEqual(SumTiledArea(WorldData), PolyArea, /*Tolerance=*/PolyArea * 0.02));

	// OrientedBounds: aligns to the rectangle -> strictly fewer shapes.
	TypedSettings->LocalOrientation = EPCGTrapezoidLocalOrientation::OrientedBounds;
	ExecuteElement();
	CHECK(NumErrors == 0);
	const UPCGBasePointData* OrientedData = GetSinglePointOutput();
	REQUIRE(OrientedData != nullptr);
	CHECK(OrientedData->GetNumPoints() < WorldShapeCount);
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OrientedData), PolyArea, /*Tolerance=*/PolyArea * 0.02));
}

/** The original spline is always forwarded unchanged on the "Spline Out" pin. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::SplinePassthrough_Unchanged", "[PCG][TrapezoidalDecomposition]")
{
	UPCGSplineData* InputSpline = MakeSquare(1000.0);
	AddSplineInput(InputSpline);

	ExecuteElement();

	CHECK(NumErrors == 0);

	const TArray<FPCGTaggedData> SplineOutputs = GetSplineOutputs();
	REQUIRE(SplineOutputs.Num() == 1);
	// The same spline object is forwarded (not a copy).
	CHECK(SplineOutputs[0].Data == InputSpline);
	const UPCGSplineData* OutSpline = Cast<UPCGSplineData>(SplineOutputs[0].Data);
	REQUIRE(OutSpline != nullptr);
	CHECK(OutSpline->IsClosed());
}

/** An open (non-closed) spline is forwarded but skipped for decomposition, emitting no points. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::NotClosed_SkipsDecomposition", "[PCG][TrapezoidalDecomposition]")
{
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0), FVector(1000.0, 1000.0, 0.0) }, /*bClosedLoop=*/false));

	FSuppressErrorsScope Suppress(*this);
	ExecuteElement();

	// Skipping is a warning, not an error.
	CHECK(NumErrors == 0);
	CHECK(NumWarnings >= 1);

	// Spline still passes through, but no points are produced.
	CHECK(GetSplineOutputs().Num() == 1);
	CHECK(GetPointOutputs().Num() == 0);
}

/** A closed spline with fewer than 3 vertices cannot form a polygon: warns and emits no points. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::TooFewVertices_SkipsDecomposition", "[PCG][TrapezoidalDecomposition]")
{
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }, /*bClosedLoop=*/true));

	FSuppressErrorsScope Suppress(*this);
	ExecuteElement();

	CHECK(NumErrors == 0);
	CHECK(NumWarnings >= 1);
	CHECK(GetSplineOutputs().Num() == 1);
	CHECK(GetPointOutputs().Num() == 0);
}

/** The ShapeType attribute name is configurable; the default name must then be absent. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::ShapeTypeAttributeName_Override", "[PCG][TrapezoidalDecomposition]")
{
	TypedSettings->ShapeTypeAttributeName = TEXT("MyShape");
	AddSplineInput(MakeSquare(1000.0));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);

	CHECK(HasAttribute(OutData, TEXT("MyShape")));
	CHECK(!HasAttribute(OutData, TEXT("ShapeType")));

	const TArray<int32> Types = ReadAttribute<int32>(OutData, TEXT("MyShape"));
	REQUIRE(Types.Num() == 1);
	CHECK(Types[0] == ShapeRectangle);
}

// =============================================================================
// Polygon2D input (UPCGPolygon2DData), including holes.
// =============================================================================

/** A hole-free Polygon2D square decomposes exactly like the equivalent spline: one rectangle. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::Polygon2D_Square_SingleRectangle", "[PCG][TrapezoidalDecomposition]")
{
	AddPolygonInput(MakePolygon2D(SquareRing(1000.0)));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 1);

	const TArray<int32> Types = ReadAttribute<int32>(OutData, TEXT("ShapeType"));
	REQUIRE(Types.Num() == 1);
	CHECK(Types[0] == ShapeRectangle);
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), 1000.0 * 1000.0, /*Tolerance=*/1.0));
}

/**
 * A 1000-square Polygon2D with a centred 200-square hole tiles only the solid region: the net tiled
 * area is outer - hole (= 960000) and no tile pivot lands strictly inside the hole. If holes were
 * ignored the area would be the full 1000000 (~4% high), so the area check alone proves exclusion.
 */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::Polygon2D_SquareWithHole_ExcludesHole", "[PCG][TrapezoidalDecomposition]")
{
	AddPolygonInput(MakePolygon2D(SquareRing(1000.0), { SquareRing(200.0, /*bClockwise=*/true) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() >= 1);

	const double NetArea = 1000.0 * 1000.0 - 200.0 * 200.0; // 960000
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), NetArea, /*Tolerance=*/NetArea * 0.02));

	// No tile pivot strictly inside the hole interior [-100,100]^2.
	const TConstPCGValueRange<FTransform> Transforms = OutData->GetConstTransformValueRange();
	bool bAnyPivotInsideHole = false;
	for (int32 i = 0; i < OutData->GetNumPoints(); ++i)
	{
		const FVector L = Transforms[i].GetLocation();
		if (L.X > -99.0 && L.X < 99.0 && L.Y > -99.0 && L.Y < 99.0)
		{
			bAnyPivotInsideHole = true;
		}
	}
	CHECK_FALSE(bAnyPivotInsideHole);
}

/** Two disjoint holes are both excluded: net area = outer - 2 * hole. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::Polygon2D_TwoHoles_NetArea", "[PCG][TrapezoidalDecomposition]")
{
	auto Shift = [](const TArray<FVector2D>& Ring, const FVector2D& Delta)
	{
		TArray<FVector2D> Shifted;
		for (const FVector2D& V : Ring)
		{
			Shifted.Add(V + Delta);
		}
		return Shifted;
	};

	const TArray<FVector2D> HoleA = Shift(SquareRing(200.0, /*bClockwise=*/true), FVector2D(-250.0, 0.0));
	const TArray<FVector2D> HoleB = Shift(SquareRing(200.0, /*bClockwise=*/true), FVector2D(250.0, 0.0));
	AddPolygonInput(MakePolygon2D(SquareRing(1000.0), { HoleA, HoleB }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSinglePointOutput();
	REQUIRE(OutData != nullptr);

	const double NetArea = 1000.0 * 1000.0 - 2.0 * 200.0 * 200.0; // 920000
	CHECK(FMath::IsNearlyEqual(SumTiledArea(OutData), NetArea, /*Tolerance=*/NetArea * 0.02));
}

/** The original Polygon2D is forwarded unchanged on the default output pin. */
TEST_CASE_METHOD(FPCGTrapezoidalDecompositionTest, "PCG::TrapezoidalDecomposition::Polygon2D_Passthrough_Unchanged", "[PCG][TrapezoidalDecomposition]")
{
	UPCGPolygon2DData* InputPolygon = MakePolygon2D(SquareRing(1000.0));
	AddPolygonInput(InputPolygon);

	ExecuteElement();

	CHECK(NumErrors == 0);

	const TArray<FPCGTaggedData> Outputs = GetSplineOutputs(); // DefaultOutputLabel
	REQUIRE(Outputs.Num() == 1);
	CHECK(Outputs[0].Data == InputPolygon);
}
