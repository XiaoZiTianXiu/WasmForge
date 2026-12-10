// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshNormalsFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshQueryFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

// Tests for the normal/tangent overlay bulk queries (UE-406543):
// GetMeshNormalElementValues, GetMeshPerCornerNormalElementIDs,
// GetMeshTangentElementValues, GetMeshPerCornerTangentElementIDs.
// Element values are indexed by overlay element ID; the value at a triangle
// corner is ElementValues[PerCornerElementIDs[TriangleID][Corner]].

namespace UE::GeometryScriptTests::NormalsOverlayLocals
{

using namespace UE::Geometry;

// 8 vertices, 12 triangles, per-face (split) normals: 4 normal elements per face = 24
static UDynamicMesh* MakeBoxMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	const FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(Mesh, PrimitiveOptions, FTransform::Identity);
	return Mesh;
}

// Box with one shared normal per vertex (no splits)
static UDynamicMesh* MakeSmoothBoxMesh()
{
	UDynamicMesh* const Mesh = MakeBoxMesh();
	FGeometryScriptVectorList VertexNormalList;
	bool bIsValidNormalSet = false;
	bool bHasVertexIDGaps = false;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerVertexNormals(
		Mesh, VertexNormalList, bIsValidNormalSet, bHasVertexIDGaps, true /*bAverageSplitVertexValues*/);
	UGeometryScriptLibrary_MeshNormalsFunctions::SetMeshPerVertexNormals(Mesh, VertexNormalList);
	return Mesh;
}

