// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AlphaBlend.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Misc/MemStack.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"
#include "UAFPerValueBlendTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

using namespace UE::UAF;
using namespace UE::UAF::Tests::PerValueBlend;

TEST_CASE("UAFBlendTwoPerValueAnimOp.WeightProfileScalesBoneWeights", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(PelvisBoneName, 3.0f);
	Table.SetValue(HeadBoneName, 0.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	// With a global weight of 0.25, a profile value of P gives B a weight of P^2 / (3 + P^2).
	// The spine has no value of its own so it inherits the pelvis value.
	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.25));
	CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(0.75));
	CHECK(GetBoneWeightB(Output, SpineBoneName) == ApproxWeight(0.75));
	CHECK(GetBoneWeightB(Output, HeadBoneName) == ApproxWeight(0.0));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.TimeProfileScalesBoneWeights", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(PelvisBoneName, 0.5f);
	Table.SetValue(HeadBoneName, 0.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::TimeFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	// A profile value of P blends a bone in P times the transition duration, and a value of 0 snaps it to B.
	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.25));
	CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(0.5));
	CHECK(GetBoneWeightB(Output, SpineBoneName) == ApproxWeight(0.5));
	CHECK(GetBoneWeightB(Output, HeadBoneName) == ApproxWeight(1.0));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.TimeProfileScalesCurveAndAttributeWeights", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 0.8f);
	Table.AddCurve(CurveWithEntryName, RootBoneName);
	Table.SetValue(CurveWithEntryName, 0.5f);
	Table.AddAttribute(TransformWithEntryName, RootBoneName);
	Table.SetValue(TransformWithEntryName, 0.0f);
	Table.AddAttribute(VectorWithEntryName, RootBoneName);
	Table.SetValue(VectorWithEntryName, 0.5f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::TimeFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	// A profile value of P blends a value in P times the transition duration, and a value of 0 snaps it to B.
	CHECK(GetCurveWeightB(Output, CurveWithEntryName) == ApproxWeight(0.5));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithEntryName) == ApproxWeight(1.0));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithEntryName) == ApproxWeight(0.5));

	// Root motion follows the root bone, and values without an entry blend at the global weight.
	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.3125));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.3125));
	CHECK(GetCurveWeightB(Output, CurveWithoutEntryName) == ApproxWeight(GlobalWeightB));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.CurvesUseTheirProfileEntryOrTheGlobalWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.AddCurve(CurveWithEntryName, RootBoneName);
	Table.SetValue(CurveWithEntryName, 3.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetCurveWeightB(Output, CurveWithEntryName) == ApproxWeight(0.75));
	CHECK(GetCurveWeightB(Output, CurveWithoutEntryName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.AttributesUseTheirProfileEntryOrTheGlobalWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.AddAttribute(TransformWithEntryName, RootBoneName);
	Table.SetValue(TransformWithEntryName, 3.0f);
	Table.AddAttribute(VectorWithEntryName, RootBoneName);
	Table.SetValue(VectorWithEntryName, 3.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetTransformAttributeWeightB(Output, TransformWithEntryName) == ApproxWeight(0.75));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithEntryName) == ApproxWeight(0.75));
	CHECK(GetVectorAttributeWeightB(Output, VectorWithoutEntryName) == ApproxWeight(GlobalWeightB));
	CHECK(GetUnboundVectorWeightB(Output, UnboundVectorName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.RootMotionFollowsTheRootBone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 3.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.75));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.75));
	CHECK(GetTransformAttributeWeightB(Output, TransformWithoutEntryName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.RootMotionEntryOverridesTheRootBone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 3.0f);
	Table.AddAttribute(UE::Anim::IAnimRootMotionProvider::AttributeName, RootBoneName);
	Table.SetValue(UE::Anim::IAnimRootMotionProvider::AttributeName, 1.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.75));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.25));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.RootMotionEntryWithoutAValueUsesItsParentBone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// An entry with no value of its own still overrides the root bone, with the value it inherits from its parent.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(RootBoneName, 3.0f);
	Table.SetValue(PelvisBoneName, 1.0f);
	Table.AddAttribute(UE::Anim::IAnimRootMotionProvider::AttributeName, PelvisBoneName);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(0.75));
	CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.25));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.WeightsFollowTheGlobalWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(PelvisBoneName, 3.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	{
		const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
		const FPoseValueBundle& Output = OutputRef.Get();

		CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(0.75));
		CHECK(GetCurveWeightB(Output, CurveWithoutEntryName) == ApproxWeight(0.25));
		CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.25));
	}

	// With a global weight of 0.5, a profile value of P gives B a weight of P^2 / (1 + P^2).
	Op.SetLinearWeightB(0.5f);
	{
		const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
		const FPoseValueBundle& Output = OutputRef.Get();

		CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(0.9));
		CHECK(GetCurveWeightB(Output, CurveWithoutEntryName) == ApproxWeight(0.5));
		CHECK(GetTransformAttributeWeightB(Output, UE::Anim::IAnimRootMotionProvider::AttributeName) == ApproxWeight(0.5));
	}
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.WeightsRebuildWhenTheBlendProfileChanges", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable RaisedTable(Fixture.Skeleton.Get());
	RaisedTable.SetValue(PelvisBoneName, 3.0f);
	const TStrongObjectPtr<UUAFBlendProfile> RaisedProfile = RaisedTable.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FBlendProfileTable LoweredTable(Fixture.Skeleton.Get());
	LoweredTable.SetValue(PelvisBoneName, 0.0f);
	const TStrongObjectPtr<UUAFBlendProfile> LoweredProfile = LoweredTable.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(RaisedProfile.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(GlobalWeightB);
	CHECK(GetBoneWeightB(Fixture.Blend(Op).Get(), PelvisBoneName) == ApproxWeight(0.75));

	Op.SetBlendProfile(LoweredProfile.Get());
	CHECK(GetBoneWeightB(Fixture.Blend(Op).Get(), PelvisBoneName) == ApproxWeight(0.0));

	// Without a profile every value blends at the global weight.
	Op.SetBlendProfile(nullptr);
	CHECK(GetBoneWeightB(Fixture.Blend(Op).Get(), PelvisBoneName) == ApproxWeight(GlobalWeightB));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.TimeProfileEasesTheScaledWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// A time profile divides the linear global weight by the profile value and then eases the result.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(PelvisBoneName, 0.5f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::TimeFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::CircularIn);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(FAlphaBlend::AlphaToBlendOption(GlobalWeightB, EAlphaBlendOption::CircularIn)));
	CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(FAlphaBlend::AlphaToBlendOption(GlobalWeightB / 0.5f, EAlphaBlendOption::CircularIn)));
}

