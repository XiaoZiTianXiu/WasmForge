// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "Animation/Skeleton.h"
#include "EngineLogs.h"
#include "Misc/CString.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "Tests/WarnFilterScope.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFPopAndCachePoseAnimOp.h"
#include "UAF/AnimOps/UAFPushCachedPoseAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::PushCachedPose
{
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
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}

			Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!Binding->SetSkeleton(Skeleton.Get()))
			{
				return false;
			}

			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			return ResetEvaluator();
		}

		// Starts a new evaluation, which has no cached poses
		bool ResetEvaluator()
		{
			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		void CachePose(const FUAFCachedPoseKey& Key)
		{
			FPoseValueBundleStack Bundle(Evaluator->GetActiveNamedSet());
			Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
			Evaluator->GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));

			FUAFPopAndCachePoseAnimOp CacheOp;
			CacheOp.SetCachedPoseKey(Key);
			CacheOp.EvaluateValues(*Evaluator);
		}

		// Whether the op pushed the ref pose fallback, pops what it pushed
		bool PopIsRefPose()
		{
			REQUIRE(Evaluator->GetEvaluationStack().Num() == 1);
			const FPoseValueBundleCoWRef Pushed = Evaluator->GetEvaluationStack().Pop();
			return Pushed.Get().IsEmpty();
		}
	};

	// Keeps the LogAnimation messages containing the given text out of the log while in scope, expected ones would fail the Horde job
	// Every other message still reaches the log
	struct FScopedExpectedAnimationLog
	{
		explicit FScopedExpectedAnimationLog(const TCHAR* ExpectedText)
			: WarnFilterScope([ExpectedText](const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category)
			{
				return Category == LogAnimation.GetCategoryName() && FCString::Strstr(Message, ExpectedText) != nullptr;
			})
		{
		}

	private:
		FWarnFilterScope WarnFilterScope;
	};
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::PushCachedPose;

TEST_CASE("FUAFPushCachedPoseAnimOp.PushesCachedPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	Fixture.CachePose(FUAFCachedPoseKey::FromName("TestCachedPose"));

	FUAFPushCachedPoseAnimOp PushOp;
	PushOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName("TestCachedPose"));
	PushOp.EvaluateValues(*Fixture.Evaluator);

	CHECK_FALSE(Fixture.PopIsRefPose());
}

TEST_CASE("FUAFPushCachedPoseAnimOp.MissingCachedPosePushesRefPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// A pose nothing cached, e.g. from a pruned cache only layer -> the ref pose, however many evaluations it stays missing
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FScopedExpectedAnimationLog ExpectedLog(TEXT("No pose is cached under"));

	FUAFPushCachedPoseAnimOp PushOp;
	PushOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName("TestCachedPose"));

	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK(Fixture.PopIsRefPose());

	REQUIRE(Fixture.ResetEvaluator());
	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK(Fixture.PopIsRefPose());
}

TEST_CASE("FUAFPushCachedPoseAnimOp.CachedPoseMissingAgainPushesRefPoseAgain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// A pose that goes missing, is cached again, then goes missing again -> the ref pose each time it is missing
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FScopedExpectedAnimationLog ExpectedLog(TEXT("No pose is cached under"));

	FUAFPushCachedPoseAnimOp PushOp;
	PushOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName("TestCachedPose"));

	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK(Fixture.PopIsRefPose());

	REQUIRE(Fixture.ResetEvaluator());
	Fixture.CachePose(FUAFCachedPoseKey::FromName("TestCachedPose"));
	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK_FALSE(Fixture.PopIsRefPose());

	REQUIRE(Fixture.ResetEvaluator());
	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK(Fixture.PopIsRefPose());
}

TEST_CASE("FUAFPushCachedPoseAnimOp.UnsetNamePushesRefPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// No cached pose name -> the ref pose
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFPushCachedPoseAnimOp PushOp;
	PushOp.EvaluateValues(*Fixture.Evaluator);

	CHECK(Fixture.PopIsRefPose());
}

TEST_CASE("FUAFPushCachedPoseAnimOp.PrivateKeyPushesCachedPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// Only the same owner and index find a privately cached pose, the debug name is not part of the key
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FScopedExpectedAnimationLog ExpectedLog(TEXT("No pose is cached under"));

	int32 Owner = 0;
	int32 OtherOwner = 0;
	Fixture.CachePose(FUAFCachedPoseKey::Private(&Owner, 1, "Writer"));

	FUAFPushCachedPoseAnimOp PushOp;
	PushOp.SetCachedPoseKey(FUAFCachedPoseKey::Private(&Owner, 1, "Reader"));
	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK_FALSE(Fixture.PopIsRefPose());

	PushOp.SetCachedPoseKey(FUAFCachedPoseKey::Private(&Owner, 2));
	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK(Fixture.PopIsRefPose());

	PushOp.SetCachedPoseKey(FUAFCachedPoseKey::Private(&OtherOwner, 1));
	PushOp.EvaluateValues(*Fixture.Evaluator);
	CHECK(Fixture.PopIsRefPose());
}

TEST_CASE("FUAFCachedPoseKey.Identity", "[UAF][UAFAnimNode][unit][MustPass]")
{
	int32 Owner = 0;

	CHECK_FALSE(FUAFCachedPoseKey().IsValid());
	CHECK(FUAFCachedPoseKey::FromName("Pose").IsValid());
	CHECK(FUAFCachedPoseKey::Private(&Owner, 0).IsValid());

	CHECK(FUAFCachedPoseKey::FromName("Pose") == FUAFCachedPoseKey::FromName("Pose"));
	CHECK(FUAFCachedPoseKey::FromName("Pose") != FUAFCachedPoseKey::FromName("Other"));
	CHECK(FUAFCachedPoseKey::FromName("Pose") != FUAFCachedPoseKey::Private(&Owner, 0, "Pose"));
	CHECK(FUAFCachedPoseKey::Private(&Owner, 0) != FUAFCachedPoseKey::Private(&Owner, 1));
	CHECK(FUAFCachedPoseKey::Private(&Owner, 0, "A") == FUAFCachedPoseKey::Private(&Owner, 0, "B"));
	CHECK(GetTypeHash(FUAFCachedPoseKey::Private(&Owner, 0, "A")) == GetTypeHash(FUAFCachedPoseKey::Private(&Owner, 0, "B")));
}
