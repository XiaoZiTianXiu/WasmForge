// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BoneWeights.h"
#include "DynamicMesh/DynamicBoneAttribute.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicVertexSkinWeightsAttribute.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshBoneWeightFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshSelectionFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

// Tests for UE-401712: TransferBoneWeightsFromMesh with a vertex selection must index
// its matched-vertex bookkeeping and inpaint constraint system by vertex ID, not by
// subset index, for any selection whose vertex IDs exceed the selection size.

namespace UE::GeometryScriptTests::TransferBoneWeightsLocals
{

using namespace UE::Geometry;

static void AppendTestSphere(UDynamicMesh* Mesh)
{
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
		Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 16, 16,
		EGeometryScriptPrimitiveOriginMode::Center);
}

// Sphere with two bones (Root, Spine); every vertex fully weighted to Spine.
static UDynamicMesh* MakeSkinnedSphereMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	AppendTestSphere(Mesh);

	Mesh->EditMesh([](FDynamicMesh3& EditMesh)
	{
		FDynamicMeshAttributeSet* const Attributes = EditMesh.Attributes();
		Attributes->EnableBones(2);
		Attributes->GetBoneNames()->SetValue(0, FName("Root"));
		Attributes->GetBoneNames()->SetValue(1, FName("Spine"));
		Attributes->GetBoneParentIndices()->SetValue(0, INDEX_NONE);
		Attributes->GetBoneParentIndices()->SetValue(1, 0);

		FDynamicMeshVertexSkinWeightsAttribute* const SkinWeights = new FDynamicMeshVertexSkinWeightsAttribute(&EditMesh);
		UE::AnimationCore::FBoneWeights SpineWeight;
		SpineWeight.SetBoneWeight(UE::AnimationCore::FBoneWeight(1, 1.0f), UE::AnimationCore::FBoneWeightsSettings());
		for (const int32 VertexID : EditMesh.VertexIndicesItr())
		{
			SkinWeights->SetValue(VertexID, SpineWeight);
		}
		Attributes->AttachSkinWeightsAttribute(FSkeletalMeshAttributes::DefaultSkinWeightProfileName, SkinWeights);
	});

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

} // namespace UE::GeometryScriptTests::TransferBoneWeightsLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptTransferBoneWeightsSelectionClosestPointTest,
	"GeometryScript.BoneWeights.TransferBoneWeightsFromMesh.SelectionClosestPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptTransferBoneWeightsSelectionClosestPointTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::TransferBoneWeightsLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const SourceMesh = MakeSkinnedSphereMesh();

	UDynamicMesh* const TargetMesh = NewObject<UDynamicMesh>();
	AppendTestSphere(TargetMesh);

	TArray<int32> SelectedVertices;
	const FGeometryScriptMeshSelection Selection = MakeTailVertexSelection(TargetMesh, 6, SelectedVertices);

	FGeometryScriptTransferBoneWeightsOptions Options;
	Options.TransferMethod = ETransferBoneWeightsMethod::ClosestPointOnSurface;
	UGeometryScriptLibrary_MeshBoneWeightFunctions::TransferBoneWeightsFromMesh(
		SourceMesh, TargetMesh, Options, Selection, Debug);
	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);

	for (const int32 VertexID : SelectedVertices)
	{
		TArray<FGeometryScriptBoneWeight> BoneWeights;
		bool bHasValidBoneWeights = false;
		UGeometryScriptLibrary_MeshBoneWeightFunctions::GetVertexBoneWeights(TargetMesh, VertexID, BoneWeights, bHasValidBoneWeights);
		UTEST_TRUE("Selected vertex has bone weights", bHasValidBoneWeights);
		UTEST_EQUAL("Selected vertex has one influence", BoneWeights.Num(), 1);
		UTEST_EQUAL("Selected vertex is bound to Spine", BoneWeights[0].BoneIndex, 1);
	}

	// Vertices outside the selection are untouched
	{
		TArray<FGeometryScriptBoneWeight> BoneWeights;
		bool bHasValidBoneWeights = false;
		UGeometryScriptLibrary_MeshBoneWeightFunctions::GetVertexBoneWeights(TargetMesh, 0, BoneWeights, bHasValidBoneWeights);
		UTEST_EQUAL("Unselected vertex has no influences", BoneWeights.Num(), 0);
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptTransferBoneWeightsSelectionInpaintTest,
	"GeometryScript.BoneWeights.TransferBoneWeightsFromMesh.SelectionInpaint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptTransferBoneWeightsSelectionInpaintTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::TransferBoneWeightsLocals;
	using namespace UE::Geometry;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const SourceMesh = MakeSkinnedSphereMesh();

	// Target sphere with the last vertices moved far away: those find no match within
	// the search radius and must be inpainted, while matches outside the selection
	// still feed the constraint system.
	UDynamicMesh* const TargetMesh = NewObject<UDynamicMesh>();
	AppendTestSphere(TargetMesh);

	const int32 MaxVertexID = TargetMesh->GetMeshRef().MaxVertexID();
	const int32 NumMoved = 8;
	TargetMesh->EditMesh([MaxVertexID, NumMoved](FDynamicMesh3& EditMesh)
	{
		for (int32 VertexID = MaxVertexID - NumMoved; VertexID < MaxVertexID; ++VertexID)
		{
			EditMesh.SetVertex(VertexID, EditMesh.GetVertex(VertexID) + FVector3d(0, 0, 10000));
		}
	});

	// Selection mixes moved (unmatched) and unmoved (matched) vertices
	TArray<int32> SelectedVertices;
	const FGeometryScriptMeshSelection Selection = MakeTailVertexSelection(TargetMesh, 2 * NumMoved, SelectedVertices);

	FGeometryScriptTransferBoneWeightsOptions Options;
	Options.TransferMethod = ETransferBoneWeightsMethod::InpaintWeights;
	Options.RadiusPercentage = 0.001;
	Options.NormalThreshold = 30.0;
	UGeometryScriptLibrary_MeshBoneWeightFunctions::TransferBoneWeightsFromMesh(
		SourceMesh, TargetMesh, Options, Selection, Debug);
	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);

	for (const int32 VertexID : SelectedVertices)
	{
		FGeometryScriptBoneWeight LargestWeight;
		bool bHasValidBoneWeights = false;
		UGeometryScriptLibrary_MeshBoneWeightFunctions::GetLargestVertexBoneWeight(TargetMesh, VertexID, LargestWeight, bHasValidBoneWeights);
		UTEST_TRUE("Selected vertex has bone weights", bHasValidBoneWeights);
		UTEST_EQUAL("Selected vertex is bound to Spine", LargestWeight.BoneIndex, 1);
		UTEST_TRUE("Spine weight is dominant", LargestWeight.Weight > 0.9f);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
