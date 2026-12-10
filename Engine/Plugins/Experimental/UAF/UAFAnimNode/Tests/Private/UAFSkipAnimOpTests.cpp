// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "UAFAnimNodeTests.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOpCore/UAFInstancedAnimOpList.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"
#include "UAF/AnimOps/UAFPopPoseAnimOp.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// FUAFAnimGraphUpdateContext::GetNumAnimOps
// ---------------------------------------------------------------------------

namespace UE::UAF::SkipAnimOpTests
{
	// What a node saw during its PreUpdate and its PostUpdate
	struct FAnimOpCountVisit
	{
		int32 NodeId = 0;
		int32 NumAnimOpsAtPreUpdate = INDEX_NONE;
		int32 NumAnimOpsAtPostUpdate = INDEX_NONE;
	};

	struct FAnimOpCountTrace
	{
		TArray<FAnimOpCountVisit> Visits;

		[[nodiscard]] FAnimOpCountVisit* FindVisit(int32 NodeId)
		{
			return Visits.FindByPredicate([NodeId](const FAnimOpCountVisit& Visit) { return Visit.NodeId == NodeId; });
		}
	};

	// A node that records the AnimOp count it reads in its PreUpdate and in its PostUpdate
	class FAnimOpCountTestNode : public FUAFAnimNode
	{
	public:
		FAnimOpCountTestNode(FUAFAnimGraphUpdateContext& Context, int32 InNodeId, FAnimOpCountTrace& InTrace)
			: FUAFAnimNode(Context)
			, NodeId(InNodeId)
			, Trace(&InTrace)
		{
			InitializeAs<FAnimOpCountTestNode>(Context);

			SetPreAnimOp(&PreOp);
			SetPostAnimOp(&PostOp);
		}

		// Adds a child. The PostAnimOp consumes every child
		void TestAddChild(const FUAFAnimNodePtr& Child)
		{
			AddChild(Child);

			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());
		}

		void TestClearPreAnimOp()
		{
			SetPreAnimOp(nullptr);
		}

		Tests::FUAFDummyPreAnimOp PreOp;
		Tests::FUAFDummyPostAnimOp PostOp;

		int32 NodeId = 0;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Trace->Visits.Add({ NodeId, Context.GetNumAnimOps() });
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (FAnimOpCountVisit* Visit = Trace->FindVisit(NodeId))
			{
				Visit->NumAnimOpsAtPostUpdate = Context.GetNumAnimOps();
			}
		}

	private:
		FAnimOpCountTrace* Trace = nullptr;
	};
}

TEST_CASE("UpdateContext.GetNumAnimOpsGivesTheIndexOfTheNextAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SkipAnimOpTests;

	// Root [ A [ A1, A2 ], B ]. A node reads the index of its PreAnimOp in its PreUpdate, and the index of its
	// PostAnimOp in its PostUpdate
	FUAFAnimNodeReferenceCollector GCReferences;
	FAnimOpCountTrace Trace;
	FUAFAnimNodePtr Root;
	TArray<FAnimOpCountTestNode*> Nodes;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		// Outside of a traversal there is no list
		CHECK_EQUAL(Context.GetNumAnimOps(), 0);

		FUAFAnimNodePtr APtr, A1Ptr, A2Ptr, BPtr;
		Root = MakeAnimNode<FAnimOpCountTestNode>(Context, 0, Trace);
		APtr = MakeAnimNode<FAnimOpCountTestNode>(Context, 1, Trace);
		A1Ptr = MakeAnimNode<FAnimOpCountTestNode>(Context, 2, Trace);
		A2Ptr = MakeAnimNode<FAnimOpCountTestNode>(Context, 3, Trace);
		BPtr = MakeAnimNode<FAnimOpCountTestNode>(Context, 4, Trace);

		for (const FUAFAnimNodePtr& Node : { Root, APtr, A1Ptr, A2Ptr, BPtr })
		{
			Nodes.Add(static_cast<FAnimOpCountTestNode*>(Node.GetReference()));
		}

		// One node without a PreAnimOp, so the next PreAnimOp moves down
		Nodes[2]->TestClearPreAnimOp();

		Nodes[1]->TestAddChild(A1Ptr);
		Nodes[1]->TestAddChild(A2Ptr);
		Nodes[0]->TestAddChild(APtr);
		Nodes[0]->TestAddChild(BPtr);
	}

	TArray<FUAFAnimOp*> AnimOps;
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.033f);
		AnimOps = UpdateGraph(Context, *Root);
	}

	for (const FAnimOpCountTestNode* Node : Nodes)
	{
		CAPTURE(Node->NodeId);

		const FAnimOpCountVisit* Visit = Trace.FindVisit(Node->NodeId);
		REQUIRE(Visit != nullptr);

		const int32 PreIndex = AnimOps.IndexOfByKey(&Node->PreOp);
		if (PreIndex != INDEX_NONE)
		{
			CHECK_EQUAL(Visit->NumAnimOpsAtPreUpdate, PreIndex);
		}

		CHECK_EQUAL(Visit->NumAnimOpsAtPostUpdate, AnimOps.IndexOfByKey(&Node->PostOp));
	}

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
		CHECK_EQUAL(Context.GetNumAnimOps(), 0);

		Nodes.Reset();
		Root = nullptr;
	}
}

