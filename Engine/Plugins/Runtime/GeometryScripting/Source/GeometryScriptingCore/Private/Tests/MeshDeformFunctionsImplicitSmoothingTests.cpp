// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshDeformFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshQueryFunctions.h"
#include "GeometryScript/MeshSelectionFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::ImplicitSmoothingLocals
{

using namespace UE::Geometry;

// Sharp-cornered box: any valid smoothing shrinks its surface area
static UDynamicMesh* MakeBoxMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(
		Mesh, PrimitiveOptions, FTransform::Identity, 100.0f, 100.0f, 100.0f, 4, 4, 4,
		EGeometryScriptPrimitiveOriginMode::Center);
	return Mesh;
}

static float GetSurfaceArea(UDynamicMesh* Mesh)
{
	float SurfaceArea = 0.0f;
	float Volume = 0.0f;
	UGeometryScriptLibrary_MeshQueryFunctions::GetMeshVolumeArea(Mesh, SurfaceArea, Volume);
	return SurfaceArea;
}

static float GetVolume(UDynamicMesh* Mesh)
{
	float SurfaceArea = 0.0f;
	float Volume = 0.0f;
	UGeometryScriptLibrary_MeshQueryFunctions::GetMeshVolumeArea(Mesh, SurfaceArea, Volume);
	return Volume;
}

