// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNextStateTree.h"
#include "AnimNextStateTreeSchema.h"
#include "AnimNode/UAFConditions/UAFTimeRemainingCondition.h"
#include "AnimNode/UAFStateTreeNode.h"
#include "RewindDebugger/UAFTrace.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeState.h"
#include "Tasks/UAFAnimationTask.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFDeadBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UAFStateTreeContext.h"
#include "UAFStateTreeTransitionPayloads.h"

// Transition payloads on the UAF node host (Animation.UAF.StateTree.TransitionPayload).
//
// Tree used by both tests: Root -> A -> B -> C, each state a UAF Animation task with a 0.25s simple default blend.
// Only the A -> B edge carries a UAF Blend payload selecting a 0.7s dead blend. The pass criterion is that the
// A -> B blend is the dead blend while every other blend stays the task default.
//   - Selection_EdgePayloadOverridesTaskDefault: a recording FUAFStateTreeContext captures the blend each EnterState hands to StartAnimation.
//   - EarlyOutForBlending_*: "Animation Time Remaining" shortens the time remaining by the edge's blend (payload, else the blend stack default).
//   - NodeHost_EdgePayloadCreatesDeadBlendTransition: the real FUAFStateTreeNode is ticked and its blend-stack child inspected.

namespace UE::UAF::Tests::TransitionPayload
{
	constexpr float DefaultBlendDuration = 0.25f;
	constexpr float DeadBlendDuration = 0.7f;

	// Records the blend handed to StartAnimation and reports a scripted time remaining. The blend is identified
	// by its duration because the desc pointers are per-copy; the default and the payload blend use distinct durations.
	// Lends the test's update context to the conditions, as the real node host does.
	struct FRecordingUAFStateTreeContext : public FUAFStateTreeContext
	{
		mutable TArray<float> StartedBlendDurations;
		float TimeLeft = 1.0f;
		FUAFAnimGraphUpdateContext* UpdateContext = nullptr;

		explicit FRecordingUAFStateTreeContext(FUAFAnimGraphUpdateContext& InUpdateContext)
			: UpdateContext(&InUpdateContext)
		{
		}

		virtual FUAFAnimGraphUpdateContext* GetUpdateContext() const override
		{
			return UpdateContext;
		}

		static float MeasureBlend(const FUAFTransitionDesc& Blend)
		{
			FUAFAnimNodeReferenceCollector GCReferences;
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			return Blend.GetDuration(Context);
		}

		virtual bool StartAnimation(const FUAFAnimNodeDesc* NodeDesc, const FUAFTransitionDesc* TransitionDesc) const override
		{
			StartedBlendDurations.Add(TransitionDesc ? MeasureBlend(*TransitionDesc) : -1.0f);
			return NodeDesc != nullptr;
		}

		virtual void QueryPlaybackInfo(FPlaybackInfo& OutPlaybackInfo) const override
		{
			OutPlaybackInfo.TimeLeft = TimeLeft;
			OutPlaybackInfo.Duration = 1.0f;
			OutPlaybackInfo.PlaybackRatio = 1.0f - TimeLeft;
		}
	};

	// Adds "Animation Time Remaining <= 0" to the edge. Built through reflection because the condition is MinimalAPI.
	static StateTree::FUAFTimeRemainingCondition& AddTimeRemainingCondition(FStateTreeTransition& Transition, const bool bEarlyOutForBlending)
	{
		FStateTreeEditorNode& ConditionNode = Transition.Conditions.AddDefaulted_GetRef();
		ConditionNode.ID = FGuid::NewGuid();
		ConditionNode.Node.InitializeAs(StateTree::FUAFTimeRemainingCondition::StaticStruct());
		StateTree::FUAFTimeRemainingCondition& Condition = ConditionNode.Node.GetMutable<StateTree::FUAFTimeRemainingCondition>();
		if (const UScriptStruct* InstanceType = Cast<const UScriptStruct>(Condition.GetInstanceDataType()))
		{
			ConditionNode.Instance.InitializeAs(InstanceType);
		}
		Condition.Operator = UE::StateTree::EComparisonOperator::LessOrEqual;
		Condition.CompareValue.SetConstantValue(0.0);
		Condition.Tolerance = 0.0;
		Condition.bEarlyOutForBlending = bEarlyOutForBlending;
		return Condition;
	}

