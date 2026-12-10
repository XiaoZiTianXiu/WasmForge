// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AlphaBlend.h"
#include "Animation/Skeleton.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/AnimOps/UAFPopAndCachePoseAnimOp.h"
#include "UAF/AnimOps/UAFPushCachedPoseAnimOp.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::BlendTwo
{
	// Away from the origin, so initializing an empty input with identity instead of the ref pose is caught
	const FVector RefPoseRootTranslation(0.0, 0.0, 40.0);
	const FVector PoseBRootTranslation(100.0, 0.0, 0.0);

	// Asymmetric, so swapping the inputs or inverting the weight is caught
	constexpr float BlendWeightB = 0.25f;

	// An evaluator bound to a transient one bone skeleton
	struct FEvaluatorFixture
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
		TUniquePtr<FUAFAnimOpValueEvaluator> Evaluator;

		bool Setup()
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform(RefPoseRootTranslation));
			}

			Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!Binding->SetSkeleton(Skeleton.Get()))
			{
				return false;
			}

			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));

			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		// The ref pose, e.g. the output of a null pose node or a cache entry holding one
		FPoseValueBundleStack MakeEmptyPose() const
		{
			return FPoseValueBundleStack(Evaluator->GetActiveNamedSet());
		}

		FPoseValueBundleStack MakePoseB() const
		{
			FPoseValueBundleStack Pose(Evaluator->GetActiveNamedSet());
			Pose.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
			REQUIRE(BoneTransforms != nullptr);
			REQUIRE(BoneTransforms->Num() == 1);

			FBoneTransformAnimationAttribute RootTransform;
			RootTransform.Value = FTransform(PoseBRootTranslation);
			BoneTransforms->SetValue(FAttributeSetIndex(0), RootTransform);
			return Pose;
		}

		// A mask that keeps every bone at full weight, so the per-value weights only carry the blend weight
		TStrongObjectPtr<UUAFSkeletonBlendMask> MakeFullWeightBlendMask() const
		{
			TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask(NewObject<UUAFSkeletonBlendMask>(GetTransientPackage(), NAME_None, RF_Transient));

			// The skeleton can only be assigned by the editor factory
			FObjectPropertyBase* SkeletonProperty = CastField<FObjectPropertyBase>(UUAFSkeletonBlendMask::StaticClass()->FindPropertyByName("Skeleton"));
			REQUIRE(SkeletonProperty != nullptr);
			SkeletonProperty->SetObjectPropertyValue_InContainer(BlendMask.Get(), Skeleton.Get());
			return BlendMask;
		}

		void CachePose(FName PoseName, FPoseValueBundleStack&& Pose)
		{
			Evaluator->GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Pose)));

			FUAFPopAndCachePoseAnimOp CacheOp;
			CacheOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName(PoseName));
			CacheOp.EvaluateValues(*Evaluator);
		}

		void PushCachedPose(FName PoseName)
		{
			FUAFPushCachedPoseAnimOp PushOp;
			PushOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName(PoseName));
			PushOp.EvaluateValues(*Evaluator);
		}

		const FPoseValueBundle& GetCachedPose(FName PoseName) const
		{
			const FPoseValueBundleCoWRef* CachedPose = Evaluator->FindCachedPose(FUAFCachedPoseKey::FromName(PoseName));
			REQUIRE(CachedPose != nullptr);
			return CachedPose->Get();
		}

		// Runs the op over the two inputs already on the stack and pops its output
		template<typename OpType>
		FPoseValueBundleCoWRef Blend(OpType& Op)
		{
			Op.EvaluateValues(*Evaluator);

			REQUIRE(Evaluator->GetEvaluationStack().Num() == 1);
			return Evaluator->GetEvaluationStack().Pop();
		}

		template<typename OpType>
		FPoseValueBundleCoWRef Blend(OpType& Op, FPoseValueBundleCoWRef&& InputA, FPoseValueBundleCoWRef&& InputB)
		{
			Evaluator->GetEvaluationStack().Push(MoveTemp(InputA));
			Evaluator->GetEvaluationStack().Push(MoveTemp(InputB));
			return Blend(Op);
		}
	};

	FVector GetRootTranslation(const FPoseValueBundle& Pose)
	{
		const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
		REQUIRE(BoneTransforms != nullptr);
		return BoneTransforms->GetValue(FAttributeSetIndex(0)).Value.GetTranslation();
	}

	void SetupBlend(FUAFBlendTwoAnimOp& Op)
	{
		Op.SetInterpolationAlpha(BlendWeightB);
		Op.SetBlendOption(EAlphaBlendOption::Linear);
	}

	void SetupBlend(FUAFBlendTwoPerValueAnimOp& Op)
	{
		Op.SetLinearWeightB(BlendWeightB);
		Op.SetBlendOption(EAlphaBlendOption::Linear);
	}

	void CheckIsBlendOf(const FPoseValueBundle& Output, const FVector& RootTranslationA, const FVector& RootTranslationB)
	{
		CHECK(Output.GetValueSpace() == FValueSpace(EValueSpaceType::Local));
		CHECK(GetRootTranslation(Output).Equals(FMath::Lerp(RootTranslationA, RootTranslationB, BlendWeightB)));
	}
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::BlendTwo;

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.MutableEmptyInputABlendsFromRefPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	// Empty inputs are initialized to the ref pose in place. The immutable cases below must blend exactly like this
	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	TestType Op;
	SetupBlend(Op);

	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeFrom(Fixture.MakeEmptyPose()),
		FPoseValueBundleCoWRef::MakeFrom(Fixture.MakePoseB()));

	CheckIsBlendOf(Output.Get(), RefPoseRootTranslation, PoseBRootTranslation);
}

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.MutableEmptyInputBBlendsToRefPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	TestType Op;
	SetupBlend(Op);

	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeFrom(Fixture.MakePoseB()),
		FPoseValueBundleCoWRef::MakeFrom(Fixture.MakeEmptyPose()));

	CheckIsBlendOf(Output.Get(), PoseBRootTranslation, RefPoseRootTranslation);
}

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.ImmutableEmptyInputABlendsFromRefPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	// E.g. a cached ref pose. Initializing it must not write through to the bundle it references
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	TestType Op;
	SetupBlend(Op);

	const FPoseValueBundleStack SharedEmptyPose = Fixture.MakeEmptyPose();
	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeImmutable(&SharedEmptyPose),
		FPoseValueBundleCoWRef::MakeFrom(Fixture.MakePoseB()));

	CheckIsBlendOf(Output.Get(), RefPoseRootTranslation, PoseBRootTranslation);
	CHECK(SharedEmptyPose.IsEmpty());
}

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.ImmutableEmptyInputBBlendsToRefPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	TestType Op;
	SetupBlend(Op);

	const FPoseValueBundleStack SharedEmptyPose = Fixture.MakeEmptyPose();
	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeFrom(Fixture.MakePoseB()),
		FPoseValueBundleCoWRef::MakeImmutable(&SharedEmptyPose));

	CheckIsBlendOf(Output.Get(), PoseBRootTranslation, RefPoseRootTranslation);
	CHECK(SharedEmptyPose.IsEmpty());
}

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.ImmutableEmptyInputAAndImmutableInputBBlendFromRefPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	// Neither input starts out mutable, so the output is whichever one initializing the empty input made mutable
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	TestType Op;
	SetupBlend(Op);

	const FPoseValueBundleStack SharedEmptyPose = Fixture.MakeEmptyPose();
	const FPoseValueBundleStack SharedPoseB = Fixture.MakePoseB();
	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeImmutable(&SharedEmptyPose),
		FPoseValueBundleCoWRef::MakeImmutable(&SharedPoseB));

	CheckIsBlendOf(Output.Get(), RefPoseRootTranslation, PoseBRootTranslation);
	CHECK(SharedEmptyPose.IsEmpty());
	CHECK(GetRootTranslation(SharedPoseB).Equals(PoseBRootTranslation));
}

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.ImmutableEmptyInputsOutputAnEmptyPose", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	// Nothing to blend, the ref pose is left for a parent op to resolve
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	TestType Op;
	SetupBlend(Op);

	const FPoseValueBundleStack SharedEmptyPose = Fixture.MakeEmptyPose();
	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeImmutable(&SharedEmptyPose),
		FPoseValueBundleCoWRef::MakeImmutable(&SharedEmptyPose));

	CHECK(Output.Get().IsEmpty());
	CHECK(SharedEmptyPose.IsEmpty());
}

