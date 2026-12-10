// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshQueryFunctions.h"
#include "GeometryScript/MeshRepairFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::MeshInspectionLocals
{

using namespace UE::Geometry;

// Minimally-tessellated 100^3 box: 8 vertices, 18 edges, 12 triangles, closed,
// per-face UVs/normals (12 cube edges are UV seams, normal seams, and group boundaries)
static UDynamicMesh* MakeBox(EGeometryScriptPrimitivePolygroupMode PolygroupMode = EGeometryScriptPrimitivePolygroupMode::PerFace)
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	PrimitiveOptions.PolygroupMode = PolygroupMode;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(
		Mesh, PrimitiveOptions, FTransform::Identity, 100, 100, 100, 0, 0, 0,
		EGeometryScriptPrimitiveOriginMode::Center);
	return Mesh;
}

// Lat-long sphere (radius 50, centered at the origin) with the polar cap deleted, leaving a single open boundary loop
static UDynamicMesh* MakeSphereWithPolarHole()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
		Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 16, 16,
		EGeometryScriptPrimitiveOriginMode::Center);

	Mesh->EditMesh([](FDynamicMesh3& EditMesh)
	{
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

	return Mesh;
}

// Two triangles sharing only one vertex: a mesh bowtie, and (via the shared UV element) a UV bowtie
static UDynamicMesh* MakeBowtieMesh(int32& OutBowtieVertexID)
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	int32 BowtieVertexID = -1;
	Mesh->EditMesh([&BowtieVertexID](FDynamicMesh3& EditMesh)
	{
		const int32 SharedVertex = EditMesh.AppendVertex(FVector3d(0, 0, 0));
		const int32 VertexA1 = EditMesh.AppendVertex(FVector3d(10, 0, 0));
		const int32 VertexA2 = EditMesh.AppendVertex(FVector3d(0, 10, 0));
		const int32 VertexB1 = EditMesh.AppendVertex(FVector3d(-10, 0, 0));
		const int32 VertexB2 = EditMesh.AppendVertex(FVector3d(0, -10, 0));
		const int32 TriangleA = EditMesh.AppendTriangle(FIndex3i(SharedVertex, VertexA1, VertexA2), 0);
		const int32 TriangleB = EditMesh.AppendTriangle(FIndex3i(SharedVertex, VertexB1, VertexB2), 0);

		FDynamicMeshUVOverlay* const UVOverlay = EditMesh.Attributes()->PrimaryUV();
		const int32 SharedElement = UVOverlay->AppendElement(FVector2f(0, 0));
		const int32 ElementA1 = UVOverlay->AppendElement(FVector2f(1, 0));
		const int32 ElementA2 = UVOverlay->AppendElement(FVector2f(0, 1));
		const int32 ElementB1 = UVOverlay->AppendElement(FVector2f(-1, 0));
		const int32 ElementB2 = UVOverlay->AppendElement(FVector2f(0, -1));
		UVOverlay->SetTriangle(TriangleA, FIndex3i(SharedElement, ElementA1, ElementA2));
		UVOverlay->SetTriangle(TriangleB, FIndex3i(SharedElement, ElementB1, ElementB2));

		BowtieVertexID = SharedVertex;
	});
	OutBowtieVertexID = BowtieVertexID;
	return Mesh;
}