// Distinct element IDs referenced by the per-corner ID list (sentinels skipped)
static int32 CountUniqueElementIDs(const TArray<FIntVector>& ElementIDs)
{
	TSet<int32> UniqueIDs;
	for (const FIntVector& TriElements : ElementIDs)
	{
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			if (TriElements[Corner] >= 0)
			{
				UniqueIDs.Add(TriElements[Corner]);
			}
		}
	}
	return UniqueIDs.Num();
}

} // namespace UE::GeometryScriptTests::NormalsOverlayLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptNormalElementsFacetedBoxTest,
	"GeometryScript.Normals.OverlayQueries.FacetedBoxStructure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptNormalElementsFacetedBoxTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::NormalsOverlayLocals;

	UDynamicMesh* const Mesh = MakeBoxMesh();
	const int32 TriangleCount = Mesh->GetMeshRef().TriangleCount();
	const int32 VertexCount = Mesh->GetMeshRef().VertexCount();
	UTEST_EQUAL("Box has 12 triangles", TriangleCount, 12);
	UTEST_EQUAL("Box has 8 vertices", VertexCount, 8);

	FGeometryScriptVectorList ElementValues;
	bool bIsValidNormalSet = false;
	bool bHasElementIDGaps = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshNormalElementValues(
		Mesh, ElementValues, bIsValidNormalSet, bHasElementIDGaps);
	UTEST_TRUE("Normal set is valid", bIsValidNormalSet);
	UTEST_FALSE("Fresh box has no element ID gaps", bHasElementIDGaps);
	UTEST_EQUAL("Per-face box has 24 normal elements", ElementValues.List->Num(), 24);

	FGeometryScriptTriangleList ElementIDList;
	bool bIsValidNormalSetIDs = false;
	bool bHasTriangleIDGaps = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerNormalElementIDs(
		Mesh, ElementIDList, bIsValidNormalSetIDs, bHasTriangleIDGaps);
	UTEST_TRUE("Normal set is valid (IDs)", bIsValidNormalSetIDs);
	UTEST_FALSE("Compact box has no triangle ID gaps", bHasTriangleIDGaps);
	UTEST_EQUAL("ElementIDList has TriangleCount entries", ElementIDList.List->Num(), TriangleCount);

	// Split detection from IDs alone: more referenced elements than vertices
	UTEST_EQUAL("All 24 elements are referenced by corners", CountUniqueElementIDs(*ElementIDList.List), 24);
	UTEST_TRUE("Faceted box has split normals (more elements than vertices)", CountUniqueElementIDs(*ElementIDList.List) > VertexCount);

	// Per-corner decode (ElementValues[ElementID]) matches the per-triangle query
	for (int32 TriangleID = 0; TriangleID < TriangleCount; ++TriangleID)
	{
		FVector Normal1, Normal2, Normal3;
		bool bTriHasValidNormals = false;
		UGeometryScriptLibrary_MeshQueryFunctions::GetTriangleNormals(
			Mesh, TriangleID, Normal1, Normal2, Normal3, bTriHasValidNormals);
		UTEST_TRUE("Triangle has valid normals", bTriHasValidNormals);
		const FIntVector& TriElements = (*ElementIDList.List)[TriangleID];
		UTEST_TRUE("Corner 0 decode matches GetTriangleNormals", (*ElementValues.List)[TriElements.X].Equals(Normal1, 1.e-6));
		UTEST_TRUE("Corner 1 decode matches GetTriangleNormals", (*ElementValues.List)[TriElements.Y].Equals(Normal2, 1.e-6));
		UTEST_TRUE("Corner 2 decode matches GetTriangleNormals", (*ElementValues.List)[TriElements.Z].Equals(Normal3, 1.e-6));
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptNormalElementsSmoothTest,
	"GeometryScript.Normals.OverlayQueries.SmoothStructure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptNormalElementsSmoothTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::NormalsOverlayLocals;

	UDynamicMesh* const Mesh = MakeSmoothBoxMesh();
	const int32 VertexCount = Mesh->GetMeshRef().VertexCount();

	FGeometryScriptVectorList ElementValues;
	FGeometryScriptTriangleList ElementIDList;
	bool bIsValidNormalSet = false;
	bool bHasElementIDGaps = true;
	bool bHasTriangleIDGaps = false;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshNormalElementValues(
		Mesh, ElementValues, bIsValidNormalSet, bHasElementIDGaps);
	UTEST_TRUE("Normal set is valid", bIsValidNormalSet);
	UTEST_FALSE("Smooth box has no element ID gaps", bHasElementIDGaps);
	UTEST_EQUAL("Smooth box has exactly one normal element per vertex", ElementValues.List->Num(), VertexCount);

	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerNormalElementIDs(
		Mesh, ElementIDList, bIsValidNormalSet, bHasTriangleIDGaps);
	UTEST_TRUE("Normal set is valid (IDs)", bIsValidNormalSet);
	UTEST_EQUAL("Corners reference exactly one element per vertex", CountUniqueElementIDs(*ElementIDList.List), VertexCount);

	// Every corner incident to a mesh vertex carries the same element ID
	TMap<int32, int32> VertexToElement;
	const UE::Geometry::FDynamicMesh3& ReadMesh = Mesh->GetMeshRef();
	for (const int32 TriangleID : ReadMesh.TriangleIndicesItr())
	{
		const UE::Geometry::FIndex3i TriVertices = ReadMesh.GetTriangle(TriangleID);
		const FIntVector& TriElements = (*ElementIDList.List)[TriangleID];
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const int32 VertexID = TriVertices[Corner];
			const int32 ElementID = TriElements[Corner];
			if (const int32* ExistingElementID = VertexToElement.Find(VertexID))
			{
				UTEST_EQUAL("All corners at a vertex share one element ID", ElementID, *ExistingElementID);
			}
			else
			{
				VertexToElement.Add(VertexID, ElementID);
			}
		}
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptNormalElementsInvalidTest,
	"GeometryScript.Normals.OverlayQueries.InvalidNormalSet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptNormalElementsInvalidTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::NormalsOverlayLocals;

	UDynamicMesh* const Mesh = MakeBoxMesh();
	Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.Attributes()->SetNumNormalLayers(0);
	});

	FGeometryScriptVectorList ElementValues;
	bool bIsValidNormalSet = true;
	bool bHasElementIDGaps = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshNormalElementValues(
		Mesh, ElementValues, bIsValidNormalSet, bHasElementIDGaps);
	UTEST_FALSE("No normal layers: normal set invalid", bIsValidNormalSet);
	UTEST_EQUAL("No normal layers: value list empty", ElementValues.List->Num(), 0);

	FGeometryScriptTriangleList ElementIDList;
	bool bIsValidNormalSetIDs = true;
	bool bHasTriangleIDGaps = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerNormalElementIDs(
		Mesh, ElementIDList, bIsValidNormalSetIDs, bHasTriangleIDGaps);
	UTEST_FALSE("No normal layers: normal set invalid (IDs)", bIsValidNormalSetIDs);
	UTEST_EQUAL("No normal layers: ElementIDList empty", ElementIDList.List->Num(), 0);

	// Null mesh: warn and leave the out lists untouched
	AddExpectedMessage(TEXT("GetMeshNormalElementValues: TargetMesh is Null"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("GetMeshPerCornerNormalElementIDs: TargetMesh is Null"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("GetMeshTangentElementValues: TargetMesh is Null"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("GetMeshPerCornerTangentElementIDs: TargetMesh is Null"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	FGeometryScriptVectorList NullNormalValues;
	FGeometryScriptTriangleList NullElementIDList;
	FGeometryScriptVectorList NullTangentXList, NullTangentYList;
	FGeometryScriptTriangleList NullTangentIDList, NullBiTangentIDList;
	bool bUnusedValid = false;
	bool bUnusedGaps = false;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshNormalElementValues(
		nullptr, NullNormalValues, bUnusedValid, bUnusedGaps);
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerNormalElementIDs(
		nullptr, NullElementIDList, bUnusedValid, bUnusedGaps);
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshTangentElementValues(
		nullptr, NullTangentXList, NullTangentYList, bUnusedValid, bUnusedGaps);
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerTangentElementIDs(
		nullptr, NullTangentIDList, NullBiTangentIDList, bUnusedValid, bUnusedGaps);
	UTEST_FALSE("Null mesh: normal value list untouched", NullNormalValues.List.IsValid());
	UTEST_FALSE("Null mesh: ElementIDList untouched", NullElementIDList.List.IsValid());
	UTEST_FALSE("Null mesh: TangentXList untouched", NullTangentXList.List.IsValid());
	UTEST_FALSE("Null mesh: TangentYList untouched", NullTangentYList.List.IsValid());
	UTEST_FALSE("Null mesh: TangentElementIDList untouched", NullTangentIDList.List.IsValid());
	UTEST_FALSE("Null mesh: BiTangentElementIDList untouched", NullBiTangentIDList.List.IsValid());

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptNormalElementsUnsetTriangleTest,
	"GeometryScript.Normals.OverlayQueries.UnsetTriangle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptNormalElementsUnsetTriangleTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::NormalsOverlayLocals;

	// unsetting one of a face's two triangles frees exactly the one element unique to it
	UDynamicMesh* const Mesh = MakeBoxMesh();
	constexpr int32 UnsetTriangleID = 4;
	Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.Attributes()->PrimaryNormals()->UnsetTriangle(UnsetTriangleID);
	});

	FGeometryScriptVectorList ElementValues;
	FGeometryScriptTriangleList ElementIDList;
	bool bIsValidNormalSet = false;
	bool bHasElementIDGaps = false;
	bool bHasTriangleIDGaps = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshNormalElementValues(
		Mesh, ElementValues, bIsValidNormalSet, bHasElementIDGaps);
	UTEST_TRUE("Normal set still valid with an unset triangle", bIsValidNormalSet);
	UTEST_TRUE("Freed element is reported as element ID gaps", bHasElementIDGaps);
	UTEST_EQUAL("Value list still sized by MaxElementID", ElementValues.List->Num(), 24);

	int32 ZeroEntryCount = 0;
	for (const FVector& ElementValue : *ElementValues.List)
	{
		if (ElementValue.IsZero())
		{
			ZeroEntryCount++;
		}
	}
	UTEST_EQUAL("Exactly one element slot was freed to the zero sentinel", ZeroEntryCount, 1);

	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerNormalElementIDs(
		Mesh, ElementIDList, bIsValidNormalSet, bHasTriangleIDGaps);
	UTEST_TRUE("Normal set still valid with an unset triangle (IDs)", bIsValidNormalSet);
	UTEST_FALSE("Unsetting a triangle creates no triangle ID gaps", bHasTriangleIDGaps);
	UTEST_TRUE("Unset triangle element IDs are -1", (*ElementIDList.List)[UnsetTriangleID] == FIntVector(-1, -1, -1));

	// Neighbors keep real, decodable data
	const int32 TriangleCount = Mesh->GetMeshRef().TriangleCount();
	for (int32 TriangleID = 0; TriangleID < TriangleCount; ++TriangleID)
	{
		if (TriangleID != UnsetTriangleID)
		{
			const FIntVector& TriElements = (*ElementIDList.List)[TriangleID];
			UTEST_TRUE("Set triangle has valid element IDs", TriElements.X >= 0);
			UTEST_FALSE("Set triangle decodes to a nonzero normal", (*ElementValues.List)[TriElements.X].IsZero());
		}
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptNormalElementsGapsTest,
	"GeometryScript.Normals.OverlayQueries.TriangleIDGaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptNormalElementsGapsTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::NormalsOverlayLocals;

	UDynamicMesh* const Mesh = MakeBoxMesh();
	constexpr int32 RemovedTriangleID = 7;
	Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.RemoveTriangle(RemovedTriangleID);
	});
	const int32 MaxTriangleID = Mesh->GetMeshRef().MaxTriangleID();
	UTEST_EQUAL("Removal left MaxTriangleID at 12", MaxTriangleID, 12);
	UTEST_EQUAL("Removal left 11 triangles", Mesh->GetMeshRef().TriangleCount(), 11);

	FGeometryScriptVectorList ElementValues;
	FGeometryScriptTriangleList ElementIDList;
	bool bIsValidNormalSet = false;
	bool bHasElementIDGaps = false;
	bool bHasTriangleIDGaps = false;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshNormalElementValues(
		Mesh, ElementValues, bIsValidNormalSet, bHasElementIDGaps);
	UTEST_TRUE("Normal set valid after removal", bIsValidNormalSet);
	UTEST_TRUE("Removal freed an orphaned element (element ID gaps)", bHasElementIDGaps);
	UTEST_EQUAL("Value list still sized by MaxElementID", ElementValues.List->Num(), 24);

	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerNormalElementIDs(
		Mesh, ElementIDList, bIsValidNormalSet, bHasTriangleIDGaps);
	UTEST_TRUE("Removal is reported as triangle ID gaps", bHasTriangleIDGaps);
	UTEST_EQUAL("ElementIDList still sized by MaxTriangleID", ElementIDList.List->Num(), MaxTriangleID);
	UTEST_TRUE("Removed slot element IDs are -1", (*ElementIDList.List)[RemovedTriangleID] == FIntVector(-1, -1, -1));

	// Survivors still decode to the per-triangle query values
	for (const int32 TriangleID : Mesh->GetMeshRef().TriangleIndicesItr())
	{
		FVector Normal1, Normal2, Normal3;
		bool bTriHasValidNormals = false;
		UGeometryScriptLibrary_MeshQueryFunctions::GetTriangleNormals(
			Mesh, TriangleID, Normal1, Normal2, Normal3, bTriHasValidNormals);
		UTEST_TRUE("Surviving triangle has valid normals", bTriHasValidNormals);
		const FIntVector& TriElements = (*ElementIDList.List)[TriangleID];
		UTEST_TRUE("Surviving corner 0 decodes", (*ElementValues.List)[TriElements.X].Equals(Normal1, 1.e-6));
		UTEST_TRUE("Surviving corner 1 decodes", (*ElementValues.List)[TriElements.Y].Equals(Normal2, 1.e-6));
		UTEST_TRUE("Surviving corner 2 decodes", (*ElementValues.List)[TriElements.Z].Equals(Normal3, 1.e-6));
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptTangentElementsTest,
	"GeometryScript.Normals.OverlayQueries.Tangents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptTangentElementsTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::NormalsOverlayLocals;

	UDynamicMesh* const Mesh = MakeBoxMesh();

	// No tangent space yet: invalid, empty lists
	FGeometryScriptVectorList TangentXValues, TangentYValues;
	FGeometryScriptTriangleList TangentIDList, BiTangentIDList;
	bool bIsValidTangentSet = true;
	bool bHasElementIDGaps = true;
	bool bHasTriangleIDGaps = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshTangentElementValues(
		Mesh, TangentXValues, TangentYValues, bIsValidTangentSet, bHasElementIDGaps);
	UTEST_FALSE("No tangent space: tangent set invalid", bIsValidTangentSet);
	UTEST_EQUAL("No tangent space: TangentXList empty", TangentXValues.List->Num(), 0);
	UTEST_EQUAL("No tangent space: TangentYList empty", TangentYValues.List->Num(), 0);
	bIsValidTangentSet = true;
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerTangentElementIDs(
		Mesh, TangentIDList, BiTangentIDList, bIsValidTangentSet, bHasTriangleIDGaps);
	UTEST_FALSE("No tangent space: tangent set invalid (IDs)", bIsValidTangentSet);
	UTEST_EQUAL("No tangent space: TangentElementIDList empty", TangentIDList.List->Num(), 0);
	UTEST_EQUAL("No tangent space: BiTangentElementIDList empty", BiTangentIDList.List->Num(), 0);

	UGeometryScriptLibrary_MeshNormalsFunctions::ComputeTangents(Mesh, FGeometryScriptTangentsOptions());

	const int32 TriangleCount = Mesh->GetMeshRef().TriangleCount();
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshTangentElementValues(
		Mesh, TangentXValues, TangentYValues, bIsValidTangentSet, bHasElementIDGaps);
	UTEST_TRUE("Computed tangents: tangent set valid", bIsValidTangentSet);
	UTEST_FALSE("Computed tangents have no element ID gaps", bHasElementIDGaps);
	UTEST_TRUE("Tangent overlay has elements", TangentXValues.List->Num() > 0);
	UTEST_TRUE("Bitangent overlay has elements", TangentYValues.List->Num() > 0);
	UGeometryScriptLibrary_MeshNormalsFunctions::GetMeshPerCornerTangentElementIDs(
		Mesh, TangentIDList, BiTangentIDList, bIsValidTangentSet, bHasTriangleIDGaps);
	UTEST_TRUE("Computed tangents: tangent set valid (IDs)", bIsValidTangentSet);
	UTEST_FALSE("Compact box has no triangle ID gaps", bHasTriangleIDGaps);
	UTEST_EQUAL("TangentElementIDList has TriangleCount entries", TangentIDList.List->Num(), TriangleCount);
	UTEST_EQUAL("BiTangentElementIDList has TriangleCount entries", BiTangentIDList.List->Num(), TriangleCount);

	// Per-corner decode matches the per-triangle query, independently for each overlay
	for (int32 TriangleID = 0; TriangleID < TriangleCount; ++TriangleID)
	{
		bool bTriHasValidElements = false;
		FGeometryScriptTriangle NormalsTri, TangentsTri, BiTangentsTri;
		UGeometryScriptLibrary_MeshQueryFunctions::GetTriangleNormalTangents(
			Mesh, TriangleID, bTriHasValidElements, NormalsTri, TangentsTri, BiTangentsTri);
		UTEST_TRUE("Triangle has valid tangent elements", bTriHasValidElements);
		const FIntVector& TriTangents = (*TangentIDList.List)[TriangleID];
		const FIntVector& TriBiTangents = (*BiTangentIDList.List)[TriangleID];
		UTEST_TRUE("Tangent corner 0 decodes", (*TangentXValues.List)[TriTangents.X].Equals(TangentsTri.Vector0, 1.e-6));
		UTEST_TRUE("Tangent corner 1 decodes", (*TangentXValues.List)[TriTangents.Y].Equals(TangentsTri.Vector1, 1.e-6));
		UTEST_TRUE("Tangent corner 2 decodes", (*TangentXValues.List)[TriTangents.Z].Equals(TangentsTri.Vector2, 1.e-6));
		UTEST_TRUE("Bitangent corner 0 decodes", (*TangentYValues.List)[TriBiTangents.X].Equals(BiTangentsTri.Vector0, 1.e-6));
		UTEST_TRUE("Bitangent corner 1 decodes", (*TangentYValues.List)[TriBiTangents.Y].Equals(BiTangentsTri.Vector1, 1.e-6));
		UTEST_TRUE("Bitangent corner 2 decodes", (*TangentYValues.List)[TriBiTangents.Z].Equals(BiTangentsTri.Vector2, 1.e-6));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
