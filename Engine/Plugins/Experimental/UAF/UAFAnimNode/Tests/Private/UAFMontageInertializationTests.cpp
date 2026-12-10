// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "Animation/Skeleton.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFInertialBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFReadPoseFromSnapshotNode.h"
#include "UAF/AnimNodes/Montage/UAFAnimNodeMontageTypes.h"
#include "UAF/AnimNodes/Montage/UAFMontageBlendTransitionNode.h"
#include "UAF/AnimNodes/Montage/UAFMontageInertialTransitionNode.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFRollingPoseBufferAnimOp.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::MontageInertialization
{
	const FVector RootTranslationA(10.0, 0.0, 0.0);
	const FVector RootTranslationB(0.0, 20.0, 0.0);
	const FVector RootTranslationC(0.0, 0.0, 30.0);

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

			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		FPoseValueBundleStack MakePose(const FVector& RootTranslation) const
		{
			FPoseValueBundleStack Pose(Evaluator->GetActiveNamedSet());
			Pose.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
			REQUIRE(BoneTransforms != nullptr);
			REQUIRE(BoneTransforms->Num() == 1);

			FBoneTransformAnimationAttribute RootTransform;
			RootTransform.Value = FTransform(RootTranslation);
			BoneTransforms->SetValue(FAttributeSetIndex(0), RootTransform);
			return Pose;
		}

		void PushPose(const FVector& RootTranslation)
		{
			Evaluator->GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MakePose(RootTranslation)));
		}

		const UUAFAttributeSchema* GetSchema() const
		{
			return Evaluator->GetActiveNamedSet().GetAttributeSchema().Get();
		}

		// Reads a snapshot back the way a load pose op would for this evaluation
		FVector GetRootTranslation(const FPoseValueBundleSnapshot& Snapshot) const
		{
			const FPoseValueBundle* Pose = Snapshot.GetPose(GetSchema());
			REQUIRE(Pose != nullptr);
			return GetRootTranslation(*Pose);
		}

		static FVector GetRootTranslation(const FPoseValueBundle& Pose)
		{
			const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
			REQUIRE(BoneTransforms != nullptr);
			return BoneTransforms->GetValue(FAttributeSetIndex(0)).Value.GetTranslation();
		}
	};

	// Owns what UpdateGraph needs. Every update and every graph edit runs inside its own context,
	// since destroying a context is what releases the nodes queued for destruction.
	struct FGraphFixture
	{
		UObject* HostObject = nullptr;
		FUAFAssetInstance* VariablesOwner = nullptr;
		FUAFAnimNodeReferenceCollector GCReferences;

		FUAFAnimGraphUpdateContext MakeContext(float DeltaTime)
		{
			return FUAFAnimGraphUpdateContext(HostObject, VariablesOwner, GCReferences, DeltaTime);
		}

		void Update(FUAFAnimNode& Root, float DeltaTime)
		{
			FUAFAnimGraphUpdateContext Context = MakeContext(DeltaTime);
			UpdateGraph(Context, Root);
		}
	};

	FUAFMontageInertialTransitionNode& AsInertialTransition(const FUAFAnimNodePtr& Node)
	{
		FUAFMontageInertialTransitionNode* Transition = Cast<FUAFMontageInertialTransitionNode>(Node);
		REQUIRE(Transition != nullptr);
		return *Transition;
	}

	// Calls SetHistory, which is only open to subclasses
	class FInertialBlendTransitionWithHistory : public FUAFInertialBlendTransitionNode
	{
	public:
		FInertialBlendTransitionWithHistory(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget,
			const FPoseValueBundleSnapshot& InPrevSource, const FPoseValueBundleSnapshot* InPrevTarget)
			: FUAFInertialBlendTransitionNode(Context, InSource, InTarget, /*InDuration*/ 1.0f)
		{
			SetHistory(InPrevSource, InPrevTarget, /*InPoseDeltaTime*/ 0.033f);
		}
	};

	// Updates the transition once and evaluates its post op on the given current source and target poses
	FVector EvaluateFirstUpdate(FEvaluatorFixture& Fixture, FGraphFixture& Graph, FUAFAnimNode& Transition, const FVector& SourceTranslation, const FVector& TargetTranslation)
	{
		Graph.Update(Transition, 0.033f);
		REQUIRE(Transition.GetPostAnimOp() != nullptr);
		Fixture.PushPose(SourceTranslation);
		Fixture.PushPose(TargetTranslation);
		Transition.GetPostAnimOp()->EvaluateValues(*Fixture.Evaluator);

		REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
		return FEvaluatorFixture::GetRootTranslation(Fixture.Evaluator->GetEvaluationStack().Pop().Get());
	}
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::MontageInertialization;

