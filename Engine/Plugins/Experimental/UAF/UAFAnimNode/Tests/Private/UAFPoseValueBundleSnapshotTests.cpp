// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "Animation/Skeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFLoadPoseAnimOp.h"
#include "UAF/AnimOps/UAFStorePoseAnimOp.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>
#include <type_traits>

namespace UE::UAF::Tests
{
	namespace
	{
		// Detects whether FPoseValueBundle::AsConst() is callable for a given value category. Naming a
		// deleted overload inside decltype is a substitution failure, so the rvalue case selects false.
		template<typename RefType, typename = void>
		struct TPoseBundleHasAsConst : std::false_type {};

		template<typename RefType>
		struct TPoseBundleHasAsConst<RefType, std::void_t<decltype(FPoseValueBundle::AsConst(std::declval<RefType>()))>> : std::true_type {};

		// AsConst() returns a reference into the value the CoW reference points at, so binding it to a
		// temporary would leave it dangling once that temporary released the value it owned
		static_assert(TPoseBundleHasAsConst<const FPoseValueBundleCoWRef&>::value, "AsConst() must be callable on an lvalue CoW ref");
		static_assert(!TPoseBundleHasAsConst<FPoseValueBundleCoWRef&&>::value, "AsConst() must be deleted on an rvalue CoW ref");
	}

	// Builds a minimal transient skeleton/binding pair with one bone in the
	// everything set, and an evaluator wired to it. Rooted for the fixture's
	// lifetime; the binding is the only thing that keeps its schemas reachable.
	struct FPoseValueBundleSnapshotFixture
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
		TUniquePtr<FUAFAnimOpValueEvaluator> Evaluator;

		bool Setup()
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!Skeleton.IsValid())
			{
				return false;
			}

			{
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}

			Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!Binding.IsValid())
			{
				return false;
			}

			if (!Binding->SetSkeleton(Skeleton.Get()))
			{
				return false;
			}

			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!LabelBinding.IsValid())
			{
				return false;
			}

			return RebuildEvaluator();
		}

		// Constructs a fresh evaluator against the current binding. Used both for the initial
		// setup and after ResetAttributeSchemas to pick up the rebaked schema, matching how a
		// real evaluation pass always starts from GetOrAddAttributeSchema.
		bool RebuildEvaluator()
		{
			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		// The schema the evaluator is currently bound to
		const UUAFAttributeSchema* GetCurrentSchema() const
		{
			return Evaluator->GetActiveNamedSet().GetAttributeSchema();
		}
	};

	// Pushes a pose with its bone transforms initialized (so Store has something real to record).
	static void PushIdentityPose(FUAFAnimOpValueEvaluator& Evaluator)
	{
		FPoseValueBundleStack Bundle(Evaluator.GetActiveNamedSet());
		Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));
	}
}

TEST_CASE("FPoseValueBundleSnapshot.StoreThenLoad_RoundTripsWhileSchemaIsFresh", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());

	FPoseValueBundleSnapshotFixture Fixture;
	REQUIRE(Fixture.Setup());

	FPoseValueBundleSnapshot Snapshot;

	// Store: push a pose, pop it into the snapshot
	{
		FUAFStorePoseAnimOp StoreOp;
		StoreOp.SetPoseSnapshot(&Snapshot);

		PushIdentityPose(*Fixture.Evaluator);
		StoreOp.EvaluateValues(*Fixture.Evaluator);
	}

	CHECK_EQUAL(Fixture.Evaluator->GetEvaluationStack().Num(), 0);

	// Load: while nothing has rebaked, the snapshot should come back non-empty
	{
		FUAFLoadPoseAnimOp LoadOp;
		LoadOp.SetPoseSnapshot(&Snapshot);

		LoadOp.EvaluateValues(*Fixture.Evaluator);
	}

	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	const FPoseValueBundleCoWRef Loaded = Fixture.Evaluator->GetEvaluationStack().Pop();
	CHECK_EQUAL(Loaded.Get().IsEmpty(), false);
}

TEST_CASE("FPoseValueBundleSnapshot.Load_ReportsEmptyAfterBindingRebakes", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());

	FPoseValueBundleSnapshotFixture Fixture;
	REQUIRE(Fixture.Setup());

	FPoseValueBundleSnapshot Snapshot;

	// Store against the original schema
	{
		FUAFStorePoseAnimOp StoreOp;
		StoreOp.SetPoseSnapshot(&Snapshot);

		PushIdentityPose(*Fixture.Evaluator);
		StoreOp.EvaluateValues(*Fixture.Evaluator);
	}

	const UUAFAttributeSchema* SchemaBeforeRebake = Fixture.GetCurrentSchema();
	REQUIRE(SchemaBeforeRebake != nullptr);

	// ResetAttributeSchemas discards the binding's schema store -- the same thing
	// AddAttributeToSet/AddBoneToSet trigger via OnBindingsChanged when the bindings are edited.
	// Rebuild the evaluator afterward so it picks up the freshly rebaked schema, matching what a
	// real evaluation pass does every time it re-resolves its binding.
	Fixture.Binding->ResetAttributeSchemas();
	REQUIRE(Fixture.RebuildEvaluator());

	const UUAFAttributeSchema* SchemaAfterRebake = Fixture.GetCurrentSchema();
	REQUIRE(SchemaAfterRebake != nullptr);
	CHECK_FALSE(SchemaAfterRebake == SchemaBeforeRebake);

	// Load against the new schema: the pose we captured against the old one must be treated as
	// absent rather than handed back pointing into a schema we're no longer evaluating with
	{
		FUAFLoadPoseAnimOp LoadOp;
		LoadOp.SetPoseSnapshot(&Snapshot);

		LoadOp.EvaluateValues(*Fixture.Evaluator);
	}

	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	const FPoseValueBundleCoWRef Loaded = Fixture.Evaluator->GetEvaluationStack().Pop();
	CHECK_EQUAL(Loaded.Get().IsEmpty(), true);
}

TEST_CASE("FPoseValueBundleSnapshot.Load_ReportsEmptyWhenNothingHasBeenStored", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());

	FPoseValueBundleSnapshotFixture Fixture;
	REQUIRE(Fixture.Setup());

	// A freshly constructed FPoseValueBundleSnapshot has no schema at all (TWeakObjectPtr default-
	// constructs to unset). This must not be confused with "matches the current schema" just because
	// both resolve to null -- confirms the IsValid() guard in FPoseValueBundleSnapshot::GetPose.
	FPoseValueBundleSnapshot NeverStored;

	FUAFLoadPoseAnimOp LoadOp;
	LoadOp.SetPoseSnapshot(&NeverStored);
	LoadOp.EvaluateValues(*Fixture.Evaluator);

	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	const FPoseValueBundleCoWRef Loaded = Fixture.Evaluator->GetEvaluationStack().Pop();
	CHECK_EQUAL(Loaded.Get().IsEmpty(), true);
}