// ---------------------------------------------------------------------------
// FUAFSkipAnimOp in the top-level evaluation loops
// ---------------------------------------------------------------------------

namespace UE::UAF::SkipAnimOpTests
{
	static const FName ValueAttributeName(TEXT("Value"));

	// Pushes a pose that carries a known value
	struct FTestPoseAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestPoseAnimOp)

		explicit FTestPoseAnimOp(float InValue)
			: FUAFAnimOp(0, 1)
			, Value(InValue)
		{
			InitializeAs<FTestPoseAnimOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			FPoseValueBundleStack Bundle(Evaluator.GetActiveNamedSet());
			Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));

			FPoseValueBundle& Pose = FPoseValueBundle::AsMutable(*Evaluator.GetEvaluationStack().PeekMutable());
			if (TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves())
			{
				const FAttributeSetIndex Index = FloatCurves->GetTypedSet().FindIndex(ValueAttributeName);
				if (Index.IsValid())
				{
					FloatCurves->SetValue(Index, FFloatAnimationAttribute{ Value });
				}
			}
		}

		float Value = 0.0f;
	};

	// Counts its notify evaluations
	struct FTestNotifyCountAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestNotifyCountAnimOp)

		FTestNotifyCountAnimOp()
			: FUAFAnimOp(0, 0)
		{
			InitializeAs<FTestNotifyCountAnimOp>();
		}

		virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& /*Evaluator*/) override
		{
			++NumEvaluations;
		}

		int32 NumEvaluations = 0;
	};

	// A value evaluator over a one bone skeleton that carries the Value attribute
	struct FValueEvaluatorFixture
	{
		TStrongObjectPtr<UAbstractSkeletonSetCollection> SetCollection;
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
		TUniquePtr<FUAFAnimOpValueEvaluator> Evaluator;

		bool Setup()
		{
			SetCollection.Reset(NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), NAME_None, RF_Transient));
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));

			{
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}

			Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			Binding->SetSetCollection(SetCollection.Get());
			if (!Binding->SetSkeleton(Skeleton.Get()))
			{
				return false;
			}

			Binding->AddBoneToSet(TEXT("Root"), FUAFSetGuid());
			Binding->AddAttributeToSet(ValueAttributeName, FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid());

			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));

			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		// Runs the AnimOps through the loop that EvaluateValues uses, and returns the Value attribute of the only
		// pose they leave
		TOptional<float> Evaluate(const TArray<FUAFAnimOp*>& AnimOps)
		{
			EvaluateAnimOpValues(*Evaluator, AnimOps);

			REQUIRE(Evaluator->GetEvaluationStack().Num() == 1);
			const FPoseValueBundleCoWRef Result = Evaluator->GetEvaluationStack().Pop();
			const FPoseValueBundle& Pose = Result.Get();
			if (Pose.IsEmpty())
			{
				return TOptional<float>();
			}

			const TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves();
			REQUIRE(FloatCurves != nullptr);

			const FAttributeSetIndex Index = FloatCurves->GetTypedSet().FindIndex(ValueAttributeName);
			REQUIRE(Index.IsValid());

			return FloatCurves->GetValue(Index).Value;
		}
	};
}

namespace UE::UAF::SkipAnimOpTests
{
	// Writes the count without the setter, which refuses a negative value. Only corrupt data can hold one
	static void SetRawNumAnimOpsToSkip(FUAFSkipAnimOp& SkipAnimOp, int32 NumAnimOpsToSkip)
	{
		const FIntProperty* Property = CastField<FIntProperty>(FUAFSkipAnimOp::StaticStruct()->FindPropertyByName(TEXT("NumAnimOpsToSkip")));
		REQUIRE(Property != nullptr);
		Property->SetPropertyValue_InContainer(&SkipAnimOp, NumAnimOpsToSkip);
	}