TEST_CASE("FUAFRollingPoseBufferAnimOp.RecordsTopPoseWithoutConsumingIt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFRollingPoseBuffer Buffer;
	FUAFRollingPoseBufferAnimOp RecordOp;
	RecordOp.SetPoseBuffer(&Buffer);
	RecordOp.SetDeltaTime(0.033f);

	CHECK(Buffer.Num() == 0);
	CHECK(Buffer.GetRecordedPose(0) == nullptr);

	Fixture.PushPose(RootTranslationA);
	RecordOp.EvaluateValues(*Fixture.Evaluator);

	// The slot output still has to reach whatever sits above the slot
	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	CHECK(FEvaluatorFixture::GetRootTranslation(Fixture.Evaluator->GetEvaluationStack().Pop().Get()).Equals(RootTranslationA));

	REQUIRE(Buffer.Num() == 1);
	const FUAFRecordedPose* Newest = Buffer.GetRecordedPose(0);
	REQUIRE(Newest != nullptr);
	CHECK(Fixture.GetRootTranslation(Newest->Pose).Equals(RootTranslationA));
	CHECK(Newest->DeltaTime == 0.033f);
	CHECK(Buffer.GetRecordedPose(1) == nullptr);
}

TEST_CASE("FUAFRollingPoseBufferAnimOp.KeepsTheMostRecentPosesWithTheirDeltaTimes", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFRollingPoseBuffer Buffer(/*InCapacity*/ 4);
	FUAFRollingPoseBufferAnimOp RecordOp;
	RecordOp.SetPoseBuffer(&Buffer);

	// Five recordings into four entries, so the buffer wraps once and the oldest is replaced
	const FVector RootTranslations[] = { RootTranslationA, RootTranslationB, RootTranslationC, RootTranslationA + RootTranslationB, RootTranslationB + RootTranslationC };
	const float DeltaTimes[] = { 0.01f, 0.02f, 0.03f, 0.04f, 0.05f };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(RootTranslations); ++Index)
	{
		RecordOp.SetDeltaTime(DeltaTimes[Index]);
		Fixture.PushPose(RootTranslations[Index]);
		RecordOp.EvaluateValues(*Fixture.Evaluator);
		const FPoseValueBundleCoWRef SlotOutput = Fixture.Evaluator->GetEvaluationStack().Pop();
	}

	REQUIRE(Buffer.Num() == 4);
	for (int32 FramesAgo = 0; FramesAgo < 4; ++FramesAgo)
	{
		const int32 RecordingIndex = UE_ARRAY_COUNT(RootTranslations) - 1 - FramesAgo;
		const FUAFRecordedPose* Recording = Buffer.GetRecordedPose(FramesAgo);
		REQUIRE(Recording != nullptr);
		CHECK(Fixture.GetRootTranslation(Recording->Pose).Equals(RootTranslations[RecordingIndex]));
		CHECK(Recording->DeltaTime == DeltaTimes[RecordingIndex]);
	}

	CHECK(Buffer.GetRecordedPose() == Buffer.GetRecordedPose(0));
	CHECK(Buffer.GetRecordedPose(4) == nullptr);
	CHECK(Buffer.GetRecordedPose(-1) == nullptr);
}

