// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "Generators/SweepGenerator.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/PolyPathFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

// Tests for UE-402040: primitive-from-list functions must not overflow int32 buffer
// sizes, allocate without bound, or emit degenerate geometry (duplicate rings,
// duplicate Voronoi cells, non-manifold 2-point loops).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptPrimitiveListSizeValidationTest,
	"GeometryScript.Primitives.FromLists.SizeValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptPrimitiveListSizeValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::Geometry;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	const TArray<FVector2D> SquareProfile = { FVector2D(0, 0), FVector2D(10, 0), FVector2D(10, 10), FVector2D(0, 10) };

	// A looped sweep with a 2-point path is rejected instead of generating non-manifold rungs
	{
		AddExpectedError(TEXT("AppendSimpleSweptPolygon: SweepPath array requires at least 2 positions, or 3 for a loop"), EAutomationExpectedErrorFlags::Contains, 1);

		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		FGeometryScriptPrimitiveOptions PrimitiveOptions;
		const TArray<FVector> TwoPointPath = { FVector(0, 0, 0), FVector(0, 0, 100) };
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSimpleSweptPolygon(
			Mesh, PrimitiveOptions, FTransform::Identity, SquareProfile, TwoPointPath,
			/*bLoop*/ true, /*bCapped*/ false, 1.0f, 1.0f, 0.0f, -1.0f, Debug);

		// A 3-point looped path works
		const TArray<FVector> ThreePointPath = { FVector(0, 0, 0), FVector(0, 0, 100), FVector(0, 100, 50) };
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSimpleSweptPolygon(
			Mesh, PrimitiveOptions, FTransform::Identity, SquareProfile, ThreePointPath,
			/*bLoop*/ true, /*bCapped*/ false, 1.0f, 1.0f, 0.0f, -1.0f, Debug);
		UTEST_TRUE("Looped 3-point sweep produced triangles", Mesh->GetMeshRef().TriangleCount() > 0);
		UTEST_TRUE("Looped sweep is closed", Mesh->GetMeshRef().IsClosed());
	}

	// Extrude emits each ring once
	{
		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		FGeometryScriptPrimitiveOptions PrimitiveOptions;
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSimpleExtrudePolygon(
			Mesh, PrimitiveOptions, FTransform::Identity, SquareProfile, 50.0f, /*HeightSteps*/ 1,
			/*bCapped*/ false, EGeometryScriptPrimitiveOriginMode::Base, Debug);
		UTEST_EQUAL("Uncapped 1-step extrude has two rings of vertices", Mesh->GetMeshRef().VertexCount(), 2 * SquareProfile.Num());
	}

	// Oversized sweep buffer sizes produce an empty mesh instead of wrapping int32
	{
		FGeneralizedCylinderGenerator SweepGen;
		constexpr int32 ProfilePoints = 70000;
		for (int32 PointIndex = 0; PointIndex < ProfilePoints; ++PointIndex)
		{
			const double Angle = 2.0 * PI * double(PointIndex) / double(ProfilePoints);
			SweepGen.CrossSection.AppendVertex(FVector2d(FMath::Cos(Angle), FMath::Sin(Angle)) * 100.0);
		}
		for (int32 PathIndex = 0; PathIndex < 70000; ++PathIndex)
		{
			SweepGen.Path.Add(FVector3d(0, 0, PathIndex));
		}
		SweepGen.InitialFrame = FFrame3d(SweepGen.Path[0]);
		SweepGen.Generate();
		UTEST_EQUAL("Oversized sweep generated no vertices", SweepGen.Vertices.Num(), 0);
	}

	// GeometryScript reports an oversized sweep and leaves the target mesh unchanged
	{
		AddExpectedError(TEXT("AppendSimpleSweptPolygon: the swept mesh would exceed the int32 buffer size limit"), EAutomationExpectedErrorFlags::Contains, 1);

		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		const int32 TrianglesBefore = Mesh->GetMeshRef().TriangleCount();
		TArray<FVector2D> HugeProfile;
		TArray<FVector> HugePath;
		constexpr int32 NumPoints = 70000;
		for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
		{
			const double Angle = 2.0 * PI * double(PointIndex) / double(NumPoints);
			HugeProfile.Add(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 100.0);
			HugePath.Add(FVector(0, 0, PointIndex));
		}
		UGeometryScriptDebug* const SweepDebug = NewObject<UGeometryScriptDebug>();
		FGeometryScriptPrimitiveOptions PrimitiveOptions;
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSimpleSweptPolygon(
			Mesh, PrimitiveOptions, FTransform::Identity, HugeProfile, HugePath,
			/*bLoop*/ false, /*bCapped*/ false, 1.0f, 1.0f, 0.0f, -1.0f, SweepDebug);
		UTEST_EQUAL("Oversized sweep reported one error", SweepDebug->Messages.Num(), 1);
		UTEST_EQUAL("Target mesh is unchanged", Mesh->GetMeshRef().TriangleCount(), TrianglesBefore);
	}

	// Duplicate Voronoi cell requests are deduplicated
	{
		const TArray<FVector2D> Sites = { FVector2D(0, 0), FVector2D(100, 0), FVector2D(0, 100), FVector2D(100, 100) };
		FGeometryScriptPrimitiveOptions PrimitiveOptions;

		UDynamicMesh* const UniqueMesh = NewObject<UDynamicMesh>();
		FGeometryScriptVoronoiOptions UniqueOptions;
		UniqueOptions.CreateCells = { 0, 1 };
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendVoronoiDiagram2D(UniqueMesh, PrimitiveOptions, FTransform::Identity, Sites, UniqueOptions, Debug);

		UDynamicMesh* const DuplicatedMesh = NewObject<UDynamicMesh>();
		FGeometryScriptVoronoiOptions DuplicatedOptions;
		DuplicatedOptions.CreateCells = { 0, 0, 1, 1, 0 };
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendVoronoiDiagram2D(DuplicatedMesh, PrimitiveOptions, FTransform::Identity, Sites, DuplicatedOptions, Debug);

		UTEST_EQUAL("Duplicate cell requests add each cell once",
			DuplicatedMesh->GetMeshRef().TriangleCount(), UniqueMesh->GetMeshRef().TriangleCount());
	}

	// Constrained edge helpers guard the Start + NumVertices overflow, and Chain applies Start
	{
		UTEST_EQUAL("Overflowing loop request returns empty", UGeometryScriptLibrary_MeshPrimitiveFunctions::CreateConstrainedEdgesLoop(MAX_int32, 10).Num(), 0);
		UTEST_EQUAL("Overflowing chain request returns empty", UGeometryScriptLibrary_MeshPrimitiveFunctions::CreateConstrainedEdgesChain(MAX_int32, 10).Num(), 0);

		const TArray<FIntPoint> Chain = UGeometryScriptLibrary_MeshPrimitiveFunctions::CreateConstrainedEdgesChain(3, 5);
		UTEST_EQUAL("Chain has two edges", Chain.Num(), 2);
		UTEST_TRUE("Chain edges start at Start", Chain[0] == FIntPoint(5, 6) && Chain[1] == FIntPoint(6, 7));

		const TArray<FIntPoint> Loop = UGeometryScriptLibrary_MeshPrimitiveFunctions::CreateConstrainedEdgesLoop(3, 5);
		UTEST_EQUAL("Loop has three edges", Loop.Num(), 3);
		UTEST_TRUE("Loop edges start at Start", Loop[0] == FIntPoint(7, 5) && Loop[1] == FIntPoint(5, 6) && Loop[2] == FIntPoint(6, 7));
	}

	// Circle/arc path point counts are clamped
	{
		const FGeometryScriptPolyPath TinyPath = UGeometryScriptLibrary_PolyPathFunctions::CreateCirclePath3D(FTransform::Identity, 10.0f, -5);
		UTEST_EQUAL("Negative point count clamps to 2", TinyPath.Path->Num(), 2);

		const FGeometryScriptPolyPath HugePath = UGeometryScriptLibrary_PolyPathFunctions::CreateArcPath2D(FVector2D::ZeroVector, 10.0f, MAX_int32, 0.0f, 90.0f);
		UTEST_EQUAL("Huge point count is clamped", HugePath.Path->Num(), 1000000);
	}

	UTEST_EQUAL("Only the expected error was reported", Debug->Messages.Num(), 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