TEST_CASE("UAFBlendTwoPerValueAnimOp.WeightProfileScalesTheEasedWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// A weight profile eases the global weight first.
	// It then multiplies the weight of B by the profile value and the weight of A by its inverse, and normalizes them.
	FMemMark MemMark(FMemStack::Get());
	FPerValueEvaluatorFixture Fixture;

	FBlendProfileTable Table(Fixture.Skeleton.Get());
	Table.SetValue(PelvisBoneName, 3.0f);
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = Table.MakeBlendProfile(EUAFBlendProfileType::WeightFactor);

	FUAFBlendTwoPerValueAnimOp Op(BlendProfile.Get(), EAlphaBlendOption::CircularIn);
	Op.SetLinearWeightB(GlobalWeightB);
	const FPoseValueBundleCoWRef OutputRef = Fixture.Blend(Op);
	const FPoseValueBundle& Output = OutputRef.Get();

	const float EasedWeightB = FAlphaBlend::AlphaToBlendOption(GlobalWeightB, EAlphaBlendOption::CircularIn);
	const float ScaledWeightA = (1.0f - EasedWeightB) / 3.0f;
	const float ScaledWeightB = EasedWeightB * 3.0f;

	CHECK(GetBoneWeightB(Output, RootBoneName) == ApproxWeight(EasedWeightB));
	CHECK(GetBoneWeightB(Output, PelvisBoneName) == ApproxWeight(ScaledWeightB / (ScaledWeightA + ScaledWeightB)));
}