TEST_CASE("FUAFRollingPoseBuffer.CapacityRoundsUpToAPowerOfTwo", "[UAF][UAFAnimNode][unit][MustPass]")
{
	CHECK(FUAFRollingPoseBuffer(/*InCapacity*/ 1).GetCapacity() == 1);
	CHECK(FUAFRollingPoseBuffer(/*InCapacity*/ 2).GetCapacity() == 2);
	CHECK(FUAFRollingPoseBuffer(/*InCapacity*/ 3).GetCapacity() == 4);
}

TEST_CASE("FUAFRollingPoseBuffer.SetCapacityDiscardsRecordings", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFRollingPoseBuffer Buffer;
	CHECK(Buffer.GetCapacity() == 2);

	Buffer.Record(Fixture.MakePose(RootTranslationA), 0.033f);
	REQUIRE(Buffer.Num() == 1);

	Buffer.SetCapacity(4);
	CHECK(Buffer.GetCapacity() == 4);
	CHECK(Buffer.Num() == 0);
	CHECK(Buffer.GetRecordedPose(0) == nullptr);

	Buffer.Record(Fixture.MakePose(RootTranslationB), 0.033f);
	Buffer.Reset();
	CHECK(Buffer.Num() == 0);
	CHECK(Buffer.GetCapacity() == 4);
}

TEST_CASE("FUAFReadPoseFromSnapshotNode.PushesItsOwnSnapshot", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());
	FGraphFixture Graph;

	FUAFAnimNodePtr ReadPoseNode;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);

		// The snapshot goes out of scope before the node evaluates, so the node has to hold a copy
		const FPoseValueBundleSnapshot Snapshot(Fixture.MakePose(RootTranslationA));
		ReadPoseNode = MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, Snapshot);
	}

	FUAFAnimOp* ReadPoseOp = ReadPoseNode->GetPostAnimOp();
	REQUIRE(ReadPoseOp != nullptr);
	ReadPoseOp->EvaluateValues(*Fixture.Evaluator);

	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	CHECK(FEvaluatorFixture::GetRootTranslation(Fixture.Evaluator->GetEvaluationStack().Pop().Get()).Equals(RootTranslationA));

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		ReadPoseNode = nullptr;
	}
}

TEST_CASE("FUAFMontageInertialTransitionNode.StartsFromTheRecordedSource", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());
	FGraphFixture Graph;

	FUAFAnimNodePtr Transition;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Transition = MakeAnimNode<FUAFMontageInertialTransitionNode>(Context,
			MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, FPoseValueBundleSnapshot(Fixture.MakePose(RootTranslationB))),
			MakeAnimNode<FUAFNullPoseNode>(Context),
			FPoseValueBundleSnapshot(Fixture.MakePose(RootTranslationA)), /*InDuration*/ 1.0f, /*InPoseDeltaTime*/ 0.033f);
	}

	FUAFMontageInertialTransitionNode& InertialTransition = AsInertialTransition(Transition);

	// Both source poses already exist, so the first update inertializes instead of freezing on the source while recording it
	Graph.Update(*Transition, 0.033f);
	REQUIRE(InertialTransition.GetPostAnimOp() != nullptr);
	Fixture.PushPose(RootTranslationB);
	Fixture.PushPose(RootTranslationC);
	InertialTransition.GetPostAnimOp()->EvaluateValues(*Fixture.Evaluator);

	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	const FVector OutputTranslation = FEvaluatorFixture::GetRootTranslation(Fixture.Evaluator->GetEvaluationStack().Pop().Get());
	CHECK_FALSE(OutputTranslation.Equals(RootTranslationB));
	CHECK_FALSE(OutputTranslation.Equals(RootTranslationC));

	// The target is shown at full weight under the decaying offset, not cross-faded in
	CHECK(InertialTransition.GetChildBlendWeight(/*Source*/ 0) == 0.0f);
	CHECK(InertialTransition.GetChildBlendWeight(/*Target*/ 1) == 1.0f);

	CHECK(InertialTransition.GetMontageTransitionState() == EUAFMontageTransitionState::BlendActive);
	CHECK_FALSE(InertialTransition.IsAdditive());

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Transition = nullptr;
	}
}

