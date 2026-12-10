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
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

// Tests for UE-401713: CopyBonesFromMesh must handle a target whose weights bind the
// root bone (OnlyBoundAndParents / OnlyBoundAndRoot), a source whose bone attribute
// holds zero bones, and a mesh copying bones onto itself, instead of failing fatal checks
// or reading freed attributes.

namespace UE::GeometryScriptTests::CopyBonesLocals
{

using namespace UE::Geometry;

static UDynamicMesh* MakeSphereMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
		Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 8, 8,
		EGeometryScriptPrimitiveOriginMode::Center);
	return Mesh;
}

// Root -> Spine -> Hand chain.
static void AddTestBones(FDynamicMesh3& EditMesh)
{
	FDynamicMeshAttributeSet* const Attributes = EditMesh.Attributes();
	Attributes->EnableBones(3);
	Attributes->GetBoneNames()->SetValue(0, FName("Root"));
	Attributes->GetBoneNames()->SetValue(1, FName("Spine"));
	Attributes->GetBoneNames()->SetValue(2, FName("Hand"));
	Attributes->GetBoneParentIndices()->SetValue(0, INDEX_NONE);
	Attributes->GetBoneParentIndices()->SetValue(1, 0);
	Attributes->GetBoneParentIndices()->SetValue(2, 1);
}

// Sphere with the test skeleton and every vertex fully weighted to BoneIndex.
static UDynamicMesh* MakeSkinnedSphereMesh(const int32 BoneIndex)
{
	UDynamicMesh* const Mesh = MakeSphereMesh();
	Mesh->EditMesh([BoneIndex](FDynamicMesh3& EditMesh)
	{
		AddTestBones(EditMesh);

		FDynamicMeshVertexSkinWeightsAttribute* const SkinWeights = new FDynamicMeshVertexSkinWeightsAttribute(&EditMesh);
		UE::AnimationCore::FBoneWeights BoneWeight;
		BoneWeight.SetBoneWeight(UE::AnimationCore::FBoneWeight(static_cast<FBoneIndexType>(BoneIndex), 1.0f), UE::AnimationCore::FBoneWeightsSettings());
		for (const int32 VertexID : EditMesh.VertexIndicesItr())
		{
			SkinWeights->SetValue(VertexID, BoneWeight);
		}
		EditMesh.Attributes()->AttachSkinWeightsAttribute(FSkeletalMeshAttributes::DefaultSkinWeightProfileName, SkinWeights);
	});
	return Mesh;
}