	enum class ETimeRemainingEdges : uint8
	{
		None,
		EarlyOutForBlending,
		NoEarlyOut,
	};

	static void AddAnimationTask(UStateTreeState& State)
	{
		TStateTreeEditorNode<FUAFAnimationTask>& Task = State.AddTask<FUAFAnimationTask>();

		// A sequence player with no sequence instantiates fine and needs no skeleton.
		TInstancedStruct<FUAFAnimNodeDesc> Player;
		Player.InitializeAs<FUAFSequencePlayerNodeDesc>();
		Task.GetNode().AnimNode.SetBase(Player);

		Task.GetNode().DefaultTransitionBlend.InitializeAs<FUAFSimpleTransitionDesc>();
		Task.GetNode().DefaultTransitionBlend.GetMutable<FUAFSimpleTransitionDesc>().Duration = DefaultBlendDuration;
	}

	// Anim nodes may only be destroyed while an update context is live, so every node reference a test holds
	// is released inside one. Declare after the pointers it guards so it runs first.
	struct FScopedNodeRelease
	{
		FUAFAnimNodeReferenceCollector& GCReferences;
		TArray<FUAFAnimNodePtr*, TInlineAllocator<4>> Nodes;

		~FScopedNodeRelease()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			for (FUAFAnimNodePtr* NodePtr : Nodes)
			{
				*NodePtr = nullptr;
			}
		}
	};

	static UStateTree* BuildTree(UObject* Outer, const ETimeRemainingEdges TimeRemainingEdges = ETimeRemainingEdges::None)
	{
		UStateTree* StateTree = NewObject<UStateTree>(Outer);
		UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(StateTree);
		StateTree->EditorData = EditorData;
		EditorData->Schema = NewObject<UStateTreeAnimNextSchema>(EditorData);

		UStateTreeState& Root = EditorData->AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		UStateTreeState& StateC = Root.AddChildState(FName(TEXT("C")));
		AddAnimationTask(StateA);
		AddAnimationTask(StateB);
		AddAnimationTask(StateC);

		FStateTreeTransition& TransitionAToB = StateA.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateB);
		// Constructed through reflection: FUAFDeadBlendTransitionDesc::CreateInstance is not exported from UAFAnimNode.
		FUAFTransitionBlendPayload BlendPayload;
		BlendPayload.Transition.InitializeAsScriptStruct(FUAFDeadBlendTransitionDesc::StaticStruct());
		BlendPayload.Transition.GetMutablePtr<FUAFDeadBlendTransitionDesc>()->Duration = DeadBlendDuration;
		TransitionAToB.Payloads.Add(FInstancedStruct::Make<FUAFTransitionBlendPayload>(BlendPayload));

		FStateTreeTransition& TransitionBToC = StateB.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateC);

		if (TimeRemainingEdges != ETimeRemainingEdges::None)
		{
			const bool bEarlyOut = TimeRemainingEdges == ETimeRemainingEdges::EarlyOutForBlending;
			AddTimeRemainingCondition(TransitionAToB, bEarlyOut);
			AddTimeRemainingCondition(TransitionBToC, bEarlyOut);
		}

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		return Compiler.Compile(*StateTree) ? StateTree : nullptr;
	}
}

