// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/Skeleton.h"
#include "BoneWeights.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicVertexSkinWeightsAttribute.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshBoneWeightFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::SmoothWeightsLocals
{

static UDynamicMesh* MakeBoxMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(
		Mesh, PrimitiveOptions, FTransform::Identity, 10.0f, 10.0f, 10.0f);
	return Mesh;
}

// Chain of bones up the box's Z axis, more than a vertex can hold influences for.
static constexpr int32 NumTestBones = UE::AnimationCore::MaxInlineBoneWeightCount + 4;

static USkeleton* MakeTestSkeleton()
{
	USkeleton* const Skeleton = NewObject<USkeleton>();
	FReferenceSkeletonModifier Modifier(Skeleton);
	for (int32 BoneIndex = 0; BoneIndex < NumTestBones; ++BoneIndex)
	{
		const FName BoneName(TEXT("Bone"), BoneIndex);
		const FVector LocalOffset = BoneIndex == 0 ? FVector::ZeroVector : FVector(0, 0, 0.5);
		Modifier.Add(FMeshBoneInfo(BoneName, BoneName.ToString(), BoneIndex - 1), FTransform(LocalOffset));
	}
	return Skeleton;
}

} // namespace UE::GeometryScriptTests::SmoothWeightsLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptSmoothBoneWeightsDegenerateMeshTest,
	"GeometryScript.BoneWeights.ComputeSmoothBoneWeights.DegenerateMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptSmoothBoneWeightsDegenerateMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::SmoothWeightsLocals;
	using namespace UE::Geometry;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	USkeleton* const Skeleton = NewObject<USkeleton>();

	FGeometryScriptSmoothBoneWeightsOptions Options;
	Options.DistanceWeighingType = EGeometryScriptSmoothBoneWeightsType::GeodesicVoxel;

	AddExpectedError(TEXT("GeodesicVoxel weighing type requires a mesh with triangles and non-zero bounds"), EAutomationExpectedErrorFlags::Contains, 3);

	// Mesh with no triangles
	{
		UDynamicMesh* const EmptyMesh = NewObject<UDynamicMesh>();
		EmptyMesh->EditMesh([](FDynamicMesh3& EditMesh)
		{
			EditMesh.Clear();
		});
		UGeometryScriptLibrary_MeshBoneWeightFunctions::ComputeSmoothBoneWeights(EmptyMesh, Skeleton, Options, FGeometryScriptBoneWeightProfile(), Debug);
	}

	// Mesh scaled to a point
	{
		UDynamicMesh* const CollapsedMesh = MakeBoxMesh();
		CollapsedMesh->EditMesh([](FDynamicMesh3& EditMesh)
		{
			for (const int32 VertexID : EditMesh.VertexIndicesItr())
			{
				EditMesh.SetVertex(VertexID, FVector3d::Zero());
			}
		});
		UGeometryScriptLibrary_MeshBoneWeightFunctions::ComputeSmoothBoneWeights(CollapsedMesh, Skeleton, Options, FGeometryScriptBoneWeightProfile(), Debug);
	}

	// Triangles collapsed to a point, with an unreferenced vertex elsewhere
	{
		UDynamicMesh* const CollapsedMesh = MakeBoxMesh();
		CollapsedMesh->EditMesh([](FDynamicMesh3& EditMesh)
		{
			for (const int32 VertexID : EditMesh.VertexIndicesItr())
			{
				EditMesh.SetVertex(VertexID, FVector3d::Zero());
			}
			EditMesh.AppendVertex(FVector3d(100, 0, 0));
		});
		UGeometryScriptLibrary_MeshBoneWeightFunctions::ComputeSmoothBoneWeights(CollapsedMesh, Skeleton, Options, FGeometryScriptBoneWeightProfile(), Debug);
	}

	UTEST_EQUAL("Each degenerate mesh appended one error", Debug->Messages.Num(), 3);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptSmoothBoneWeightsClampedOptionsTest,
	"GeometryScript.BoneWeights.ComputeSmoothBoneWeights.ClampedOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptSmoothBoneWeightsClampedOptionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::SmoothWeightsLocals;
	using namespace UE::Geometry;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
	UDynamicMesh* const Mesh = MakeBoxMesh();
	const FGeometryScriptBoneWeightProfile Profile;

	FGeometryScriptSmoothBoneWeightsOptions Options;
	Options.DistanceWeighingType = EGeometryScriptSmoothBoneWeightsType::GeodesicVoxel;
	Options.VoxelResolution = -1;
	Options.MaxInfluences = MAX_int32;
	UGeometryScriptLibrary_MeshBoneWeightFunctions::ComputeSmoothBoneWeights(Mesh, MakeTestSkeleton(), Options, Profile, Debug);

	UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);

	const FDynamicMeshVertexSkinWeightsAttribute* const SkinWeights =
		Mesh->GetMeshRef().Attributes()->GetSkinWeightsAttribute(Profile.GetProfileName());
	UTEST_NOT_NULL("Skin weights were created", SkinWeights);

	UE::AnimationCore::FBoneWeights Weights;
	SkinWeights->GetValue(0, Weights);
	UTEST_EQUAL("Influences were clamped to the per-vertex maximum", Weights.Num(), UE::AnimationCore::MaxInlineBoneWeightCount);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
