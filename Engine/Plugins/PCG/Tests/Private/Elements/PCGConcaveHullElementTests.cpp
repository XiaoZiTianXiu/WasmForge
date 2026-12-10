// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// =============================================================================
// PCG Concave Hull Element Tests
//
// Tests for UPCGConcaveHullSettings (Engine/Plugins/PCG/Source/PCG/Private/Elements/PCGConcaveHull.cpp),
// a Park & Oh "dig into the convex hull" concave-hull element.
//
// The tests exercise the element end-to-end: feed in a UPCGBasePointData with hand-placed XY
// positions, run the element, read the output point data, and assert on the resulting polygon
// (number of vertices, geometric ordering, and non-self-intersection).
//
// Test summary:
//
// Input validation:
//  - LessThanThreePoints_Rejected:   < 3 input points emits a warning and forward the input.
//
// Fitness gate:
//  - SquareNoInnerPoints_ReturnsHull: 4 corners only -> output is the 4 convex-hull vertices.
//  - InnerPointNearEdge_LowFitness:   inner point gets inserted at default Fitness (output has 5).
//  - InnerPointNearEdge_HighFitness:  same input, Fitness 10.0 -> inner point not inserted (output 4).
//
// Polygon validity:
//  - DenseScatter_NoSelfIntersection: low Fitness on a deterministic random scatter -> output
//                                    polygon has no crossing edges (pairwise SegmentIntersection2D).
//
// Wraparound:
//  - InsertOnWraparoundEdge:         candidate must land on the edge between the last and first
//                                    convex-hull vertex; verifies the wraparound Insert at
//                                    ConcaveIndex+1 == Num() works (appends, not prepends).
// =============================================================================

#include "PCGTestsCommon.h"

#include "PCGContext.h"
#include "PCGCommon.h"
#include "Data/PCGBasePointData.h"
#include "Elements/PCGConcaveHull.h"

#include "Math/RandomStream.h"
#include "Math/UnrealMathUtility.h"

#include <catch2/catch_test_macros.hpp>

#include "TestHarness.h"

namespace PCGConcaveHullTests
{
	/** Returns true if no pair of polygon edges crosses (edges sharing a vertex are skipped). */
	static bool IsPolygonSimple(const TArray<FVector>& Positions)
	{
		const int32 N = Positions.Num();
		if (N < 3)
		{
			return true;
		}

		for (int32 i = 0; i < N; ++i)
		{
			const FVector& A1 = Positions[i];
			const FVector& A2 = Positions[(i + 1) % N];
			for (int32 j = i + 1; j < N; ++j)
			{
				// Adjacent edges share an endpoint - SegmentIntersection2D is endpoint-inclusive,
				// so we skip them. Same for the wraparound pair (last-first).
				if (j == i + 1)
				{
					continue;
				}
				if (i == 0 && j == N - 1)
				{
					continue;
				}

				const FVector& B1 = Positions[j];
				const FVector& B2 = Positions[(j + 1) % N];

				FVector Unused;
				if (FMath::SegmentIntersection2D(A1, A2, B1, B2, Unused))
				{
					return false;
				}
			}
		}
		return true;
	}
}

class FPCGConcaveHullTest : public PCGTests::FPCGSingleElementBaseTest<UPCGConcaveHullSettings>
{
public:
	/** Create a UPCGBasePointData whose point transforms have the given XY locations (Z = 0). */
	UPCGBasePointData* MakePointData(const TArray<FVector2D>& Positions2D)
	{
		UPCGBasePointData* PointData = CreatePointData();
		PointData->SetNumPoints(Positions2D.Num());
		PointData->AllocateProperties(EPCGPointNativeProperties::Transform);

		FPCGPointValueRanges ValueRanges(PointData, /*bAllocate=*/false);
		for (int32 i = 0; i < Positions2D.Num(); ++i)
		{
			ValueRanges.TransformRange[i] = FTransform(FVector(Positions2D[i].X, Positions2D[i].Y, 0.0));
		}
		return PointData;
	}