TEST_CLASS(FUAFStateTreeTransitionPayloadTests, "Animation.UAF.StateTree.TransitionPayload")
{
	using FRecordingUAFStateTreeContext = UE::UAF::Tests::TransitionPayload::FRecordingUAFStateTreeContext;

	// Wires the recording context in as both the schema context data and the tasks' external data.
	static void BindRecordingContext(FStateTreeExecutionContext& Exec, FRecordingUAFStateTreeContext& Recording)
	{
		const FStateTreeDataView RecordingView(FUAFStateTreeContext::StaticStruct(), reinterpret_cast<uint8*>(&Recording));
		Exec.SetContextDataByName(UStateTreeAnimNextSchema::AnimStateTreeExecutionContextName, RecordingView);
		Exec.SetCollectExternalDataCallback(FOnCollectStateTreeExternalData::CreateLambda(
			[RecordingView](const FStateTreeExecutionContext&, const UStateTree*, TArrayView<const FStateTreeExternalDataDesc> ExternalDataDescs, TArrayView<FStateTreeDataView> OutDataViews)
			{
				for (int32 Index = 0; Index < ExternalDataDescs.Num(); ++Index)
				{
					if (ExternalDataDescs[Index].Struct && ExternalDataDescs[Index].Struct->IsChildOf(FUAFStateTreeContext::StaticStruct()))
					{
						OutDataViews[Index] = RecordingView;
					}
				}
				return true;
			}));
	}

	TEST_METHOD(Selection_EdgePayloadOverridesTaskDefault)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Tests::TransitionPayload;

		UStateTree* StateTree = BuildTree(GetTransientPackage());
		ASSERT_THAT(IsNotNull(StateTree));

		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimGraphUpdateContext UpdateContext(nullptr, nullptr, GCReferences, 0.0f);
		FRecordingUAFStateTreeContext Recording(UpdateContext);
		FStateTreeInstanceData InstanceData;
		FStateTreeExecutionContext Exec(*GetTransientPackage(), *StateTree, InstanceData);
		BindRecordingContext(Exec, Recording);
		ASSERT_THAT(IsTrue(Exec.IsValid()));

		// Start enters A, then each tick takes the next OnTick edge: A -> B (dead blend payload), B -> C (no payload).
		Exec.Start();
		Exec.Tick(0.1f);
		Exec.Tick(0.1f);

		ASSERT_THAT(AreEqual(3, Recording.StartedBlendDurations.Num()));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Recording.StartedBlendDurations[0], DefaultBlendDuration)));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Recording.StartedBlendDurations[1], DeadBlendDuration)));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Recording.StartedBlendDurations[2], DefaultBlendDuration)));

		Exec.Stop();
	}

	// "Animation Time Remaining <= 0" with Early Out For Blending ends the state early by the blend the edge will use:
	// the dead blend payload (0.7s) on A -> B, the live blend stack default (0.1s) on B -> C which has no payload.
	TEST_METHOD(EarlyOutForBlending_UsesEdgeBlendElseStackDefault)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Tests::TransitionPayload;

		UStateTree* StateTree = BuildTree(GetTransientPackage(), ETimeRemainingEdges::EarlyOutForBlending);
		ASSERT_THAT(IsNotNull(StateTree));

		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimGraphUpdateContext UpdateContext(nullptr, nullptr, GCReferences, 0.0f);
		FRecordingUAFStateTreeContext Recording(UpdateContext);
		FStateTreeInstanceData InstanceData;
		FStateTreeExecutionContext Exec(*GetTransientPackage(), *StateTree, InstanceData);
		BindRecordingContext(Exec, Recording);
		ASSERT_THAT(IsTrue(Exec.IsValid()));

		const float StackDefaultBlendDuration = FRecordingUAFStateTreeContext::MeasureBlend(GetDefaultTransitionDesc());
		ASSERT_THAT(IsTrue(StackDefaultBlendDuration < DeadBlendDuration));

		Exec.Start();
		ASSERT_THAT(AreEqual(1, Recording.StartedBlendDurations.Num()));

		// A -> B needs TimeLeft <= 0.7.
		Recording.TimeLeft = DeadBlendDuration + 0.2f;
		Exec.Tick(0.1f);
		ASSERT_THAT(AreEqual(1, Recording.StartedBlendDurations.Num()));
		Recording.TimeLeft = DeadBlendDuration - 0.1f;
		Exec.Tick(0.1f);
		ASSERT_THAT(AreEqual(2, Recording.StartedBlendDurations.Num()));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Recording.StartedBlendDurations[1], DeadBlendDuration)));

		// B -> C has no payload, so it needs TimeLeft <= the blend stack default.
		Recording.TimeLeft = StackDefaultBlendDuration + 0.2f;
		Exec.Tick(0.1f);
		ASSERT_THAT(AreEqual(2, Recording.StartedBlendDurations.Num()));
		Recording.TimeLeft = StackDefaultBlendDuration * 0.5f;
		Exec.Tick(0.1f);
		ASSERT_THAT(AreEqual(3, Recording.StartedBlendDurations.Num()));

		Exec.Stop();
	}

	// With Early Out For Blending off, the same condition waits for the animation to actually run out.
	TEST_METHOD(EarlyOutForBlending_Off_WaitsForZero)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Tests::TransitionPayload;

		UStateTree* StateTree = BuildTree(GetTransientPackage(), ETimeRemainingEdges::NoEarlyOut);
		ASSERT_THAT(IsNotNull(StateTree));

		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimGraphUpdateContext UpdateContext(nullptr, nullptr, GCReferences, 0.0f);
		FRecordingUAFStateTreeContext Recording(UpdateContext);
		FStateTreeInstanceData InstanceData;
		FStateTreeExecutionContext Exec(*GetTransientPackage(), *StateTree, InstanceData);
		BindRecordingContext(Exec, Recording);
		ASSERT_THAT(IsTrue(Exec.IsValid()));

		Exec.Start();
		Recording.TimeLeft = DeadBlendDuration - 0.1f;
		Exec.Tick(0.1f);
		ASSERT_THAT(AreEqual(1, Recording.StartedBlendDurations.Num()));
		Recording.TimeLeft = 0.0f;
		Exec.Tick(0.1f);
		ASSERT_THAT(AreEqual(2, Recording.StartedBlendDurations.Num()));

		Exec.Stop();
	}

	TEST_METHOD(NodeHost_EdgePayloadCreatesDeadBlendTransition)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Tests::TransitionPayload;

		UStateTree* StateTree = BuildTree(GetTransientPackage());
		ASSERT_THAT(IsNotNull(StateTree));

		// Also serves as the update context's host object: the node derives its owner from the host's outer.
		UAnimNextStateTree* AnimStateTree = NewObject<UAnimNextStateTree>(GetTransientPackage());
		AnimStateTree->StateTree = StateTree;

		StateTree::FUAFStateTreeNodeDesc NodeDesc;
		NodeDesc.SetStateTree(AnimStateTree);

		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;
		FUAFAnimNodePtr DeadBlendChild;
		FUAFAnimNodePtr SimpleChild;
		FScopedNodeRelease NodeRelease{.GCReferences = GCReferences, .Nodes = {&SimpleChild, &DeadBlendChild, &Node}};
		{
			FUAFAnimGraphUpdateContext Context(AnimStateTree, nullptr, GCReferences, 0.1f);
			Node = NodeDesc.CreateInstance(Context);
		}
		ASSERT_THAT(IsTrue(Node.IsValid()));

		// Creating the node started the tree in A: a lone child, no transition yet.
		ASSERT_THAT(IsTrue(Node->GetFirstChild().IsValid()));
		ASSERT_THAT(IsNull(Node->GetFirstChild()->FindInterface<IUAFTransitionNode>()));

		// Tick 1: A -> B through the dead blend payload.
		{
			FUAFAnimGraphUpdateContext Context(AnimStateTree, nullptr, GCReferences, 0.1f);
			UpdateGraph(Context, *Node);
		}
		DeadBlendChild = Node->GetFirstChild();
		ASSERT_THAT(IsTrue(DeadBlendChild.IsValid()));
		ASSERT_THAT(IsNotNull(DeadBlendChild->FindInterface<IUAFTransitionNode>()));
#if UAF_TRACE_ENABLED
		ASSERT_THAT(IsTrue(DeadBlendChild->GetDebugStruct() == FUAFDeadBlendTransitionDesc::StaticStruct()));
#endif

		// Tick 2: B -> C with no payload falls back to the task's simple blend, sourced from the in-progress dead blend.
		{
			FUAFAnimGraphUpdateContext Context(AnimStateTree, nullptr, GCReferences, 0.1f);
			UpdateGraph(Context, *Node);
		}
		SimpleChild = Node->GetFirstChild();
		ASSERT_THAT(IsTrue(SimpleChild.IsValid()));
		const IUAFTransitionNode* SimpleTransition = SimpleChild->FindInterface<IUAFTransitionNode>();
		ASSERT_THAT(IsNotNull(SimpleTransition));
		ASSERT_THAT(IsTrue(SimpleTransition->GetSource() == DeadBlendChild));
#if UAF_TRACE_ENABLED
		ASSERT_THAT(IsTrue(SimpleChild->GetDebugStruct() == FUAFSimpleTransitionDesc::StaticStruct()));
#endif
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
