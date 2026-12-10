// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AlphaBlend.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Misc/MemStack.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAFPerValueBlendTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

using namespace UE::UAF;
using namespace UE::UAF::Tests::PerValueBlend;

// A mask value of M blends a value at M times the layer weight.
// Unless a case says otherwise, it uses a layer weight of 0.25, so a mask value of 0.5 gives 0.125.

TEST_CASE("UAFSkeletonBlendMask.BoneWeightsScaleWithTheLayerWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FSkeletonBlendMaskTable Table(Fixture.Skeleton.Get());
	Table.SetValue(PelvisBoneName, 0.5f);
	Table.SetValue(HeadBoneName, 0.0f);
	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Table.MakeBlendMask();

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	// The spine has no value of its own so it inherits the pelvis value.
	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.25));
	CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(0.125));
	CHECK(GetBoneWeightB(Output, SpineBoneName) == ApproxWeight(0.125));
	CHECK(GetBoneWeightB(Output, HeadBoneName) == ApproxWeight(0.0));
}

TEST_CASE("UAFSkeletonBlendMask.CurvesUseTheirEntryOrPassThrough", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FSkeletonBlendMaskTable Table(Fixture.Skeleton.Get());
	Table.AddCurve(CurveWithEntryName, RootBoneName);
	Table.SetValue(CurveWithEntryName, 0.5f);
	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Table.MakeBlendMask();

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetCurveWeightB(Output, CurveWithEntryName) == ApproxWeight(0.125));
	CHECK(GetCurveWeightB(Output, CurveWithoutEntryName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFSkeletonBlendMask.AttributesUseTheirEntryOrPassThrough", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FSkeletonBlendMaskTable Table(Fixture.Skeleton.Get());
	Table.AddAttribute(TransformWithEntryName, RootBoneName);
	Table.SetValue(TransformWithEntryName, 0.5f);
	Table.AddAttribute(VectorWithEntryName, RootBoneName);
	Table.SetValue(VectorWithEntryName, 0.5f);
	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Table.MakeBlendMask();

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetTransformAttributeWeightB(Output, TransformWithEntryName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithEntryName) == ApproxWeight(0.125));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithoutEntryName) == ApproxWeight(GlobalWeightB));

	// The mask can't address unbound values, so they blend at the layer weight.
	CHECK(GetUnboundVectorWeightB(Output, UnboundVectorName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFSkeletonBlendMask.RootMotionFollowsTheRootBone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FSkeletonBlendMaskTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 0.5f);
	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Table.MakeBlendMask();

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFSkeletonBlendMask.RootMotionEntryOverridesTheRootBone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FSkeletonBlendMaskTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 0.5f);
	Table.AddAttribute(UE::Anim::IAnimRootMotionProvider::AttributeName, RootBoneName);
	Table.SetValue(UE::Anim::IAnimRootMotionProvider::AttributeName, 1.0f);
	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Table.MakeBlendMask();

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.125));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFSkeletonBlendMask.WeightsFollowTheLayerWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// Mask weights are only filled on the first blend, so the layer weight must still scale them on later blends.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FSkeletonBlendMaskTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 0.5f);
	Table.AddCurve(CurveWithEntryName, RootBoneName);
	Table.SetValue(CurveWithEntryName, 0.75f);
	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Table.MakeBlendMask();

	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	{
		const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
		const FPoseValueBundle& Output = OutputRef.Get();

		CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.125));
		CHECK(GetCurveWeightB(Output, CurveWithEntryName) == ApproxWeight(0.1875));
		CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.125));
		CHECK(GetUnboundVectorWeightB(Output, UnboundVectorName) == ApproxWeight(0.25));
	}

	// Doubling the layer weight doubles every weight.
	Op.SetLinearWeightB(0.5f);
	{
		const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
		const FPoseValueBundle& Output = OutputRef.Get();

		CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.25));
		CHECK(GetCurveWeightB(Output, CurveWithEntryName) == ApproxWeight(0.375));
		CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.25));
		CHECK(GetUnboundVectorWeightB(Output, UnboundVectorName) == ApproxWeight(0.5));
	}
}