	void AddInput(UPCGBasePointData* PointData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = PointData;
		Tagged.Pin = PCGPinConstants::DefaultInputLabel;
	}

	const UPCGBasePointData* GetSingleOutput() const
	{
		const TArray<FPCGTaggedData> Outputs = Context->OutputData.GetInputsByPin(PCGPinConstants::DefaultOutputLabel);
		if (Outputs.Num() != 1)
		{
			return nullptr;
		}
		return Cast<UPCGBasePointData>(Outputs[0].Data);
	}

	/** Convenience: read the output XY positions in polygon order. */
	TArray<FVector> GetOutputPositions() const
	{
		TArray<FVector> Result;
		const UPCGBasePointData* OutData = GetSingleOutput();
		if (!OutData)
		{
			return Result;
		}
		const TConstPCGValueRange<FTransform> Transforms = OutData->GetConstTransformValueRange();
		Result.Reserve(Transforms.Num());
		for (const FTransform& T : Transforms)
		{
			Result.Add(T.GetLocation());
		}
		return Result;
	}
};

/**
 * Less than 3 input points: the element should log a warning and forward the input.
 */
TEST_CASE_METHOD(FPCGConcaveHullTest, "PCG::ConcaveHull::LessThanThreePoints_Rejected", "[PCG][ConcaveHull]")
{
	UPCGBasePointData* PointInputData = MakePointData({ FVector2D(0.0, 0.0), FVector2D(1.0, 0.0) });
	AddInput(PointInputData);
	
	FSuppressErrorsScope SuppressErrors(*this);

	ExecuteElement();

	CHECK(NumErrors == 0);
	CHECK(NumWarnings >= 1);

	const TArray<FPCGTaggedData> Outputs = Context->OutputData.GetInputsByPin(PCGPinConstants::DefaultOutputLabel);
	CHECK(Outputs.Num() == 1);
	CHECK(Outputs[0].Data == PointInputData);
}

/**
 * 4 corner points of an axis-aligned square. With no interior points, the output should be the
 * convex hull itself (4 vertices, no insertions possible).
 */
TEST_CASE_METHOD(FPCGConcaveHullTest, "PCG::ConcaveHull::SquareNoInnerPoints_ReturnsHull", "[PCG][ConcaveHull]")
{
	AddInput(MakePointData({
		FVector2D(0.0, 0.0),
		FVector2D(10.0, 0.0),
		FVector2D(10.0, 10.0),
		FVector2D(0.0, 10.0),
	}));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	CHECK(OutData->GetNumPoints() == 4);
	CHECK(PCGConcaveHullTests::IsPolygonSimple(GetOutputPositions()));
}

/**
 * Square + one interior point near the middle of the bottom edge. With the default Fitness = 1.0
 * the ratio (edge length / distance) is well above 1, so the inner point should be inserted into
 * the hull and the output is 5 vertices.
 *
 * Geometry: bottom edge length = 10, inner point at (5, 2) -> distance 2 -> ratio 5.0 > 1.0.
 */
TEST_CASE_METHOD(FPCGConcaveHullTest, "PCG::ConcaveHull::InnerPointNearEdge_LowFitness", "[PCG][ConcaveHull]")
{
	TypedSettings->Fitness = 1.0;

	AddInput(MakePointData({
		FVector2D(0.0, 0.0),
		FVector2D(10.0, 0.0),
		FVector2D(10.0, 10.0),
		FVector2D(0.0, 10.0),
		FVector2D(5.0, 2.0), // close to the bottom edge
	}));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	CHECK(OutData->GetNumPoints() == 5);

	const TArray<FVector> Positions = GetOutputPositions();
	CHECK(PCGConcaveHullTests::IsPolygonSimple(Positions));

	// The inner point (5, 2) must appear in the output polygon.
	bool bFoundInner = false;
	for (const FVector& Pos : Positions)
	{
		if (FMath::IsNearlyEqual(Pos.X, 5.0) && FMath::IsNearlyEqual(Pos.Y, 2.0))
		{
			bFoundInner = true;
			break;
		}
	}
	CHECK(bFoundInner);
}