	// Returns the AnimOps that ForEachExecutedAnimOp visits, in order
	static TArray<const FUAFAnimOp*> GetExecutedAnimOps(TConstArrayView<FUAFAnimOp*> AnimOps)
	{
		TArray<const FUAFAnimOp*> Result;
		ForEachExecutedAnimOp(AnimOps, [&Result](FUAFAnimOp& AnimOp)
		{
			Result.Add(&AnimOp);
		});
		return Result;
	}
}

TEST_CASE("FUAFSkipAnimOp.JumpsInEvaluateValues", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SkipAnimOpTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	// [ Skip(2), Pose 1, Pose 2, Pose 3 ]: only the pose that carries 3 runs
	FTestPoseAnimOp FirstPose(1.0f);
	FTestPoseAnimOp SecondPose(2.0f);
	FTestPoseAnimOp ThirdPose(3.0f);
	FUAFSkipAnimOp SkipAnimOp;
	SkipAnimOp.SetNumAnimOpsToSkip(2);

	const TOptional<float> Value = Evaluator.Evaluate({ &SkipAnimOp, &FirstPose, &SecondPose, &ThirdPose });
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 3.0f));

	// A count of 0 jumps over nothing: [ Skip(0), Pose 1 ]
	SkipAnimOp.SetNumAnimOpsToSkip(0);
	const TOptional<float> NoJumpValue = Evaluator.Evaluate({ &SkipAnimOp, &FirstPose });
	REQUIRE(NoJumpValue.IsSet());
	CHECK(FMath::IsNearlyEqual(*NoJumpValue, 1.0f));

	// A jump past the end ends the evaluation: [ Pose 2, Skip(5), Pose 3 ]
	SkipAnimOp.SetNumAnimOpsToSkip(5);
	const TOptional<float> EndValue = Evaluator.Evaluate({ &SecondPose, &SkipAnimOp, &ThirdPose });
	REQUIRE(EndValue.IsSet());
	CHECK(FMath::IsNearlyEqual(*EndValue, 2.0f));
}

TEST_CASE("FUAFSkipAnimOp.JumpsInEvaluateNotifies", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SkipAnimOpTests;

	// [ Notify A, Skip(1), Notify B, Notify C ]: B does not fire
	FTestNotifyCountAnimOp NotifyA;
	FTestNotifyCountAnimOp NotifyB;
	FTestNotifyCountAnimOp NotifyC;
	FUAFSkipAnimOp SkipAnimOp;
	SkipAnimOp.SetNumAnimOpsToSkip(1);

	FUAFNotifyEvaluationResult Result;
	EvaluateNotifies(nullptr, { &NotifyA, &SkipAnimOp, &NotifyB, &NotifyC }, Result);

	CHECK_EQUAL(NotifyA.NumEvaluations, 1);
	CHECK_EQUAL(NotifyB.NumEvaluations, 0);
	CHECK_EQUAL(NotifyC.NumEvaluations, 1);
}

TEST_CASE("FUAFSkipAnimOp.ClampsACorruptCount", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SkipAnimOpTests;

	FUAFPopPoseAnimOp FirstAnimOp;
	FUAFPopPoseAnimOp SecondAnimOp;
	FUAFSkipAnimOp SkipAnimOp;
	FUAFAnimOp* AnimOps[3] = { &SkipAnimOp, &FirstAnimOp, &SecondAnimOp };

	// A count far past the end ends the walk, and the index does not overflow
	SkipAnimOp.SetNumAnimOpsToSkip(MAX_int32);
	CHECK(GetExecutedAnimOps(AnimOps).IsEmpty());

	// A negative count jumps over nothing, rather than backward
	SetRawNumAnimOpsToSkip(SkipAnimOp, -5);
	const TArray<const FUAFAnimOp*> ExecutedAnimOps = GetExecutedAnimOps(AnimOps);
	REQUIRE(ExecutedAnimOps.Num() == 2);
	CHECK(ExecutedAnimOps[0] == &FirstAnimOp);
	CHECK(ExecutedAnimOps[1] == &SecondAnimOp);
}

