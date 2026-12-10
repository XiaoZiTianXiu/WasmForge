// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshSelectionFunctions.h"
#include "GeometryScript/MeshVertexColorFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

// Tests for UE-404224: TransferVertexColorsFromMesh with a vertex selection must index
// its matched-vertex bookkeeping and inpaint constraint system by vertex ID, not by
// subset index, for any selection whose vertex IDs exceed the selection size.

namespace UE::GeometryScriptTests::TransferVertexColorsLocals
{

static void AppendTestSphere(UDynamicMesh* Mesh)
{
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
		Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 16, 16,
		EGeometryScriptPrimitiveOriginMode::Center);
}

// Sphere with every vertex colored red
static UDynamicMesh* MakeRedSphereMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	AppendTestSphere(Mesh);

	FGeometryScriptColorList ColorList;
	ColorList.Reset();
	ColorList.List->Init(FLinearColor::Red, Mesh->GetMeshRef().MaxVertexID());
	UGeometryScriptLibrary_MeshVertexColorFunctions::SetMeshPerVertexColors(Mesh, ColorList, nullptr);

	return Mesh;
}

// Selection of the NumToSelect highest vertex IDs, so every selected ID is larger
// than the selection size.
static FGeometryScriptMeshSelection MakeTailVertexSelection(UDynamicMesh* Mesh, const int32 NumToSelect, TArray<int32>& OutSelectedVertices)
{
	const int32 MaxVertexID = Mesh->GetMeshRef().MaxVertexID();
	check(NumToSelect < MaxVertexID - NumToSelect);

	OutSelectedVertices.Reset();
	for (int32 VertexID = MaxVertexID - NumToSelect; VertexID < MaxVertexID; ++VertexID)
	{
		OutSelectedVertices.Add(VertexID);
	}

	FGeometryScriptMeshSelection Selection;
	UGeometryScriptLibrary_MeshSelectionFunctions::ConvertIndexArrayToMeshSelection(
		Mesh, OutSelectedVertices, EGeometryScriptMeshSelectionType::Vertices, Selection);
	return Selection;
}

} // namespace UE::GeometryScriptTests::TransferVertexColorsLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptTransferVertexColorsSelectionClosestPointTest,
	"GeometryScript.VertexColors.TransferVertexColorsFromMesh.SelectionClosestPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptTransferVertexColorsSelectionClosestPointTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::TransferVertexColorsLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const SourceMesh = MakeRedSphereMesh();

	UDynamicMesh* const TargetMesh = NewObject<UDynamicMesh>();
	AppendTestSphere(TargetMesh);

	TArray<int32> SelectedVertices;
	const FGeometryScriptMeshSelection Selection = MakeTailVertexSelection(TargetMesh, 6, SelectedVertices);

	FGeometryScriptTransferMeshVertexColorsOptions Options;
	Options.TransferMethod = ETransferVertexColorMethod::ClosestPointOnSurface;
	UGeometryScriptLibrary_MeshVertexColorFunctions::TransferVertexColorsFromMesh(
		SourceMesh, TargetMesh, Options, Selection, Debug);
	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);

	FGeometryScriptColorList ColorList;
	bool bIsValidColorSet = false;
	bool bHasVertexIDGaps = false;
	UGeometryScriptLibrary_MeshVertexColorFunctions::GetMeshPerVertexColors(TargetMesh, ColorList, bIsValidColorSet, bHasVertexIDGaps);
	UTEST_TRUE("The target has a valid color set", bIsValidColorSet);

	for (const int32 VertexID : SelectedVertices)
	{
		UTEST_TRUE("Selected vertex received the source color", (*ColorList.List)[VertexID].Equals(FLinearColor::Red, 1e-3f));
	}

	// Vertices outside the selection keep the created attribute's default color
	UTEST_TRUE("Unselected vertex was not written", (*ColorList.List)[0].Equals(FLinearColor(0, 0, 0, 0), 1e-3f));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptTransferVertexColorsSelectionInpaintTest,
	"GeometryScript.VertexColors.TransferVertexColorsFromMesh.SelectionInpaint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptTransferVertexColorsSelectionInpaintTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::TransferVertexColorsLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const SourceMesh = MakeRedSphereMesh();

	// Target sphere with the last vertices moved far away: those find no match within
	// the search radius and must be inpainted, while matches outside the selection
	// still feed the constraint system.
	UDynamicMesh* const TargetMesh = NewObject<UDynamicMesh>();
	AppendTestSphere(TargetMesh);

	const int32 MaxVertexID = TargetMesh->GetMeshRef().MaxVertexID();
	const int32 NumMoved = 8;
	TargetMesh->EditMesh([MaxVertexID, NumMoved](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		for (int32 VertexID = MaxVertexID - NumMoved; VertexID < MaxVertexID; ++VertexID)
		{
			EditMesh.SetVertex(VertexID, EditMesh.GetVertex(VertexID) + FVector3d(0, 0, 10000));
		}
	});

	// Selection mixes moved (unmatched) and unmoved (matched) vertices
	TArray<int32> SelectedVertices;
	const FGeometryScriptMeshSelection Selection = MakeTailVertexSelection(TargetMesh, 2 * NumMoved, SelectedVertices);

	FGeometryScriptTransferMeshVertexColorsOptions Options;
	Options.TransferMethod = ETransferVertexColorMethod::Inpaint;
	Options.RadiusPercentage = 0.001;
	Options.NormalThreshold = 30.0;
	UGeometryScriptLibrary_MeshVertexColorFunctions::TransferVertexColorsFromMesh(
		SourceMesh, TargetMesh, Options, Selection, Debug);
	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);

	FGeometryScriptColorList ColorList;
	bool bIsValidColorSet = false;
	bool bHasVertexIDGaps = false;
	UGeometryScriptLibrary_MeshVertexColorFunctions::GetMeshPerVertexColors(TargetMesh, ColorList, bIsValidColorSet, bHasVertexIDGaps);
	UTEST_TRUE("The target has a valid color set", bIsValidColorSet);

	for (const int32 VertexID : SelectedVertices)
	{
		const FLinearColor& Color = (*ColorList.List)[VertexID];
		UTEST_TRUE("Selected vertex received the source color", Color.R > 0.9f && Color.G < 0.1f && Color.B < 0.1f);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
