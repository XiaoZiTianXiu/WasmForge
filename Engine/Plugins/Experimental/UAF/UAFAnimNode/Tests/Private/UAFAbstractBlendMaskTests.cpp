// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AlphaBlend.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Misc/MemStack.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAFPerValueBlendTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::AbstractBlendMask
{
	const FName LowerBodySetName("LowerBody");
	const FName UpperBodySetName("UpperBody");
	const FName HeadSetName("Head");
	const FName RootMotionSetName("RootMotion");
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::PerValueBlend;
using namespace UE::UAF::Tests::AbstractBlendMask;

// A set weight of W blends everything in the set at W times the layer weight.
// Every case uses a layer weight of 0.25, so a set weight of 0.5 gives 0.125.

TEST_CASE("UAFAbstractBlendMask.SetWeightsApplyToEveryValueInTheSet", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture({
		{ UpperBodySetName, NAME_None, { SpineBoneName, CurveWithEntryName, TransformWithEntryName, VectorWithEntryName } } });

	const TStrongObjectPtr<UUAFAbstractBlendMask> BlendMask = Fixture.MakeAbstractBlendMask({ { UpperBodySetName, 0.5f } });

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, SpineBoneName) == ApproxWeight(0.125));
	CHECK(GetCurveWeightB(Output, CurveWithEntryName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithEntryName) == ApproxWeight(0.125));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithEntryName) == ApproxWeight(0.125));
}

TEST_CASE("UAFAbstractBlendMask.ValuesOutsideNamedSetsUseTheLayerWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture({
		{ UpperBodySetName, NAME_None, { SpineBoneName, CurveWithEntryName, TransformWithEntryName, VectorWithEntryName } } });

	const TStrongObjectPtr<UUAFAbstractBlendMask> BlendMask = Fixture.MakeAbstractBlendMask({ { UpperBodySetName, 0.5f } });

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, HeadBoneName) == ApproxWeight(GlobalWeightB));
	CHECK(GetCurveWeightB(Output, CurveWithoutEntryName) == ApproxWeight(GlobalWeightB));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithoutEntryName) == ApproxWeight(GlobalWeightB));

	// The mask can't address unbound values, so they blend at the layer weight.
	CHECK(GetUnboundVectorWeightB(Output, UnboundVectorName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFAbstractBlendMask.ChildSetWeightOverridesItsParent", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture({
		{ UpperBodySetName, NAME_None, { SpineBoneName } },
		{ HeadSetName, UpperBodySetName, { HeadBoneName } } });

	const TStrongObjectPtr<UUAFAbstractBlendMask> BlendMask = Fixture.MakeAbstractBlendMask({ { UpperBodySetName, 0.5f }, { HeadSetName, 0.0f } });

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, SpineBoneName) == ApproxWeight(0.125));
	CHECK(GetBoneWeightB(Output, HeadBoneName) == ApproxWeight(0.0));
}

TEST_CASE("UAFAbstractBlendMask.RootMotionFollowsTheRootBone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture({
		{ LowerBodySetName, NAME_None, { RootBoneName, PelvisBoneName } } });

	const TStrongObjectPtr<UUAFAbstractBlendMask> BlendMask = Fixture.MakeAbstractBlendMask({ { LowerBodySetName, 0.5f } });

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFAbstractBlendMask.RootMotionInANamedSetUsesThatSetWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture({
		{ LowerBodySetName, NAME_None, { RootBoneName, PelvisBoneName } },
		{ RootMotionSetName, NAME_None, { UE::Anim::IAnimRootMotionProvider::AttributeName } } });

	const TStrongObjectPtr<UUAFAbstractBlendMask> BlendMask = Fixture.MakeAbstractBlendMask({ { LowerBodySetName, 0.5f }, { RootMotionSetName, 1.0f } });

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(GlobalWeightB));
}