TEST_CASE("FUAFMontageInertialTransitionNode.DropsTheSourceAfterItsFirstUpdate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());
	FGraphFixture Graph;

	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Target;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Target = MakeAnimNode<FUAFNullPoseNode>(Context);
		Transition = MakeAnimNode<FUAFMontageInertialTransitionNode>(Context,
			MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, FPoseValueBundleSnapshot(Fixture.MakePose(RootTranslationB))), Target,
			FPoseValueBundleSnapshot(Fixture.MakePose(RootTranslationA)), /*InDuration*/ 1.0f, /*InPoseDeltaTime*/ 0.033f);
	}

	FUAFMontageInertialTransitionNode& InertialTransition = AsInertialTransition(Transition);

	// The first update still pops the recorded source to capture it
	Graph.Update(*Transition, 0.033f);
	CHECK(InertialTransition.GetSource().IsValid());
	REQUIRE(InertialTransition.GetPostAnimOp() != nullptr);
	Fixture.PushPose(RootTranslationB);
	Fixture.PushPose(RootTranslationC);
	InertialTransition.GetPostAnimOp()->EvaluateValues(*Fixture.Evaluator);
	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	const FPoseValueBundleCoWRef FirstOutput = Fixture.Evaluator->GetEvaluationStack().Pop();

	// From then on only the target is evaluated
	Graph.Update(*Transition, 0.033f);
	CHECK_FALSE(InertialTransition.GetSource().IsValid());
	REQUIRE(InertialTransition.GetPostAnimOp() != nullptr);
	Fixture.PushPose(RootTranslationC);
	InertialTransition.GetPostAnimOp()->EvaluateValues(*Fixture.Evaluator);
	REQUIRE(Fixture.Evaluator->GetEvaluationStack().Num() == 1);
	const FPoseValueBundleCoWRef SecondOutput = Fixture.Evaluator->GetEvaluationStack().Pop();

	CHECK(InertialTransition.GetTarget() == Target);
	CHECK_FALSE(InertialTransition.IsComplete());

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Target = nullptr;
		Transition = nullptr;
	}
}

TEST_CASE("FUAFMontageInertialTransitionNode.CompletingOnTheFirstUpdateLeavesNoOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FGraphFixture Graph;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Target;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Target = MakeAnimNode<FUAFNullPoseNode>(Context);
		Transition = MakeAnimNode<FUAFMontageInertialTransitionNode>(Context,
			MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, FPoseValueBundleSnapshot()), Target,
			FPoseValueBundleSnapshot(), /*InDuration*/ 0.01f, /*InPoseDeltaTime*/ 0.033f);
	}

	FUAFMontageInertialTransitionNode& InertialTransition = AsInertialTransition(Transition);

	// The duration is shorter than the delta time. The source is gone, so ops that pop it would unbalance the stack.
	Graph.Update(*Transition, 0.033f);
	CHECK(InertialTransition.IsComplete());
	CHECK(InertialTransition.GetPostAnimOp() == nullptr);
	CHECK_FALSE(InertialTransition.GetSource().IsValid());
	CHECK(InertialTransition.GetTarget() == Target);
	CHECK(InertialTransition.GetMontageTransitionState() == EUAFMontageTransitionState::BlendCompleteToTarget);

	// The timed transition ensures on later updates if a completed transition still has ops
	Graph.Update(*Transition, 0.033f);
	CHECK(InertialTransition.GetPostAnimOp() == nullptr);

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Target = nullptr;
		Transition = nullptr;
	}
}