TEMPLATE_TEST_CASE("UAFBlendTwoAnimOps.BlendingCachedPosesDoesNotWriteToTheCache", "[UAF][UAFAnimNode][unit][MustPass]", FUAFBlendTwoAnimOp, FUAFBlendTwoPerValueAnimOp)
{
	// Both inputs come from the cache so neither is mutable. The empty one is initialized and receives the blend
	// result, which must happen in a copy: a later read of the cached ref pose has to get the ref pose again, not
	// the result of the first blend
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	Fixture.CachePose("RefPose", Fixture.MakeEmptyPose());
	Fixture.CachePose("PoseB", Fixture.MakePoseB());

	TestType FirstBlendOp;
	SetupBlend(FirstBlendOp);
	Fixture.PushCachedPose("RefPose");
	Fixture.PushCachedPose("PoseB");
	const FPoseValueBundleCoWRef FirstOutput = Fixture.Blend(FirstBlendOp);

	CheckIsBlendOf(FirstOutput.Get(), RefPoseRootTranslation, PoseBRootTranslation);
	CHECK(Fixture.GetCachedPose("RefPose").IsEmpty());
	CHECK(GetRootTranslation(Fixture.GetCachedPose("PoseB")).Equals(PoseBRootTranslation));
	CHECK(&FirstOutput.Get() != &Fixture.GetCachedPose("RefPose"));
	CHECK(&FirstOutput.Get() != &Fixture.GetCachedPose("PoseB"));

	// A second blend reading the same cache entries is not affected by the first
	TestType SecondBlendOp;
	SetupBlend(SecondBlendOp);
	Fixture.PushCachedPose("RefPose");
	Fixture.PushCachedPose("PoseB");
	const FPoseValueBundleCoWRef SecondOutput = Fixture.Blend(SecondBlendOp);

	CheckIsBlendOf(SecondOutput.Get(), RefPoseRootTranslation, PoseBRootTranslation);
	CheckIsBlendOf(FirstOutput.Get(), RefPoseRootTranslation, PoseBRootTranslation);
	CHECK(Fixture.GetCachedPose("RefPose").IsEmpty());
	CHECK(GetRootTranslation(Fixture.GetCachedPose("PoseB")).Equals(PoseBRootTranslation));
}

TEST_CASE("UAFBlendTwoAnimOps.ImmutableEmptyInputABlendsFromRefPoseThroughBlendMask", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// A blend mask routes the blend through the per-value weights instead of the uniform weight
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	const TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask = Fixture.MakeFullWeightBlendMask();
	FUAFBlendTwoPerValueAnimOp Op(BlendMask.Get(), EAlphaBlendOption::Linear);
	Op.SetLinearWeightB(BlendWeightB);

	const FPoseValueBundleStack SharedEmptyPose = Fixture.MakeEmptyPose();
	const FPoseValueBundleStack SharedPoseB = Fixture.MakePoseB();
	const FPoseValueBundleCoWRef Output = Fixture.Blend(Op,
		FPoseValueBundleCoWRef::MakeImmutable(&SharedEmptyPose),
		FPoseValueBundleCoWRef::MakeImmutable(&SharedPoseB));

	CheckIsBlendOf(Output.Get(), RefPoseRootTranslation, PoseBRootTranslation);
	CHECK(SharedEmptyPose.IsEmpty());
	CHECK(GetRootTranslation(SharedPoseB).Equals(PoseBRootTranslation));
}