static TArray<FName> GetBoneNames(const UDynamicMesh* Mesh)
{
	return Mesh->GetMeshRef().Attributes()->GetBoneNames()->GetAttribValues();
}

} // namespace UE::GeometryScriptTests::CopyBonesLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptCopyBonesFromMeshWeightedRootTest,
	"GeometryScript.BoneWeights.CopyBonesFromMesh.WeightedRootBone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptCopyBonesFromMeshWeightedRootTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::CopyBonesLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();

	// A target with a vertex weighted to the root bone must not crash the bound-bone walk
	for (const EBonesToCopyFromSource BonesToCopy : { EBonesToCopyFromSource::OnlyBoundAndParents, EBonesToCopyFromSource::OnlyBoundAndRoot })
	{
		UDynamicMesh* const SourceMesh = MakeSkinnedSphereMesh(0);
		UDynamicMesh* const TargetMesh = MakeSkinnedSphereMesh(0);

		FGeometryScriptCopyBonesFromMeshOptions Options;
		Options.BonesToCopyFromSource = BonesToCopy;
		UGeometryScriptLibrary_MeshBoneWeightFunctions::CopyBonesFromMesh(SourceMesh, TargetMesh, Options, Debug);

		const TArray<FName> BoneNames = GetBoneNames(TargetMesh);
		UTEST_EQUAL("Only the root bone was copied", BoneNames.Num(), 1);
		UTEST_TRUE("Copied bone is the root", BoneNames[0] == FName("Root"));
	}

	// A leaf-bound target keeps the bound bone plus its chain to the root
	{
		UDynamicMesh* const SourceMesh = MakeSkinnedSphereMesh(0);
		UDynamicMesh* const TargetMesh = MakeSkinnedSphereMesh(2);

		FGeometryScriptCopyBonesFromMeshOptions Options;
		Options.BonesToCopyFromSource = EBonesToCopyFromSource::OnlyBoundAndParents;
		UGeometryScriptLibrary_MeshBoneWeightFunctions::CopyBonesFromMesh(SourceMesh, TargetMesh, Options, Debug);

		const TArray<FName> BoneNames = GetBoneNames(TargetMesh);
		UTEST_EQUAL("Bound bone and parents were copied", BoneNames.Num(), 3);
	}

	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptCopyBonesFromMeshEmptyBonesTest,
	"GeometryScript.BoneWeights.CopyBonesFromMesh.EmptySourceBones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptCopyBonesFromMeshEmptyBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::CopyBonesLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();

	// Source with a bone attribute that holds zero bones is rejected with an error
	UDynamicMesh* const SourceMesh = MakeSphereMesh();
	SourceMesh->EditMesh([](UE::Geometry::FDynamicMesh3& EditMesh)
	{
		EditMesh.Attributes()->EnableBones(0);
	});

	UDynamicMesh* const TargetMesh = MakeSphereMesh();

	AddExpectedError(TEXT("Source has an empty bone attribute"), EAutomationExpectedErrorFlags::Contains, 1);
	FGeometryScriptCopyBonesFromMeshOptions Options;
	UGeometryScriptLibrary_MeshBoneWeightFunctions::CopyBonesFromMesh(SourceMesh, TargetMesh, Options, Debug);

	UTEST_EQUAL("One error was appended", Debug->Messages.Num(), 1);
	UTEST_FALSE("Target gained no bone attributes", TargetMesh->GetMeshRef().Attributes()->HasBones());

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptCopyBonesFromMeshOntoSelfTest,
	"GeometryScript.BoneWeights.CopyBonesFromMesh.CopyOntoSelf",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptCopyBonesFromMeshOntoSelfTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::CopyBonesLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();

	const FName TestBoneNames[] = { FName("Root"), FName("Spine"), FName("Hand") };

	struct FSelfCopyCase
	{
		EBonesToCopyFromSource BonesToCopy;
		int32 BoundBoneIndex;
		TArray<FName> ExpectedBoneNames;
		// Empty skips the check: OnlyBoundAndRoot loses the remapped parent (UE-410393)
		TArray<int32> ExpectedParentIndices;
	};
	const FSelfCopyCase Cases[] = {
		{ EBonesToCopyFromSource::AllBones, 2, { FName("Root"), FName("Spine"), FName("Hand") }, { INDEX_NONE, 0, 1 } },
		{ EBonesToCopyFromSource::OnlyBoundAndParents, 2, { FName("Root"), FName("Spine"), FName("Hand") }, { INDEX_NONE, 0, 1 } },
		{ EBonesToCopyFromSource::OnlyBoundAndRoot, 2, { FName("Root"), FName("Hand") }, {} },
		{ EBonesToCopyFromSource::OnlyBoundAndParents, 0, { FName("Root") }, { INDEX_NONE } },
	};

	// A mesh used as both source and target copies from its own bones without reading freed attributes
	for (const FSelfCopyCase& Case : Cases)
	{
		UDynamicMesh* const Mesh = MakeSkinnedSphereMesh(Case.BoundBoneIndex);

		FGeometryScriptCopyBonesFromMeshOptions Options;
		Options.BonesToCopyFromSource = Case.BonesToCopy;
		Options.ReindexWeights = true;
		UGeometryScriptLibrary_MeshBoneWeightFunctions::CopyBonesFromMesh(Mesh, Mesh, Options, Debug);

		const TArray<FName> BoneNames = GetBoneNames(Mesh);
		UTEST_EQUAL("Expected bone count after copying onto itself", BoneNames.Num(), Case.ExpectedBoneNames.Num());
		for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
		{
			UTEST_TRUE("Expected bone after copying onto itself", BoneNames[BoneIndex] == Case.ExpectedBoneNames[BoneIndex]);
		}

		if (!Case.ExpectedParentIndices.IsEmpty())
		{
			const TArray<int32>& ParentIndices = Mesh->GetMeshRef().Attributes()->GetBoneParentIndices()->GetAttribValues();
			UTEST_EQUAL("Expected parent count after copying onto itself", ParentIndices.Num(), Case.ExpectedParentIndices.Num());
			for (int32 BoneIndex = 0; BoneIndex < ParentIndices.Num(); ++BoneIndex)
			{
				UTEST_EQUAL("Expected parent after copying onto itself", ParentIndices[BoneIndex], Case.ExpectedParentIndices[BoneIndex]);
			}
		}

		// The weights were reindexed to the copied skeleton and still bind the same bone
		const FDynamicMeshVertexSkinWeightsAttribute* const SkinWeights =
			Mesh->GetMeshRef().Attributes()->GetSkinWeightsAttribute(FSkeletalMeshAttributes::DefaultSkinWeightProfileName);
		UTEST_NOT_NULL("Skin weights survived the copy", SkinWeights);
		UE::AnimationCore::FBoneWeights Weights;
		SkinWeights->GetValue(0, Weights);
		UTEST_EQUAL("Vertex 0 has one influence", Weights.Num(), 1);
		const int32 WeightBoneIndex = Weights[0].GetBoneIndex();
		UTEST_TRUE("The weight indexes a copied bone", BoneNames.IsValidIndex(WeightBoneIndex));
		UTEST_TRUE("The weight still binds the originally bound bone", BoneNames[WeightBoneIndex] == TestBoneNames[Case.BoundBoneIndex]);
	}

	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