// Box plus a sliver triangle (area below default MinTriangleArea, long edges) and a triangle pair
// sharing an edge shorter than default MinEdgeLength (large areas)
static UDynamicMesh* MakeDegenerateFixture(TArray<int32>& OutExpectedDegenerateTriangles)
{
	UDynamicMesh* const Mesh = MakeBox();
	TArray<int32> ExpectedTriangles;
	Mesh->EditMesh([&ExpectedTriangles](FDynamicMesh3& EditMesh)
	{
		// sliver: area 5e-5 < 0.001, edge lengths ~5-10
		const int32 SliverV0 = EditMesh.AppendVertex(FVector3d(0, 0, 200));
		const int32 SliverV1 = EditMesh.AppendVertex(FVector3d(10, 0, 200));
		const int32 SliverV2 = EditMesh.AppendVertex(FVector3d(5, 0.00001, 200));
		ExpectedTriangles.Add(EditMesh.AppendTriangle(FIndex3i(SliverV0, SliverV1, SliverV2), 0));

		// shared edge of length 5e-5 < 0.0001; both triangle areas 2.5e-3 > 0.001
		const int32 ShortV0 = EditMesh.AppendVertex(FVector3d(0, 0, 300));
		const int32 ShortV1 = EditMesh.AppendVertex(FVector3d(0.00005, 0, 300));
		const int32 FarV0 = EditMesh.AppendVertex(FVector3d(0, 100, 300));
		const int32 FarV1 = EditMesh.AppendVertex(FVector3d(0, -100, 300));
		ExpectedTriangles.Add(EditMesh.AppendTriangle(FIndex3i(ShortV0, ShortV1, FarV0), 0));
		ExpectedTriangles.Add(EditMesh.AppendTriangle(FIndex3i(ShortV1, ShortV0, FarV1), 0));
	});
	ExpectedTriangles.Sort();
	OutExpectedDegenerateTriangles = MoveTemp(ExpectedTriangles);
	return Mesh;
}

} // namespace UE::GeometryScriptTests::MeshInspectionLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptInspectionBoundaryAndBowtiesTest,
	"GeometryScript.MeshQueries.Inspection.BoundaryAndBowties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptInspectionBoundaryAndBowtiesTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::MeshInspectionLocals;

	UDynamicMesh* const HoleSphere = MakeSphereWithPolarHole();
	FGeometryScriptIndexList BoundaryEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBoundaryEdgeIDs(HoleSphere, BoundaryEdges);
	const int32 NumOpenBorderEdges = UGeometryScriptLibrary_MeshQueryFunctions::GetNumOpenBorderEdges(HoleSphere);
	UTEST_GREATER("Hole sphere has boundary edges", BoundaryEdges.List->Num(), 0);
	UTEST_EQUAL("Boundary edge list matches GetNumOpenBorderEdges", BoundaryEdges.List->Num(), NumOpenBorderEdges);

	int32 BowtieVertexID = -1;
	UDynamicMesh* const BowtieMesh = MakeBowtieMesh(BowtieVertexID);
	FGeometryScriptIndexList BowtieVertices;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBowtieVertexIDs(BowtieMesh, BowtieVertices);
	UTEST_EQUAL("Bowtie fixture has exactly one bowtie vertex", BowtieVertices.List->Num(), 1);
	UTEST_EQUAL("Bowtie vertex ID is the shared vertex", (*BowtieVertices.List)[0], BowtieVertexID);

	UDynamicMesh* const Box = MakeBox();
	FGeometryScriptIndexList BoxBoundaryEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBoundaryEdgeIDs(Box, BoxBoundaryEdges);
	UTEST_EQUAL("Closed box has no boundary edges", BoxBoundaryEdges.List->Num(), 0);
	FGeometryScriptIndexList BoxBowtieVertices;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBowtieVertexIDs(Box, BoxBowtieVertices);
	UTEST_EQUAL("Closed box has no bowtie vertices", BoxBowtieVertices.List->Num(), 0);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptInspectionDegenerateTrianglesTest,
	"GeometryScript.MeshQueries.Inspection.DegenerateTriangles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptInspectionDegenerateTrianglesTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::MeshInspectionLocals;

	TArray<int32> ExpectedTriangles;
	UDynamicMesh* const Mesh = MakeDegenerateFixture(ExpectedTriangles);

	FGeometryScriptIndexList DegenerateTriangles;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllDegenerateTriangleIDs(Mesh, DegenerateTriangles);
	UTEST_EQUAL("Default tolerances find exactly the expected triangles", DegenerateTriangles.List->Num(), ExpectedTriangles.Num());
	for (int32 ResultIndex = 0; ResultIndex < ExpectedTriangles.Num(); ++ResultIndex)
	{
		UTEST_EQUAL("Degenerate triangle IDs are sorted and match the fixture", (*DegenerateTriangles.List)[ResultIndex], ExpectedTriangles[ResultIndex]);
	}

	FGeometryScriptIndexList NoTriangles;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllDegenerateTriangleIDs(Mesh, NoTriangles, 0.0, 0.0);
	UTEST_EQUAL("Zero tolerances find no degenerate triangles", NoTriangles.List->Num(), 0);

	// repair (DeleteOnly) shares the collector, so it deletes exactly the listed triangles
	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	const int32 TriangleCountBefore = Mesh->GetMeshRef().TriangleCount();
	FGeometryScriptDegenerateTriangleOptions RepairOptions;
	RepairOptions.Mode = EGeometryScriptRepairMeshMode::DeleteOnly;
	RepairOptions.bCompactOnCompletion = false;
	UGeometryScriptLibrary_MeshRepairFunctions::RepairMeshDegenerateGeometry(Mesh, RepairOptions, Debug);
	UTEST_EQUAL("Repair deleted exactly the listed triangles", Mesh->GetMeshRef().TriangleCount(), TriangleCountBefore - ExpectedTriangles.Num());
	UTEST_EQUAL("Repair reported no errors", Debug->Messages.Num(), 0);
	FGeometryScriptIndexList AfterRepair;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllDegenerateTriangleIDs(Mesh, AfterRepair);
	UTEST_EQUAL("No degenerate triangles remain after repair", AfterRepair.List->Num(), 0);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptInspectionUVQueriesTest,
	"GeometryScript.MeshQueries.Inspection.UVQueries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptInspectionUVQueriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::MeshInspectionLocals;

	// per-face box UVs: the 12 cube edges are seams, the 6 face diagonals are not
	UDynamicMesh* const Box = MakeBox();
	bool bHaveValidUVs = false;
	FGeometryScriptIndexList UVSeamEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVSeamEdges(Box, 0, bHaveValidUVs, UVSeamEdges);
	UTEST_TRUE("Box UV channel 0 is valid", bHaveValidUVs);
	UTEST_EQUAL("Box has 12 UV seam edges", UVSeamEdges.List->Num(), 12);

	// unset one triangle's UVs
	Box->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.Attributes()->PrimaryUV()->UnsetTriangle(0);
	});
	bool bIsValidUVChannel = false;
	FGeometryScriptIndexList UnsetTriangles;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUnsetUVTriangleIDs(Box, 0, UnsetTriangles, bIsValidUVChannel);
	UTEST_TRUE("Unset-UV query reports a valid UV channel", bIsValidUVChannel);
	UTEST_EQUAL("Exactly one triangle has unset UVs", UnsetTriangles.List->Num(), 1);
	UTEST_EQUAL("The unset triangle is the one that was unset", (*UnsetTriangles.List)[0], 0);

	int32 BowtieVertexID = -1;
	UDynamicMesh* const BowtieMesh = MakeBowtieMesh(BowtieVertexID);
	FGeometryScriptIndexList UVBowtieVertices;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVBowtieVertexIDs(BowtieMesh, 0, UVBowtieVertices, bIsValidUVChannel);
	UTEST_TRUE("UV bowtie query reports a valid UV channel", bIsValidUVChannel);
	UTEST_EQUAL("Bowtie fixture has exactly one UV bowtie vertex", UVBowtieVertices.List->Num(), 1);
	UTEST_EQUAL("UV bowtie vertex ID is the shared vertex", (*UVBowtieVertices.List)[0], BowtieVertexID);

	// invalid UV channel: bIsValidUVChannel false, empty results
	FGeometryScriptIndexList InvalidChannelVertices;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVBowtieVertexIDs(BowtieMesh, 5, InvalidChannelVertices, bIsValidUVChannel);
	UTEST_FALSE("UV bowtie query on invalid channel reports invalid", bIsValidUVChannel);
	UTEST_EQUAL("UV bowtie query on invalid channel is empty", InvalidChannelVertices.List->Num(), 0);
	FGeometryScriptIndexList InvalidChannelTriangles;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUnsetUVTriangleIDs(Box, 5, InvalidChannelTriangles, bIsValidUVChannel);
	UTEST_FALSE("Unset-UV query on invalid channel reports invalid", bIsValidUVChannel);
	UTEST_EQUAL("Unset-UV query on invalid channel is empty", InvalidChannelTriangles.List->Num(), 0);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptInspectionSeamAndGroupEdgesTest,
	"GeometryScript.MeshQueries.Inspection.SeamAndGroupEdges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptInspectionSeamAndGroupEdgesTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::MeshInspectionLocals;

	// per-face box normals: the 12 cube edges are hard (seam) edges
	UDynamicMesh* const Box = MakeBox();
	bool bHasNormals = false;
	FGeometryScriptIndexList NormalSeamEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllNormalSeamEdgeIDs(Box, NormalSeamEdges, bHasNormals);
	UTEST_TRUE("Box has a normals layer", bHasNormals);
	UTEST_EQUAL("Box has 12 normal seam edges", NormalSeamEdges.List->Num(), 12);

	// open box (one triangle removed): its 2 cube edges and 1 face diagonal become boundary edges,
	// which are always seams. UV and normal seam queries agree on the convention.
	UDynamicMesh* const OpenBox = MakeBox();
	OpenBox->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.RemoveTriangle(0);
	});
	FGeometryScriptIndexList OpenBoxBoundaryEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBoundaryEdgeIDs(OpenBox, OpenBoxBoundaryEdges);
	UTEST_EQUAL("Open box has 3 boundary edges", OpenBoxBoundaryEdges.List->Num(), 3);

	FGeometryScriptIndexList OpenBoxNormalSeams;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllNormalSeamEdgeIDs(OpenBox, OpenBoxNormalSeams, bHasNormals);
	UTEST_EQUAL("Open box normal seams include boundary edges (10 interior cube edges + 3 boundary)", OpenBoxNormalSeams.List->Num(), 13);

	bool bHaveValidUVs = false;
	FGeometryScriptIndexList OpenBoxUVSeams;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVSeamEdges(OpenBox, 0, bHaveValidUVs, OpenBoxUVSeams);
	UTEST_EQUAL("UV and normal seam queries use the same boundary convention", OpenBoxUVSeams.List->Num(), OpenBoxNormalSeams.List->Num());

	// strip the normals layer; the query reports no normals and returns nothing
	Box->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.Attributes()->SetNumNormalLayers(0);
	});
	FGeometryScriptIndexList NoNormalsEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllNormalSeamEdgeIDs(Box, NoNormalsEdges, bHasNormals);
	UTEST_FALSE("Normals-free mesh reports no normals", bHasNormals);
	UTEST_EQUAL("Normals-free mesh has no normal seam edges", NoNormalsEdges.List->Num(), 0);

	// per-face polygroups: the 12 cube edges are group boundaries
	UDynamicMesh* const GroupBox = MakeBox();
	FGeometryScriptIndexList GroupBoundaryEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllPolygroupBoundaryEdgeIDs(GroupBox, GroupBoundaryEdges);
	UTEST_EQUAL("Per-face box has 12 PolyGroup boundary edges", GroupBoundaryEdges.List->Num(), 12);

	UDynamicMesh* const SingleGroupBox = MakeBox(EGeometryScriptPrimitivePolygroupMode::SingleGroup);
	FGeometryScriptIndexList SingleGroupEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllPolygroupBoundaryEdgeIDs(SingleGroupBox, SingleGroupEdges);
	UTEST_EQUAL("Single-group box has no PolyGroup boundary edges", SingleGroupEdges.List->Num(), 0);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptInspectionSummaryTest,
	"GeometryScript.MeshQueries.Inspection.Summary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptInspectionSummaryTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::MeshInspectionLocals;

	// degenerate fixture: closed box plus open degenerate triangles, so boundary edges,
	// degenerate triangles, and unset-UV triangles are all non-trivial
	TArray<int32> ExpectedDegenerateTriangles;
	UDynamicMesh* const Mesh = MakeDegenerateFixture(ExpectedDegenerateTriangles);

	FGeometryScriptMeshInspectionSummary Summary;
	UGeometryScriptLibrary_MeshQueryFunctions::GetMeshInspectionSummary(Mesh, Summary);

	UTEST_EQUAL("Summary vertex count", Summary.VertexCount, Mesh->GetMeshRef().VertexCount());
	UTEST_EQUAL("Summary triangle count", Summary.TriangleCount, Mesh->GetMeshRef().TriangleCount());
	UTEST_EQUAL("Summary edge count", Summary.EdgeCount, Mesh->GetMeshRef().EdgeCount());
	UTEST_FALSE("Fixture is not closed", Summary.bIsClosed);
	UTEST_EQUAL("Summary has one UV channel entry", Summary.UVChannels.Num(), 1);
	UTEST_TRUE("Summary reports normals", Summary.bHasNormals);
	UTEST_FALSE("Summary reports no tangents", Summary.bHasTangents);
	UTEST_EQUAL("Summary tangent seam count is zero without tangents", Summary.TangentSeamEdgeCount, 0);

	FGeometryScriptIndexList BoundaryEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBoundaryEdgeIDs(Mesh, BoundaryEdges);
	UTEST_GREATER("Fixture has boundary edges", BoundaryEdges.List->Num(), 0);
	UTEST_EQUAL("Summary boundary edge count matches list", Summary.BoundaryEdgeCount, BoundaryEdges.List->Num());

	FGeometryScriptIndexList BowtieVertices;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBowtieVertexIDs(Mesh, BowtieVertices);
	UTEST_EQUAL("Summary bowtie vertex count matches list", Summary.BowtieVertexCount, BowtieVertices.List->Num());

	FGeometryScriptIndexList DegenerateTriangles;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllDegenerateTriangleIDs(Mesh, DegenerateTriangles);
	UTEST_EQUAL("Summary degenerate triangle count matches list", Summary.DegenerateTriangleCount, DegenerateTriangles.List->Num());
	UTEST_EQUAL("Summary degenerate triangle count matches fixture", Summary.DegenerateTriangleCount, ExpectedDegenerateTriangles.Num());

	FGeometryScriptIndexList GroupBoundaryEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllPolygroupBoundaryEdgeIDs(Mesh, GroupBoundaryEdges);
	UTEST_EQUAL("Summary PolyGroup boundary edge count matches list", Summary.PolygroupBoundaryEdgeCount, GroupBoundaryEdges.List->Num());

	bool bHaveValidUVs = false;
	FGeometryScriptIndexList UVSeamEdges;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVSeamEdges(Mesh, 0, bHaveValidUVs, UVSeamEdges);
	UTEST_EQUAL("Summary UV seam edge count matches GetAllUVSeamEdges", Summary.UVChannels[0].UVSeamEdgeCount, UVSeamEdges.List->Num());

	bool bIsValidUVChannel = false;
	FGeometryScriptIndexList UVBowtieVertices;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVBowtieVertexIDs(Mesh, 0, UVBowtieVertices, bIsValidUVChannel);
	UTEST_EQUAL("Summary UV bowtie vertex count matches list", Summary.UVChannels[0].UVBowtieVertexCount, UVBowtieVertices.List->Num());

	FGeometryScriptIndexList UnsetUVTriangles;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUnsetUVTriangleIDs(Mesh, 0, UnsetUVTriangles, bIsValidUVChannel);
	UTEST_GREATER("Fixture has unset-UV triangles", UnsetUVTriangles.List->Num(), 0);
	UTEST_EQUAL("Summary unset-UV triangle count matches list", Summary.UVChannels[0].UnsetUVTriangleCount, UnsetUVTriangles.List->Num());

	FGeometryScriptIndexList NormalSeamEdges;
	bool bHasNormals = false;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllNormalSeamEdgeIDs(Mesh, NormalSeamEdges, bHasNormals);
	UTEST_EQUAL("Summary normal seam edge count matches list", Summary.NormalSeamEdgeCount, NormalSeamEdges.List->Num());
	UTEST_GREATER("Boundary-inclusive normal seam count covers the boundary edges", Summary.NormalSeamEdgeCount, Summary.BoundaryEdgeCount - 1);

	// second (empty) UV channel: its entry reports every triangle unset, plus the boundary edges as seams
	Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.Attributes()->SetNumUVLayers(2);
	});
	FGeometryScriptMeshInspectionSummary TwoChannelSummary;
	UGeometryScriptLibrary_MeshQueryFunctions::GetMeshInspectionSummary(Mesh, TwoChannelSummary);
	UTEST_EQUAL("Summary has two UV channel entries", TwoChannelSummary.UVChannels.Num(), 2);
	UTEST_EQUAL("Channel 0 counts unchanged by adding a channel", TwoChannelSummary.UVChannels[0].UVSeamEdgeCount, Summary.UVChannels[0].UVSeamEdgeCount);
	UTEST_EQUAL("Empty channel 1 has every triangle unset", TwoChannelSummary.UVChannels[1].UnsetUVTriangleCount, TwoChannelSummary.TriangleCount);
	UTEST_EQUAL("Empty channel 1 seams are exactly the boundary edges", TwoChannelSummary.UVChannels[1].UVSeamEdgeCount, TwoChannelSummary.BoundaryEdgeCount);

	// null mesh: every query returns empty/defaults without errors
	FGeometryScriptIndexList NullList;
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllDegenerateTriangleIDs(nullptr, NullList);
	UTEST_EQUAL("Null mesh: degenerate list empty", NullList.List->Num(), 0);
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBowtieVertexIDs(nullptr, NullList);
	UTEST_EQUAL("Null mesh: bowtie list empty", NullList.List->Num(), 0);
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUVBowtieVertexIDs(nullptr, 0, NullList, bIsValidUVChannel);
	UTEST_FALSE("Null mesh: UV bowtie channel invalid", bIsValidUVChannel);
	UTEST_EQUAL("Null mesh: UV bowtie list empty", NullList.List->Num(), 0);
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllBoundaryEdgeIDs(nullptr, NullList);
	UTEST_EQUAL("Null mesh: boundary list empty", NullList.List->Num(), 0);
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllNormalSeamEdgeIDs(nullptr, NullList, bHasNormals);
	UTEST_FALSE("Null mesh: no normals", bHasNormals);
	UTEST_EQUAL("Null mesh: normal seam list empty", NullList.List->Num(), 0);
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllPolygroupBoundaryEdgeIDs(nullptr, NullList);
	UTEST_EQUAL("Null mesh: PolyGroup boundary list empty", NullList.List->Num(), 0);
	UGeometryScriptLibrary_MeshQueryFunctions::GetAllUnsetUVTriangleIDs(nullptr, 0, NullList, bIsValidUVChannel);
	UTEST_FALSE("Null mesh: unset-UV channel invalid", bIsValidUVChannel);
	UTEST_EQUAL("Null mesh: unset-UV list empty", NullList.List->Num(), 0);
	FGeometryScriptMeshInspectionSummary NullSummary;
	UGeometryScriptLibrary_MeshQueryFunctions::GetMeshInspectionSummary(nullptr, NullSummary);
	UTEST_EQUAL("Null mesh: summary vertex count is zero", NullSummary.VertexCount, 0);
	UTEST_EQUAL("Null mesh: summary has no UV channel entries", NullSummary.UVChannels.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
