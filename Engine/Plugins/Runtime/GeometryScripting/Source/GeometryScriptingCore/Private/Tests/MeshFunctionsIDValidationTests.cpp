// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshBooleanFunctions.h"
#include "GeometryScript/MeshDecompositionFunctions.h"
#include "GeometryScript/MeshGeodesicFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshSelectionFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

#include <limits>

// Tests for UE-402038: GeometryScript functions that take element IDs must validate them
// against the mesh instead of crashing on IDs that are not elements of it.

namespace UE::GeometryScriptTests::IDValidationLocals
{

using namespace UE::Geometry;

static UDynamicMesh* MakeSphereMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
		Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 16, 16,
		EGeometryScriptPrimitiveOriginMode::Center);
	return Mesh;
}

static FGeometryScriptIndexList MakeIndexList(const EGeometryScriptIndexType IndexType, const TArray<int32>& Indices)
{
	FGeometryScriptIndexList IndexList;
	IndexList.Reset(IndexType);
	*IndexList.List = Indices;
	return IndexList;
}

} // namespace UE::GeometryScriptTests::IDValidationLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptGetSubMeshIDValidationTest,
	"GeometryScript.Decomposition.GetSubMeshFromMesh.IDValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptGetSubMeshIDValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::IDValidationLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const Mesh = MakeSphereMesh();

	// Valid subset
	{
		UDynamicMesh* SubmeshOut = nullptr;
		UDynamicMesh* const Submesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshDecompositionFunctions::GetSubMeshFromMesh(
			Mesh, Submesh, MakeIndexList(EGeometryScriptIndexType::Triangle, { 0, 1, 2, 3 }), SubmeshOut, Debug);
		UTEST_NOT_NULL("Valid subset produced a submesh", SubmeshOut);
		UTEST_EQUAL("Valid subset has the requested triangles", SubmeshOut->GetMeshRef().TriangleCount(), 4);
	}

	// Duplicate IDs are deduplicated rather than corrupting attribute writes
	{
		UDynamicMesh* SubmeshOut = nullptr;
		UDynamicMesh* const Submesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshDecompositionFunctions::GetSubMeshFromMesh(
			Mesh, Submesh, MakeIndexList(EGeometryScriptIndexType::Triangle, { 0, 1, 1, 2, 0, 2 }), SubmeshOut, Debug);
		UTEST_NOT_NULL("Duplicated list produced a submesh", SubmeshOut);
		UTEST_EQUAL("Duplicates were deduplicated", SubmeshOut->GetMeshRef().TriangleCount(), 3);
	}

	UTEST_EQUAL("No errors were reported on the success paths", Debug->Messages.Num(), 0);

	// An ID that is not a triangle of the mesh is rejected with an error, not a crash
	AddExpectedError(TEXT("GetSubMeshFromMesh: TriangleList contains an ID that is not a triangle"), EAutomationExpectedErrorFlags::Contains, 2);
	for (const int32 InvalidTriangleID : { 999999, -1 })
	{
		UDynamicMesh* SubmeshOut = nullptr;
		UDynamicMesh* const Submesh = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshDecompositionFunctions::GetSubMeshFromMesh(
			Mesh, Submesh, MakeIndexList(EGeometryScriptIndexType::Triangle, { 0, InvalidTriangleID }), SubmeshOut, Debug);
		UTEST_NULL("Invalid triangle ID produced no submesh", SubmeshOut);
	}
	UTEST_EQUAL("Each invalid call appended exactly one error", Debug->Messages.Num(), 2);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptSelectionEdgeIDValidationTest,
	"GeometryScript.Selection.ConvertIndexToSelection.EdgeIDValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptSelectionEdgeIDValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::IDValidationLocals;

	UDynamicMesh* const Mesh = MakeSphereMesh();

	// Array version: non-edge IDs (out of range, negative) are skipped, valid ones selected
	{
		FGeometryScriptMeshSelection Selection;
		UGeometryScriptLibrary_MeshSelectionFunctions::ConvertIndexArrayToMeshSelection(
			Mesh, { 0, 1, 999999, -1 }, EGeometryScriptMeshSelectionType::Edges, Selection);

		EGeometryScriptMeshSelectionType SelectionType = EGeometryScriptMeshSelectionType::Edges;
		int32 NumSelected = 0;
		UGeometryScriptLibrary_MeshSelectionFunctions::GetMeshUniqueSelectionInfo(Mesh, Selection, SelectionType, NumSelected);
		UTEST_EQUAL("Only the valid edges were selected", NumSelected, 2);
	}

	// Set version: same skip behavior for non-edge IDs
	{
		FGeometryScriptMeshSelection Selection;
		UGeometryScriptLibrary_MeshSelectionFunctions::ConvertIndexSetToMeshSelection(
			Mesh, TSet<int32>({ 0, 1, 999999, -1 }), EGeometryScriptMeshSelectionType::Edges, Selection);

		EGeometryScriptMeshSelectionType SelectionType = EGeometryScriptMeshSelectionType::Edges;
		int32 NumSelected = 0;
		UGeometryScriptLibrary_MeshSelectionFunctions::GetMeshUniqueSelectionInfo(Mesh, Selection, SelectionType, NumSelected);
		UTEST_EQUAL("Only the valid edges were selected from the set", NumSelected, 2);
	}

	// List version converted to a different selection type reads the raw edge IDs too
	{
		FGeometryScriptMeshSelection Selection;
		UGeometryScriptLibrary_MeshSelectionFunctions::ConvertIndexListToMeshSelection(
			Mesh, MakeIndexList(EGeometryScriptIndexType::Edge, { 0, 999999 }),
			EGeometryScriptMeshSelectionType::Vertices, Selection);

		EGeometryScriptMeshSelectionType SelectionType = EGeometryScriptMeshSelectionType::Vertices;
		int32 NumSelected = 0;
		UGeometryScriptLibrary_MeshSelectionFunctions::GetMeshUniqueSelectionInfo(Mesh, Selection, SelectionType, NumSelected);
		UTEST_EQUAL("The valid edge converted to its two vertices", NumSelected, 2);
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptIsoCurvesInputValidationTest,
	"GeometryScript.Booleans.ApplyMeshIsoCurves.InputValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptIsoCurvesInputValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::IDValidationLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const Mesh = MakeSphereMesh();
	const int32 VertexCountBefore = Mesh->GetMeshRef().VertexCount();

	// A null per-vertex list is rejected before it is dereferenced
	AddExpectedError(TEXT("ApplyMeshIsoCurves: Per Vertex Values list is Null"), EAutomationExpectedErrorFlags::Contains, 1);
	UGeometryScriptLibrary_MeshBooleanFunctions::ApplyMeshIsoCurves(
		Mesh, FGeometryScriptMeshIsoCurveOptions(), FGeometryScriptScalarList(), 0.0f, Debug);

	// A wrong-length list is rejected before the cut reads past its end
	AddExpectedError(TEXT("ApplyMeshIsoCurves: Per Vertex Values list has wrong length"), EAutomationExpectedErrorFlags::Contains, 1);
	{
		FGeometryScriptScalarList ShortList;
		ShortList.Reset(3);
		ShortList.List->Init(0.0, 3);
		UGeometryScriptLibrary_MeshBooleanFunctions::ApplyMeshIsoCurves(
			Mesh, FGeometryScriptMeshIsoCurveOptions(), ShortList, 0.0f, Debug);
	}

	UTEST_EQUAL("Rejected calls did not modify the mesh", Mesh->GetMeshRef().VertexCount(), VertexCountBefore);
	UTEST_EQUAL("Each rejected call appended exactly one error", Debug->Messages.Num(), 2);

	// A correct-length list still cuts: iso contour of the Z coordinate between vertex rings
	{
		FGeometryScriptScalarList PerVertexZ;
		PerVertexZ.Reset(Mesh->GetMeshRef().MaxVertexID());
		for (int32 VertexID = 0; VertexID < Mesh->GetMeshRef().MaxVertexID(); ++VertexID)
		{
			PerVertexZ.List->Add(Mesh->GetMeshRef().IsVertex(VertexID) ? Mesh->GetMeshRef().GetVertex(VertexID).Z : 0.0);
		}
		UGeometryScriptLibrary_MeshBooleanFunctions::ApplyMeshIsoCurves(
			Mesh, FGeometryScriptMeshIsoCurveOptions(), PerVertexZ, 10.5f, Debug);
		UTEST_GREATER("The valid cut inserted iso-curve vertices", Mesh->GetMeshRef().VertexCount(), VertexCountBefore);
		UTEST_EQUAL("The valid cut reported no errors", Debug->Messages.Num(), 2);
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptSurfacePathInputValidationTest,
	"GeometryScript.Geodesics.CreateSurfacePath.InputValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptSurfacePathInputValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::IDValidationLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const Mesh = MakeSphereMesh();
	const FVector StartDirection(1, 0, 0);
	const FVector CenterBaryCoords(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0);
	FGeometryScriptPolyPath SurfacePath;
	bool bFoundErrors = false;

	// A valid short trace succeeds
	UGeometryScriptLibrary_MeshGeodesicFunctions::CreateSurfacePath(
		Mesh, StartDirection, 0, CenterBaryCoords, 25.0f, SurfacePath, bFoundErrors, Debug);
	UTEST_FALSE("A valid trace reported no errors", bFoundErrors);
	UTEST_TRUE("A valid trace produced path points", SurfacePath.Path.IsValid() && SurfacePath.Path->Num() > 0);
	UTEST_EQUAL("No messages on the valid trace", Debug->Messages.Num(), 0);

	// StartTriangleIDs that are not triangles of the mesh are rejected
	AddExpectedError(TEXT("CreateSurfacePath: StartTriangleID is not a triangle"), EAutomationExpectedErrorFlags::Contains, 2);
	for (const int32 InvalidTriangleID : { 999999, -1 })
	{
		UGeometryScriptLibrary_MeshGeodesicFunctions::CreateSurfacePath(
			Mesh, StartDirection, InvalidTriangleID, CenterBaryCoords, 25.0f, SurfacePath, bFoundErrors, Debug);
		UTEST_TRUE("An invalid StartTriangleID reported errors", bFoundErrors);
	}

	// Non-finite path lengths are rejected
	AddExpectedError(TEXT("CreateSurfacePath: PathLength must be a finite value"), EAutomationExpectedErrorFlags::Contains, 2);
	for (const float InvalidPathLength : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
	{
		UGeometryScriptLibrary_MeshGeodesicFunctions::CreateSurfacePath(
			Mesh, StartDirection, 0, CenterBaryCoords, InvalidPathLength, SurfacePath, bFoundErrors, Debug);
		UTEST_TRUE("A non-finite PathLength reported errors", bFoundErrors);
	}
	UTEST_EQUAL("Each rejected call appended exactly one error", Debug->Messages.Num(), 4);

	// A huge (but finite) path length on a closed mesh is clamped, completing with a warning
	// instead of growing the trace until memory runs out
	UGeometryScriptLibrary_MeshGeodesicFunctions::CreateSurfacePath(
		Mesh, StartDirection, 0, CenterBaryCoords, 1.0e9f, SurfacePath, bFoundErrors, Debug);
	UTEST_FALSE("A clamped trace still succeeds", bFoundErrors);
	UTEST_TRUE("The clamped trace produced path points", SurfacePath.Path.IsValid() && SurfacePath.Path->Num() > 0);
	UTEST_EQUAL("The clamp was reported", Debug->Messages.Num(), 5);
	UTEST_TRUE("The clamp message is a warning",
		Debug->Messages[4].MessageType == EGeometryScriptDebugMessageType::WarningMessage);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