TEST_CASE("FUAFInstancedAnimOpList.KeepsASkipOnTheSameAnimOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// [ Skip(1), View{ A, B }, C ] flattens to [ Skip(2), A, B, C ]. Both lists run only C
	FUAFPopPoseAnimOp FirstAnimOp;
	FUAFDuplicatePoseAnimOp SecondAnimOp;
	FUAFPopPoseAnimOp LastAnimOp;

	FUAFAnimOp* ViewAnimOps[2] = { &FirstAnimOp, &SecondAnimOp };
	FUAFAnimOpArrayView View = FUAFAnimOpArrayView::Make(ViewAnimOps);

	FUAFSkipAnimOp SkipAnimOp;
	SkipAnimOp.SetNumAnimOpsToSkip(1);

	TArray<FUAFAnimOp*> TopLevelAnimOps;
	TopLevelAnimOps.Add(&SkipAnimOp);
	TopLevelAnimOps.Add(&View);
	TopLevelAnimOps.Add(&LastAnimOp);

	const FUAFInstancedAnimOpList List(TopLevelAnimOps);

	REQUIRE(List.AnimOps.Num() == 4);
	REQUIRE(List.AnimOps[0].GetScriptStruct() == FUAFSkipAnimOp::StaticStruct());
	CHECK_EQUAL(List.AnimOps[0].Get<FUAFSkipAnimOp>().GetNumAnimOpsToSkip(), 2);
	CHECK(List.AnimOps[1].GetScriptStruct() == FUAFPopPoseAnimOp::StaticStruct());
	CHECK(List.AnimOps[2].GetScriptStruct() == FUAFDuplicatePoseAnimOp::StaticStruct());
	CHECK(List.AnimOps[3].GetScriptStruct() == FUAFPopPoseAnimOp::StaticStruct());
}

TEST_CASE("FUAFInstancedAnimOpList.ClampsACorruptCount", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SkipAnimOpTests;

	// [ Skip, View{ A, B }, C ] flattens to [ Skip, A, B, C ]
	FUAFPopPoseAnimOp FirstAnimOp;
	FUAFDuplicatePoseAnimOp SecondAnimOp;
	FUAFPopPoseAnimOp LastAnimOp;

	FUAFAnimOp* ViewAnimOps[2] = { &FirstAnimOp, &SecondAnimOp };
	FUAFAnimOpArrayView View = FUAFAnimOpArrayView::Make(ViewAnimOps);

	FUAFSkipAnimOp SkipAnimOp;

	TArray<FUAFAnimOp*> TopLevelAnimOps;
	TopLevelAnimOps.Add(&SkipAnimOp);
	TopLevelAnimOps.Add(&View);
	TopLevelAnimOps.Add(&LastAnimOp);

	// A count far past the end maps to the end of the flat list
	SkipAnimOp.SetNumAnimOpsToSkip(MAX_int32);
	{
		const FUAFInstancedAnimOpList List(TopLevelAnimOps);
		REQUIRE(List.AnimOps.Num() == 4);
		CHECK_EQUAL(List.AnimOps[0].Get<FUAFSkipAnimOp>().GetNumAnimOpsToSkip(), 3);
	}

	// A negative count jumps over nothing
	SetRawNumAnimOpsToSkip(SkipAnimOp, -5);
	{
		const FUAFInstancedAnimOpList List(TopLevelAnimOps);
		REQUIRE(List.AnimOps.Num() == 4);
		CHECK_EQUAL(List.AnimOps[0].Get<FUAFSkipAnimOp>().GetNumAnimOpsToSkip(), 0);
	}
}

TEST_CASE("FUAFInstancedAnimOpList.ANestedSkipJumpsOverNothing", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// [ View{ Skip(1), A }, B ] flattens to [ Skip, A, B ]. The skip of the view is not a top-level AnimOp, so in the
	// flat list it must not jump over A
	FUAFSkipAnimOp NestedSkipAnimOp;
	NestedSkipAnimOp.SetNumAnimOpsToSkip(1);
	FUAFPopPoseAnimOp FirstAnimOp;
	FUAFPopPoseAnimOp LastAnimOp;

	FUAFAnimOp* ViewAnimOps[2] = { &NestedSkipAnimOp, &FirstAnimOp };
	FUAFAnimOpArrayView View = FUAFAnimOpArrayView::Make(ViewAnimOps);

	TArray<FUAFAnimOp*> TopLevelAnimOps;
	TopLevelAnimOps.Add(&View);
	TopLevelAnimOps.Add(&LastAnimOp);

	const FUAFInstancedAnimOpList List(TopLevelAnimOps);

	REQUIRE(List.AnimOps.Num() == 3);
	REQUIRE(List.AnimOps[0].GetScriptStruct() == FUAFSkipAnimOp::StaticStruct());
	CHECK_EQUAL(List.AnimOps[0].Get<FUAFSkipAnimOp>().GetNumAnimOpsToSkip(), 0);
}