/**
 * Same geometry as InnerPointNearEdge_LowFitness but with Fitness = 10.0. The candidate ratio
 * is 5.0, which fails Ratio > Fitness, so the inner point should NOT be inserted and the output
 * remains the 4-vertex convex hull.
 */
TEST_CASE_METHOD(FPCGConcaveHullTest, "PCG::ConcaveHull::InnerPointNearEdge_HighFitness", "[PCG][ConcaveHull]")
{
	TypedSettings->Fitness = 10.0;

	AddInput(MakePointData({
		FVector2D(0.0, 0.0),
		FVector2D(10.0, 0.0),
		FVector2D(10.0, 10.0),
		FVector2D(0.0, 10.0),
		FVector2D(5.0, 2.0),
	}));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	CHECK(OutData->GetNumPoints() == 4);
	CHECK(PCGConcaveHullTests::IsPolygonSimple(GetOutputPositions()));
}

/**
 * A denser deterministic scatter at aggressive threshold. The output polygon may bite arbitrarily
 * deep into the point cloud, but the intersection-test retry loop must guarantee no crossing edges.
 */
TEST_CASE_METHOD(FPCGConcaveHullTest, "PCG::ConcaveHull::DenseScatter_NoSelfIntersection", "[PCG][ConcaveHull]")
{
	TypedSettings->Fitness = 0.1;

	constexpr int32 NumPoints = 80;
	FRandomStream Rng(/*Seed=*/1337);

	TArray<FVector2D> Positions;
	Positions.Reserve(NumPoints);

	// Box corners pinned so the convex hull is predictable.
	Positions.Add(FVector2D(0.0, 0.0));
	Positions.Add(FVector2D(100.0, 0.0));
	Positions.Add(FVector2D(100.0, 100.0));
	Positions.Add(FVector2D(0.0, 100.0));

	for (int32 i = 4; i < NumPoints; ++i)
	{
		Positions.Add(FVector2D(Rng.FRandRange(2.0, 98.0), Rng.FRandRange(2.0, 98.0)));
	}

	AddInput(MakePointData(Positions));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	CHECK(OutData->GetNumPoints() >= 4); // at minimum the convex hull survives
	CHECK(PCGConcaveHullTests::IsPolygonSimple(GetOutputPositions()));
}

/**
 * Force a wraparound insertion. With corners at (0,0), (10,0), (10,10), (0,10) and an inner point
 * close to the LEFT edge at (1, 5), the convex-hull ordering produced by Andrew's monotone chain
 * places the left edge as the wraparound segment (last hull vertex -> first hull vertex). The
 * insertion site is therefore Insert(NewPoint, ConcaveIndex+1) where ConcaveIndex+1 == Num(), i.e.
 * an append. We verify the inner point ends up in the polygon and the polygon stays simple.
 */
TEST_CASE_METHOD(FPCGConcaveHullTest, "PCG::ConcaveHull::InsertOnWraparoundEdge", "[PCG][ConcaveHull]")
{
	TypedSettings->Fitness = 1.0;

	AddInput(MakePointData({
		FVector2D(0.0, 0.0),
		FVector2D(10.0, 0.0),
		FVector2D(10.0, 10.0),
		FVector2D(0.0, 10.0),
		FVector2D(1.0, 5.0), // close to the left (wraparound) edge
	}));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	CHECK(OutData->GetNumPoints() == 5);

	const TArray<FVector> Positions = GetOutputPositions();
	CHECK(PCGConcaveHullTests::IsPolygonSimple(Positions));

	bool bFoundInner = false;
	for (const FVector& Pos : Positions)
	{
		if (FMath::IsNearlyEqual(Pos.X, 1.0) && FMath::IsNearlyEqual(Pos.Y, 5.0))
		{
			bFoundInner = true;
			break;
		}
	}
	CHECK(bFoundInner);
}