TEST_CASE("FUAFInertialBlendTransitionNode.CompletingOnTheSecondUpdateLeavesNoOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FGraphFixture Graph;
	FUAFAnimNodePtr Transition;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Transition = MakeAnimNode<FUAFInertialBlendTransitionNode>(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context), /*InDuration*/ 0.05f);
	}

	// Inertial blend transitions have no interface id of their own to Cast with
	const FUAFInertialBlendTransitionNode* InertialTransition = static_cast<const FUAFInertialBlendTransitionNode*>(Transition.GetReference());

	// The first update records the source and target
	Graph.Update(*Transition, 0.033f);
	CHECK_FALSE(InertialTransition->IsComplete());
	CHECK(InertialTransition->GetPostAnimOp() != nullptr);

	// The second update completes the transition. The source is gone, so ops that pop it would unbalance the stack.
	Graph.Update(*Transition, 0.033f);
	CHECK(InertialTransition->IsComplete());
	CHECK_FALSE(InertialTransition->GetSource().IsValid());
	CHECK(InertialTransition->GetPostAnimOp() == nullptr);

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Transition = nullptr;
	}
}

TEST_CASE("FUAFInertialBlendTransitionNode.SetHistoryUsesTheTargetHistoryWhenGiven", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FMemMark MemMark(FMemStack::Get());
	FEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());
	FGraphFixture Graph;

	const FPoseValueBundleSnapshot PrevSource(Fixture.MakePose(RootTranslationA));
	const FPoseValueBundleSnapshot PrevTarget(Fixture.MakePose(RootTranslationA));

	FUAFAnimNodePtr TargetAtRest;
	FUAFAnimNodePtr TargetWithHistory;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		TargetAtRest = MakeAnimNode<FInertialBlendTransitionWithHistory>(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context), PrevSource, nullptr);
		TargetWithHistory = MakeAnimNode<FInertialBlendTransitionWithHistory>(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context), PrevSource, &PrevTarget);
	}

	// Both start from the same source, only the target velocity differs
	const FVector OutputAtRest = EvaluateFirstUpdate(Fixture, Graph, *TargetAtRest, RootTranslationB, RootTranslationC);
	const FVector OutputWithHistory = EvaluateFirstUpdate(Fixture, Graph, *TargetWithHistory, RootTranslationB, RootTranslationC);
	CHECK_FALSE(OutputAtRest.Equals(RootTranslationB));
	CHECK_FALSE(OutputWithHistory.Equals(OutputAtRest));

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		TargetAtRest = nullptr;
		TargetWithHistory = nullptr;
	}
}

TEST_CASE("FUAFMontageInertialTransitionNode.PrunesACompletedMontageTransitionInItsTarget", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FGraphFixture Graph;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Input;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Input = MakeAnimNode<FUAFNullPoseNode>(Context);

		// Without montage slot data a montage transition resolves back to its source on its first update
		const FUAFAnimNodePtr MontageTree = MakeAnimNode<FUAFMontageBlendTransitionNode>(Context, Input, MakeAnimNode<FUAFNullPoseNode>(Context), /*InMontageInstanceID*/ 0);

		Transition = MakeAnimNode<FUAFMontageInertialTransitionNode>(Context,
			MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, FPoseValueBundleSnapshot()), MontageTree,
			FPoseValueBundleSnapshot(), /*InDuration*/ 1.0f, /*InPoseDeltaTime*/ 0.033f);
	}

	FUAFMontageInertialTransitionNode& InertialTransition = AsInertialTransition(Transition);

	// The montage transition completes after we updated, it notifies us rather than the slot
	Graph.Update(*Transition, 0.033f);
	REQUIRE(Cast<IUAFMontageTransitionNode>(InertialTransition.GetTarget()) != nullptr);

	Graph.Update(*Transition, 0.033f);
	CHECK(InertialTransition.GetTarget() == Input);
	CHECK(Input->GetParent() == Transition.GetReference());

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Input = nullptr;
		Transition = nullptr;
	}
}

