// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "EngineLogs.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/MemStack.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFBlendLayerNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAF/ValueRuntime/Transformers/BoneSpace.h"
#include "UAFBlendLayerNodeTestTypes.h"
#include "UAFPerValueBlendTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::BlendRotationSpace
{
	using namespace UE::UAF::Tests::PerValueBlend;

	// Input A's pelvis rotation. A rotates the pelvis and B the spine around different axes, so blending component
	// rotations differs from blending local rotations.
	FQuat GetPelvisRotationA()
	{
		// Built on use with literal axes, because the engine axis constants are not guaranteed to exist during static init.
		return FQuat(FVector(0.0, 0.0, 1.0), FMath::DegreesToRadians(60.0));
	}

	FQuat GetSpineRotationB()
	{
		return FQuat(FVector(1.0, 0.0, 0.0), FMath::DegreesToRadians(60.0));
	}

	void SetPoseBoneRotation(FPoseValueBundle& Pose, FName BoneName, const FQuat& Rotation)
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
		REQUIRE(BoneTransforms != nullptr);
		const FAttributeSetIndex Index = BoneTransforms->GetTypedSet().FindIndex(BoneName);
		REQUIRE(Index.IsValid());
		FBoneTransformAnimationAttribute BoneTransform = BoneTransforms->GetValue(Index);
		BoneTransform.Value.SetRotation(Rotation);
		BoneTransforms->SetValue(Index, BoneTransform);
	}

	bool AreRotationsNearlyEqual(const FQuat& A, const FQuat& B)
	{
		return A.AngularDistance(B) < 1.e-3f;
	}

	FQuat GetSpineRotation(const FPoseValueBundle& Pose)
	{
		return GetBoneTransform(Pose, SpineBoneName).GetRotation();
	}

	// A has a rotated pelvis, B a rotated spine.
	FPoseValueBundleStack MakeInputA(const FPerValueEvaluatorFixture& Fixture)
	{
		FPoseValueBundleStack Pose = Fixture.MakePose(0.0f);
		SetPoseBoneRotation(Pose, PelvisBoneName, GetPelvisRotationA());
		return Pose;
	}

	FPoseValueBundleStack MakeInputB(const FPerValueEvaluatorFixture& Fixture)
	{
		FPoseValueBundleStack Pose = Fixture.MakePose(0.0f);
		SetPoseBoneRotation(Pose, SpineBoneName, GetSpineRotationB());
		return Pose;
	}

	FPoseValueBundleCoWRef BlendInputs(FPerValueEvaluatorFixture& Fixture, FUAFAnimOp& Op, FPoseValueBundleStack&& InputA, FPoseValueBundleStack&& InputB)
	{
		return Fixture.Blend(Op, FPoseValueBundleCoWRef::MakeFrom(MoveTemp(InputA)), FPoseValueBundleCoWRef::MakeFrom(MoveTemp(InputB)));
	}

	// The spine's local rotation after a half blend of the component rotations.
	FQuat GetExpectedMeshSpaceSpine()
	{
		const FQuat BlendedPelvis = FQuat::Slerp(GetPelvisRotationA(), FQuat::Identity, 0.5f);
		const FQuat BlendedSpineComponent = FQuat::Slerp(GetPelvisRotationA(), GetSpineRotationB(), 0.5f);
		return BlendedPelvis.Inverse() * BlendedSpineComponent;
	}

	FQuat GetExpectedLocalSpine()
	{
		return FQuat::Slerp(FQuat::Identity, GetSpineRotationB(), 0.5f);
	}

	void SetupBlend(FUAFBlendTwoAnimOp& Op, EUAFBlendRotationSpace RotationSpace, float WeightB = 0.5f)
	{
		Op.SetBlendOption(EAlphaBlendOption::Linear);
		Op.SetInterpolationAlpha(WeightB);
		Op.SetRotationSpace(RotationSpace);
	}

	void SetupBlend(FUAFBlendTwoPerValueAnimOp& Op, EUAFBlendRotationSpace RotationSpace, float WeightB = 0.5f)
	{
		Op.SetBlendOption(EAlphaBlendOption::Linear);
		Op.SetLinearWeightB(WeightB);
		Op.SetRotationSpace(RotationSpace);
	}

	FUAFAnimNodeDescEx MakeLeafInput()
	{
		return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFBlendLayerTestLeafDesc>(), {});
	}

	// Builds the node from Desc, updates it once and blends the inputs with the op the node set up.
	FQuat BlendWithNodeOp(FPerValueEvaluatorFixture& Fixture, const FUAFAnimNodeDesc& Desc, const UScriptStruct* OpStruct)
	{
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		FQuat SpineRotation = FQuat::Identity;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.033f);
			const TArray<FUAFAnimOp*> AnimOps = UpdateGraph(Context, *Root);
			FUAFAnimOp* const* BlendOp = AnimOps.FindByPredicate([OpStruct](const FUAFAnimOp* AnimOp) { return AnimOp->GetStruct() == OpStruct; });
			// CHECK rather than REQUIRE, so Root is still released inside an update context below.
			CHECK(BlendOp != nullptr);
			if (BlendOp != nullptr)
			{
				SpineRotation = GetSpineRotation(BlendInputs(Fixture, **BlendOp, MakeInputA(Fixture), MakeInputB(Fixture)).Get());
			}
		}

		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = nullptr;
		}
		return SpineRotation;
	}
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::PerValueBlend;
using namespace UE::UAF::Tests::BlendRotationSpace;

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AutoWithMatchingSpacesBlendsLocally", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Auto);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MakeInputA(Fixture), MakeInputB(Fixture));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.MeshSpaceBlendsTheComponentRotations", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Mesh);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MakeInputA(Fixture), MakeInputB(Fixture));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedMeshSpaceSpine()));
	CHECK(!AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AutoBlendsInInputBSpaceAndReturnsInInputASpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Auto);

	// B is in mesh space and A is local, so Auto blends in mesh space and returns in A's local space.
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputB, InputB);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MakeInputA(Fixture), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedMeshSpaceSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AutoReturnsInInputAsMeshSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Auto);

	// A is in mesh space and B is local, so Auto blends locally and converts the result back to mesh space.
	FPoseValueBundleStack InputA = MakeInputA(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputA, InputA);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(InputA), MakeInputB(Fixture));
	const FQuat BlendedPelvis = FQuat::Slerp(GetPelvisRotationA(), FQuat::Identity, 0.5f);
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EMixedSpaceFlags::MeshRotation));
	CHECK(AreRotationsNearlyEqual(GetBoneTransform(OutputRef.Get(), PelvisBoneName).GetRotation(), BlendedPelvis));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), BlendedPelvis * GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.LocalBlendsAMeshSpaceInputLocally", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Local);

	// Auto would blend in B's mesh space here.
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputB, InputB);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MakeInputA(Fixture), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.LocalReturnsInInputAsMeshSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Local);

	// Both inputs are in mesh space, so Local converts both, blends, and converts the result back to mesh space.
	FPoseValueBundleStack InputA = MakeInputA(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputA, InputA);
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputB, InputB);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(InputA), MoveTemp(InputB));
	const FQuat BlendedPelvis = FQuat::Slerp(GetPelvisRotationA(), FQuat::Identity, 0.5f);
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EMixedSpaceFlags::MeshRotation));
	CHECK(AreRotationsNearlyEqual(GetBoneTransform(OutputRef.Get(), PelvisBoneName).GetRotation(), BlendedPelvis));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), BlendedPelvis * GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.MeshToRootGoesThroughLocalSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;
	const FQuat RootRotation(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(40.0));

	auto MakeRootedInputA = [&Fixture, &RootRotation]()
	{
		FPoseValueBundleStack Pose = MakeInputA(Fixture);
		SetPoseBoneRotation(Pose, RootBoneName, RootRotation);
		return Pose;
	};

	// The expected pose blends local inputs in root space, then moves the result to mesh space.
	TestType ReferenceOp;
	SetupBlend(ReferenceOp, EUAFBlendRotationSpace::Root);
	FPoseValueBundleCoWRef ExpectedRef = BlendInputs(Fixture, ReferenceOp, MakeRootedInputA(), MakeInputB(Fixture));
	FPoseValueBundle& Expected = ExpectedRef.GetMutable();
	Transformers::FBoneSpace::LocalToMeshRotation(Expected, Expected);

	// A in mesh space and B in root space make Auto convert A from mesh to root space.
	FPoseValueBundleStack InputA = MakeRootedInputA();
	Transformers::FBoneSpace::LocalToMeshRotation(InputA, InputA);
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToRootRotation(InputB, InputB);

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Auto);
	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(InputA), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EMixedSpaceFlags::MeshRotation));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetSpineRotation(Expected)));
}

