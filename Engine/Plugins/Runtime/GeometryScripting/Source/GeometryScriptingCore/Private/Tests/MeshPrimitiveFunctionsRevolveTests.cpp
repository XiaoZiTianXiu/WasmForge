// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "Generators/RevolveGenerator.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

// Tests for UE-402037: degenerate revolve inputs (too few steps for a closed revolve,
// paths that weld away on the axis) must produce valid or empty output, not crash in
// the hard-normals path.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptRevolveDegenerateInputsTest,
	"GeometryScript.Primitives.Revolve.DegenerateInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptRevolveDegenerateInputsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Geometry;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();

	FGeometryScriptRevolveOptions HardNormalOptions;
	HardNormalOptions.bHardNormals = true;

	// Step clamping on a full 360 revolve means degenerate inputs still produce valid output
	for (const int32 MajorSteps : { -1, 0, 1, 2 })
	{
		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendTorus(Mesh, 
			FGeometryScriptPrimitiveOptions(), 
			FTransform::Identity, 
			HardNormalOptions, 
			50.0f, 
			10.0f, 
			MajorSteps, 
			8, 
			EGeometryScriptPrimitiveOriginMode::Center, 
			Debug);

		UTEST_GREATER("Degenerate-step torus produced triangles", Mesh->GetMeshRef().TriangleCount(), 0);
		UTEST_TRUE("Degenerate-step torus is closed", Mesh->GetMeshRef().IsClosed());
		UTEST_TRUE("Degenerate-step torus has normals", Mesh->GetMeshRef().HasAttributes() && Mesh->GetMeshRef().Attributes()->PrimaryNormals()->ElementCount() > 0);
	}

	// A 2-step PARTIAL revolve is valid manifold geometry and the clamp must leave it alone, so it has fewer triangles than the same revolve with 3 steps
	{
		const TArray<FVector2D> SquareProfile = { FVector2D(0, 0), FVector2D(10, 0), FVector2D(10, 10), FVector2D(0, 10) };
		FGeometryScriptRevolveOptions PartialOptions;
		PartialOptions.RevolveDegrees = 180.0f;
		PartialOptions.bHardNormals = true;

		UDynamicMesh* const TwoStepMesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendRevolvePolygon(
			TwoStepMesh, FGeometryScriptPrimitiveOptions(), FTransform::Identity, SquareProfile, PartialOptions, 30.0f, 2, Debug);

		UDynamicMesh* const ThreeStepMesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendRevolvePolygon(
			ThreeStepMesh, FGeometryScriptPrimitiveOptions(), FTransform::Identity, SquareProfile, PartialOptions, 30.0f, 3, Debug);

		UTEST_GREATER("2-step partial revolve produced triangles", TwoStepMesh->GetMeshRef().TriangleCount(), 0);
		UTEST_GREATER("A 3-step partial revolve has more triangles (2 steps were not clamped)",
			ThreeStepMesh->GetMeshRef().TriangleCount(), TwoStepMesh->GetMeshRef().TriangleCount());
	}

	// A path with every point within welding distance of the axis welds away entirely: the revolve of it is an empty mesh with no attribute set
	{
		FRevolvePlanarPathGenerator WeldedRevolve;
		WeldedRevolve.PathVertices = { FVector2d(0.05, 0), FVector2d(0.05, 10), FVector2d(0.05, 20) };
		WeldedRevolve.Steps = 16;
		const FDynamicMesh3 WeldedMesh = WeldedRevolve.GenerateMesh();
		UTEST_EQUAL("A fully-welded revolve path is an empty mesh", WeldedMesh.TriangleCount(), 0);
		UTEST_FALSE("A fully-welded revolve path has no attribute set", WeldedMesh.HasAttributes());
	}

	// Revolving that same on-axis path through GeometryScript (with hard normals asking for the attribute set the empty result doesn't have) returns the empty mesh with a produced-no-geometry warning, no crash
	{
		const TArray<FVector2D> NearAxisPath = { FVector2D(0.05, 0), FVector2D(0.05, 10), FVector2D(0.05, 20) };
		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendRevolvePath(
			Mesh, FGeometryScriptPrimitiveOptions(), FTransform::Identity, NearAxisPath, HardNormalOptions, 16, false, Debug);
		UTEST_EQUAL("Fully-welded revolve path produced an empty mesh without crashing", Mesh->GetMeshRef().TriangleCount(), 0);
		UTEST_EQUAL("The empty revolve was reported", Debug->Messages.Num(), 1);
		UTEST_TRUE("The empty-revolve report is a warning",
			Debug->Messages[0].MessageType == EGeometryScriptDebugMessageType::WarningMessage);
	}

	// Sanity: a 2-step spiral is valid (a spiral sweep never closes, so there is no clamp on it)
	{
		const TArray<FVector2D> SquareProfile = { FVector2D(0, 0), FVector2D(5, 0), FVector2D(5, 5), FVector2D(0, 5) };
		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSpiralRevolvePolygon(
			Mesh, FGeometryScriptPrimitiveOptions(), FTransform::Identity, SquareProfile, HardNormalOptions, 20.0f, 2, 15.0f, Debug);
		UTEST_GREATER("Degenerate-step spiral revolve produced triangles", Mesh->GetMeshRef().TriangleCount(), 0);
	}

	// A well-formed torus with hard normals splits the normal overlay at hard edges
	{
		FGeometryScriptRevolveOptions SharpOptions;
		SharpOptions.bHardNormals = true;
		SharpOptions.HardNormalAngle = 10.0f;
		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendTorus(
			Mesh, FGeometryScriptPrimitiveOptions(), FTransform::Identity, SharpOptions,
			50.0f, 10.0f, 4, 4, EGeometryScriptPrimitiveOriginMode::Center, Debug);
		UTEST_TRUE("Torus is closed", Mesh->GetMeshRef().IsClosed());
		UTEST_GREATER("Hard normals split the overlay beyond one normal per vertex",
			Mesh->GetMeshRef().Attributes()->PrimaryNormals()->ElementCount(),
			Mesh->GetMeshRef().VertexCount());
	}

	UTEST_EQUAL("Only the expected empty-revolve warning was reported", Debug->Messages.Num(), 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