static bool AllPositionsFinite(const UDynamicMesh* Mesh)
{
	for (const int32 VertexID : Mesh->GetMeshRef().VertexIndicesItr())
	{
		const FVector3d Position = Mesh->GetMeshRef().GetVertex(VertexID);
		if (!FMath::IsFinite(Position.X) || !FMath::IsFinite(Position.Y) || !FMath::IsFinite(Position.Z))
		{
			return false;
		}
	}
	return true;
}

} // namespace UE::GeometryScriptTests::ImplicitSmoothingLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptImplicitSmoothingTest,
	"GeometryScript.Deformations.ImplicitSmoothing.Smooth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptImplicitSmoothingTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::ImplicitSmoothingLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	const FGeometryScriptMeshSelection EmptySelection;

	// Every weight scheme solves and shrinks the sharp box's surface area.
	for (const EGeometryScriptImplicitSmoothingScheme WeightScheme : {
		EGeometryScriptImplicitSmoothingScheme::ClampedCotangent,
		EGeometryScriptImplicitSmoothingScheme::Cotangent,
		EGeometryScriptImplicitSmoothingScheme::MeanValue,
		EGeometryScriptImplicitSmoothingScheme::Uniform })
	{
		UDynamicMesh* const Mesh = MakeBoxMesh();
		const int32 VertexCountBefore = Mesh->GetMeshRef().VertexCount();
		const float AreaBefore = GetSurfaceArea(Mesh);

		FGeometryScriptImplicitMeshSmoothingOptions Options;
		Options.WeightScheme = WeightScheme;
		Options.Smoothness = 0.8;
		Options.NumIterations = 2;
		// Empty selection with the default FullMeshSelection behavior smooths the whole mesh
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, EmptySelection, Options, Debug);

		UTEST_EQUAL("Smoothing did not change the vertex count", Mesh->GetMeshRef().VertexCount(), VertexCountBefore);
		UTEST_TRUE("Smoothing produced finite positions", AllPositionsFinite(Mesh));
		UTEST_TRUE("Smoothing shrank the sharp box's surface area", GetSurfaceArea(Mesh) < AreaBefore * 0.999f);
	}

	// Selection-scoped smoothing leaves unselected vertices untouched and moves selected ones.
	{
		UDynamicMesh* const Mesh = MakeBoxMesh();
		FGeometryScriptMeshSelection TopSelection;
		UGeometryScriptLibrary_MeshSelectionFunctions::SelectMeshElementsInSphere(
			Mesh, TopSelection, FVector(0, 0, 50), 35.0, EGeometryScriptMeshSelectionType::Vertices, false, 1);

		TMap<int32, FVector3d> PositionsBefore;
		for (const int32 VertexID : Mesh->GetMeshRef().VertexIndicesItr())
		{
			PositionsBefore.Add(VertexID, Mesh->GetMeshRef().GetVertex(VertexID));
		}

		FGeometryScriptImplicitMeshSmoothingOptions Options;
		Options.Smoothness = 0.8;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, TopSelection, Options, Debug);

		TArray<int32> SelectedVertexIDs;
		EGeometryScriptMeshSelectionType SelectionType = EGeometryScriptMeshSelectionType::Vertices;
		UGeometryScriptLibrary_MeshSelectionFunctions::ConvertMeshSelectionToIndexArray(
			Mesh, TopSelection, SelectedVertexIDs, SelectionType);
		const TSet<int32> SelectedVertexSet(SelectedVertexIDs);

		bool bAnySelectedVertexMoved = false;
		for (const int32 VertexID : Mesh->GetMeshRef().VertexIndicesItr())
		{
			const FVector3d Position = Mesh->GetMeshRef().GetVertex(VertexID);
			if (SelectedVertexSet.Contains(VertexID))
			{
				bAnySelectedVertexMoved = bAnySelectedVertexMoved || !Position.Equals(PositionsBefore[VertexID], UE_KINDA_SMALL_NUMBER);
			}
			else
			{
				UTEST_TRUE("Scoped smoothing left an unselected vertex untouched", Position.Equals(PositionsBefore[VertexID], UE_KINDA_SMALL_NUMBER));
			}
		}
		UTEST_TRUE("Scoped smoothing moved the selected region", bAnySelectedVertexMoved);
	}

	// Volume correction counteracts smoothing shrinkage: with the same smoothing settings,
	// a corrected smooth retains more volume than an uncorrected one, and more correction
	// retains more volume.
	{
		UDynamicMesh* const UncorrectedMesh = MakeBoxMesh();
		const float VolumeBefore = GetVolume(UncorrectedMesh);
		FGeometryScriptImplicitMeshSmoothingOptions Options;
		Options.Smoothness = 0.8;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(UncorrectedMesh, EmptySelection, Options, Debug);
		const float UncorrectedVolume = GetVolume(UncorrectedMesh);
		UTEST_TRUE("Uncorrected smoothing shrank the box", UncorrectedVolume < VolumeBefore);

		UDynamicMesh* const CorrectedMesh = MakeBoxMesh();
		Options.VolumeCorrection = 2.0;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(CorrectedMesh, EmptySelection, Options, Debug);
		const float CorrectedVolume = GetVolume(CorrectedMesh);
		UTEST_TRUE("Volume correction produced finite positions", AllPositionsFinite(CorrectedMesh));
		UTEST_TRUE("Volume correction retained more volume", CorrectedVolume > UncorrectedVolume);

		UDynamicMesh* const MoreCorrectedMesh = MakeBoxMesh();
		Options.VolumeCorrection = 5.0;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(MoreCorrectedMesh, EmptySelection, Options, Debug);
		UTEST_TRUE("More correction retains more volume", GetVolume(MoreCorrectedMesh) > CorrectedVolume);

		// Multiple iterations distribute the same total correction: the result should be in
		// the same volume ballpark as a single corrected iteration, not inflated per iteration
		UDynamicMesh* const IteratedMesh = MakeBoxMesh();
		Options.VolumeCorrection = 2.0;
		Options.NumIterations = 3;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(IteratedMesh, EmptySelection, Options, Debug);
		UTEST_TRUE("Iterated corrected smoothing produced finite positions", AllPositionsFinite(IteratedMesh));
		UTEST_TRUE("Iterations do not multiply the correction",	GetVolume(IteratedMesh) < 2.0f * CorrectedVolume);
	}

	// No-op cases: zero smoothness, zero iterations, and an empty selection with the
	// EmptySelection behavior all leave the mesh unchanged.
	{
		UDynamicMesh* const Mesh = MakeBoxMesh();
		const float AreaBefore = GetSurfaceArea(Mesh);

		FGeometryScriptImplicitMeshSmoothingOptions ZeroSmoothnessOptions;
		ZeroSmoothnessOptions.Smoothness = 0.0;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, EmptySelection, ZeroSmoothnessOptions, Debug);

		FGeometryScriptImplicitMeshSmoothingOptions ZeroIterationsOptions;
		ZeroIterationsOptions.NumIterations = 0;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, EmptySelection, ZeroIterationsOptions, Debug);

		FGeometryScriptImplicitMeshSmoothingOptions NoopEmptyOptions;
		NoopEmptyOptions.EmptyBehavior = EGeometryScriptEmptySelectionBehavior::EmptySelection;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, EmptySelection, NoopEmptyOptions, Debug);

		UTEST_EQUAL("No-op cases left the surface area unchanged", GetSurfaceArea(Mesh), AreaBefore);
	}

	// Non-compact mesh regression: a mesh with vertex ID gaps must smooth without crashing
	// or scrambling positions (the solvers index their results by vertex ID).
	{
		UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
		FGeometryScriptPrimitiveOptions PrimitiveOptions;
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
			Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 16, 16,
			EGeometryScriptPrimitiveOriginMode::Center);
		Mesh->EditMesh([](FDynamicMesh3& EditMesh)
		{
			// Deleting the polar cap removes vertices, leaving ID gaps
			TArray<int32> TrianglesToDelete;
			for (const int32 TriangleID : EditMesh.TriangleIndicesItr())
			{
				if (EditMesh.GetTriCentroid(TriangleID).Z > 35.0)
				{
					TrianglesToDelete.Add(TriangleID);
				}
			}
			for (const int32 TriangleID : TrianglesToDelete)
			{
				EditMesh.RemoveTriangle(TriangleID);
			}
		});
		UTEST_FALSE("The holed sphere has non-compact vertex IDs", Mesh->GetMeshRef().IsCompactV());

		const float AreaBefore = GetSurfaceArea(Mesh);
		FGeometryScriptImplicitMeshSmoothingOptions Options;
		Options.Smoothness = 0.8;
		Options.NumIterations = 2;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, EmptySelection, Options, Debug);

		UTEST_TRUE("Non-compact smoothing produced finite positions", AllPositionsFinite(Mesh));
		UTEST_TRUE("Non-compact smoothing changed the surface area sanely",
			GetSurfaceArea(Mesh) > 0.0f && GetSurfaceArea(Mesh) < AreaBefore);

		// The volume-corrected path uses the constrained solver - same requirement
		Options.VolumeCorrection = 2.0;
		UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(Mesh, EmptySelection, Options, Debug);
		UTEST_TRUE("Non-compact volume-corrected smoothing produced finite positions", AllPositionsFinite(Mesh));
	}

	UTEST_EQUAL("No errors were reported on the success paths", Debug->Messages.Num(), 0);

	// Null mesh is the one rejected input
	AddExpectedError(TEXT("ApplyImplicitSmoothingToMesh: TargetMesh is Null"), EAutomationExpectedErrorFlags::Contains, 1);
	UGeometryScriptLibrary_MeshDeformFunctions::ApplyImplicitSmoothingToMesh(
		nullptr, EmptySelection, FGeometryScriptImplicitMeshSmoothingOptions(), Debug);
	UTEST_EQUAL("The null mesh appended one error", Debug->Messages.Num(), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