TEST_CASE("UAFBlendRotationSpace.RootSpaceIgnoresADifferentRootRotation", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;
	const FQuat RootRotationA(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(40.0));

	auto BlendIn = [&Fixture, &RootRotationA](EUAFBlendRotationSpace RotationSpace)
	{
		FUAFBlendTwoAnimOp Op;
		SetupBlend(Op, RotationSpace);

		FPoseValueBundleStack InputA = MakeInputA(Fixture);
		SetPoseBoneRotation(InputA, RootBoneName, RootRotationA);
		return GetSpineRotation(BlendInputs(Fixture, Op, MoveTemp(InputA), MakeInputB(Fixture)).Get());
	};

	// Only A's root is rotated, so blending relative to the root and relative to the component give different spines.
	const FQuat RootSpaceSpine = BlendIn(EUAFBlendRotationSpace::Root);
	CHECK(AreRotationsNearlyEqual(RootSpaceSpine, GetExpectedMeshSpaceSpine()));
	CHECK(!AreRotationsNearlyEqual(RootSpaceSpine, BlendIn(EUAFBlendRotationSpace::Mesh)));
}

TEST_CASE("UAFBlendRotationSpace.MeshSpaceWithABlendMaskKeepsTheLayersComponentRotation", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	const FName BodySetName("Body");
	const FName TorsoSetName("Torso");
	FPerValueEvaluatorFixture Fixture({
		{ BodySetName, NAME_None, { RootBoneName, PelvisBoneName } },
		{ TorsoSetName, BodySetName, { SpineBoneName, HeadBoneName } } });
	const TStrongObjectPtr<UUAFAbstractBlendMask> Mask = Fixture.MakeAbstractBlendMask({ { BodySetName, 0.0f }, { TorsoSetName, 1.0f } });

	FUAFBlendTwoPerValueAnimOp Op(Mask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(1.0f);
	Op.SetRotationSpace(EUAFBlendRotationSpace::Mesh);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MakeInputA(Fixture), MakeInputB(Fixture));

	// The pelvis keeps A's rotation, and the spine takes B's component rotation, so locally it undoes the pelvis.
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(AreRotationsNearlyEqual(GetBoneTransform(OutputRef.Get(), PelvisBoneName).GetRotation(), GetPelvisRotationA()));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetPelvisRotationA().Inverse() * GetSpineRotationB()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.ConvertingImmutableInputsLeavesTheSources", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Mesh);

	// Immutable inputs, e.g. cached poses, must be copied when converted, not written through.
	const FPoseValueBundleStack SourceA = MakeInputA(Fixture);
	const FPoseValueBundleStack SourceB = MakeInputB(Fixture);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op, FPoseValueBundleCoWRef::MakeImmutable(&SourceA), FPoseValueBundleCoWRef::MakeImmutable(&SourceB));

	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedMeshSpaceSpine()));
	CHECK(SourceA.GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(SourceB.GetValueSpace() == FValueSpace(EValueSpaceType::Local));
	CHECK(AreRotationsNearlyEqual(GetBoneTransform(SourceA, PelvisBoneName).GetRotation(), GetPelvisRotationA()));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(SourceB), GetSpineRotationB()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AnEmptyInputBlendsAgainstAMeshSpaceAdditive", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;
	const FValueSpace MeshSpaceAdditive(EMixedSpaceFlags::MeshRotation, true);

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Auto);

	// The empty input becomes an additive identity in the other input's space, so the additive fades by the weight.
	FPoseValueBundleStack Additive = MakeInputB(Fixture);
	Additive.SetValueSpace(MeshSpaceAdditive);
	FPoseValueBundleStack EmptyPose(Fixture.Evaluator->GetActiveNamedSet());

	SECTION("Empty input A")
	{
		const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(EmptyPose), MoveTemp(Additive));
		CHECK(OutputRef.Get().GetValueSpace() == MeshSpaceAdditive);
		CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
	}

	SECTION("Empty input B")
	{
		const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(Additive), MoveTemp(EmptyPose));
		CHECK(OutputRef.Get().GetValueSpace() == MeshSpaceAdditive);
		CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
	}
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AnEmptyInputTakesAMeshSpaceInputsSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Auto);

	// An empty A takes B's mesh space, so the result stays in mesh space.
	// B's pelvis is not rotated, so the spine's component rotation equals its local rotation.
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputB, InputB);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, FPoseValueBundleStack(Fixture.Evaluator->GetActiveNamedSet()), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EMixedSpaceFlags::MeshRotation));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AnEmptyInputTakesAMeshScaleInputsScaleSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SECTION("Auto")
	{
		SetupBlend(Op, EUAFBlendRotationSpace::Auto);
	}

	SECTION("Mesh")
	{
		SetupBlend(Op, EUAFBlendRotationSpace::Mesh);
	}

	// B's pelvis is not rotated, so blending local and component rotations give the same spine.
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToMeshScale(InputB, InputB);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, FPoseValueBundleStack(Fixture.Evaluator->GetActiveNamedSet()), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EMixedSpaceFlags::MeshScale));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.AdditiveInputsBlendInTheirOwnSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Root);

	// Additives cannot change bone space, so they blend in their own space whatever the option.
	FValueSpace AdditiveSpace(EValueSpaceType::Local, true);
	SECTION("Local additives")
	{
	}

	SECTION("Mesh space additives")
	{
		AdditiveSpace = FValueSpace(EMixedSpaceFlags::MeshRotation, true);
	}

	FPoseValueBundleStack InputA = MakeInputA(Fixture);
	InputA.SetValueSpace(AdditiveSpace);
	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	InputB.SetValueSpace(AdditiveSpace);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(InputA), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == AdditiveSpace);
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetExpectedLocalSpine()));
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.IncompatibleSpacesGiveARefPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Mesh);

	FPoseValueBundleStack InputA = MakeInputA(Fixture);
	FPoseValueBundleStack InputB = MakeInputB(Fixture);

	SECTION("One additive input")
	{
		InputB.SetValueSpace(FValueSpace(EValueSpaceType::Local, true));
	}

	SECTION("Spaces that differ in more than rotation")
	{
		Transformers::FBoneSpace::LocalToMeshScale(InputB, InputB);
	}

	SECTION("Additives in different rotation spaces")
	{
		InputA.SetValueSpace(FValueSpace(EValueSpaceType::Local, true));
		InputB.SetValueSpace(FValueSpace(EMixedSpaceFlags::MeshRotation, true));
	}

	FLogScopedVerbosityOverride LogOverride(&LogAnimation, ELogVerbosity::Fatal);
	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MoveTemp(InputA), MoveTemp(InputB));
	CHECK(OutputRef.Get().IsEmpty());
}