TEST_CASE("FUAFMontageInertialTransitionNode.SetMontageTreeReplacesTheTarget", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FGraphFixture Graph;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr OldTree;
	FUAFAnimNodePtr NewTree;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		OldTree = MakeAnimNode<FUAFNullPoseNode>(Context);
		Transition = MakeAnimNode<FUAFMontageInertialTransitionNode>(Context,
			MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, FPoseValueBundleSnapshot()), OldTree,
			FPoseValueBundleSnapshot(), /*InDuration*/ 1.0f, /*InPoseDeltaTime*/ 0.033f);
	}

	Graph.Update(*Transition, 0.033f);

	// The slot inserts a montage that starts mid-inertialization by wrapping the tree and handing it back
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.033f);
		FUAFMontageInertialTransitionNode& InertialTransition = AsInertialTransition(Transition);

		InertialTransition.SetMontageTree(nullptr);
		CHECK(OldTree->GetParent() == nullptr);

		NewTree = MakeAnimNode<FUAFMontageBlendTransitionNode>(Context, OldTree, MakeAnimNode<FUAFNullPoseNode>(Context), /*InMontageInstanceID*/ 0);
		InertialTransition.SetMontageTree(NewTree);
	}

	FUAFMontageInertialTransitionNode& InertialTransition = AsInertialTransition(Transition);
	CHECK(InertialTransition.GetTarget() == NewTree);
	CHECK(NewTree->GetParent() == Transition.GetReference());
	CHECK(Cast<IUAFTransitionNode>(NewTree)->GetSource() == OldTree);
	CHECK_FALSE(InertialTransition.IsComplete());

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		OldTree = nullptr;
		NewTree = nullptr;
		Transition = nullptr;
	}
}

TEST_CASE("IUAFMontageTransitionNode.PruneFollowsCompletedTransitionsToTheSideTheyResolvedTo", "[UAF][UAFAnimNode][unit][MustPass]")
{
	FGraphFixture Graph;
	FUAFAnimNodePtr Outer;
	FUAFAnimNodePtr Input;
	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Input = MakeAnimNode<FUAFNullPoseNode>(Context);

		// Outer [ Inertial [ ReadPoseFromSnapshot, Inner [ Input, Montage ] ], Montage ]
		// Without slot data both montage transitions resolve to their source, the inertial transition always resolves to its target
		const FUAFAnimNodePtr Inner = MakeAnimNode<FUAFMontageBlendTransitionNode>(Context, Input, MakeAnimNode<FUAFNullPoseNode>(Context), /*InMontageInstanceID*/ 0);
		const FUAFAnimNodePtr Inertial = MakeAnimNode<FUAFMontageInertialTransitionNode>(Context,
			MakeAnimNode<FUAFReadPoseFromSnapshotNode>(Context, FPoseValueBundleSnapshot()), Inner,
			FPoseValueBundleSnapshot(), /*InDuration*/ 0.01f, /*InPoseDeltaTime*/ 0.033f);
		Outer = MakeAnimNode<FUAFMontageBlendTransitionNode>(Context, Inertial, MakeAnimNode<FUAFNullPoseNode>(Context), /*InMontageInstanceID*/ 1);
	}

	// One update completes all three. Each completes during its own PreUpdate, after its parent already tried to prune it.
	Graph.Update(*Outer, 0.033f);

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.033f);

		IUAFMontageTransitionNode* OuterTransition = Cast<IUAFMontageTransitionNode>(Outer);
		REQUIRE(OuterTransition != nullptr);
		REQUIRE(OuterTransition->GetMontageTransitionState() == EUAFMontageTransitionState::BlendCompleteToSource);

		const FUAFAnimNodePtr Resolved = OuterTransition->PruneSource();
		CHECK(Resolved == Input);
		CHECK(Input->GetParent() == nullptr);
	}

	{
		FUAFAnimGraphUpdateContext Context = Graph.MakeContext(0.0f);
		Input = nullptr;
		Outer = nullptr;
	}
}