TEMPLATE_TEST_CASE("UAFBlendRotationSpace.FullWeightPassesInputBThroughInItsOwnSpace", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	TestType Op;
	SetupBlend(Op, EUAFBlendRotationSpace::Mesh, 1.0f);

	FPoseValueBundleStack InputB = MakeInputB(Fixture);
	Transformers::FBoneSpace::LocalToMeshRotation(InputB, InputB);

	const FPoseValueBundleCoWRef OutputRef = BlendInputs(Fixture, Op, MakeInputA(Fixture), MoveTemp(InputB));
	CHECK(OutputRef.Get().GetValueSpace() == FValueSpace(EMixedSpaceFlags::MeshRotation));
	CHECK(AreRotationsNearlyEqual(GetSpineRotation(OutputRef.Get()), GetSpineRotationB()));
}

TEST_CASE("UAFBlendRotationSpace.TwoWayBlendForwardsItsRotationSpace", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FUAFTwoWayBlendDesc Desc;
	Desc.InputA = MakeLeafInput();
	Desc.InputB = MakeLeafInput();
	Desc.Alpha = 0.5f;
	Desc.bSyncPhase = false;
	Desc.BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Mesh);

	CHECK(AreRotationsNearlyEqual(BlendWithNodeOp(Fixture, Desc, FUAFBlendTwoAnimOp::StaticStruct()), GetExpectedMeshSpaceSpine()));
}

TEST_CASE("UAFBlendRotationSpace.BlendLayerForwardsItsRotationSpace", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FUAFBlendLayerNodeDesc Desc;
	Desc.BaseNode = MakeLeafInput();
	Desc.LayerNode = MakeLeafInput();
	Desc.LayerNodeWeight = 0.5f;
	Desc.BlendOption = EAlphaBlendOption::Linear;
	Desc.BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Mesh);

	CHECK(AreRotationsNearlyEqual(BlendWithNodeOp(Fixture, Desc, FUAFBlendTwoPerValueAnimOp::StaticStruct()), GetExpectedMeshSpaceSpine()));
}
