// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestTypes.h"

#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeCompiler.h"

#define LOCTEXT_NAMESPACE "AITestSuite_StateTreeTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::StateTree::Tests
{

namespace TransitionPayloadTestPrivate
{
	static FString PayloadMessage(const int32 Value)
	{
		return FString::Printf(TEXT("Payload=%d"), Value);
	}
}

/** A payload authored on an edge reaches the target task; an edge without one delivers none. */
struct FStateTreeTest_TransitionPayload_Static : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		UStateTreeState& StateC = Root.AddChildState(FName(TEXT("C")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));
		auto& TaskC = StateC.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskC")));

		FStateTreeTransition& TransitionAToB = StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateB);
		TransitionAToB.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(7));
		StateB.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateC);

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		AITEST_TRUE(TEXT("Entering A from Start carries no payload"), Exec.Expect(TaskA.GetName(), TEXT("NoPayload")));
		Exec.LogClear();

		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("A -> B delivers the authored payload"), Exec.Expect(TaskB.GetName(), PayloadMessage(7)));
		Exec.LogClear();

		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("B -> C has no payload"), Exec.Expect(TaskC.GetName(), TEXT("NoPayload")));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_Static, "System.StateTree.TransitionPayload.Static");

/** A transition condition appends a payload; it replaces the authored one of the same type, and is dropped when the condition fails. */
struct FStateTreeTest_TransitionPayload_TransitionCondition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		UStateTreeState& StateC = Root.AddChildState(FName(TEXT("C")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		TaskA.GetNode().TicksToCompletion = 100;
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));
		TaskB.GetNode().TicksToCompletion = 100;
		auto& TaskC = StateC.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskC")));

		// First edge: the condition fails, so neither its payload nor the authored one must leak anywhere.
		FStateTreeTransition& FailingTransition = StateA.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateC);
		FailingTransition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(100));
		auto& FailingCondition = FailingTransition.AddConditionWithOuter<FTestCondition_AppendPayload>(&StateA);
		FailingCondition.GetInstanceData().Value = 101;
		FailingCondition.GetNode().bResult = false;

		// Second edge: authored 1, condition appends 3 of the same type, newest wins.
		FStateTreeTransition& PassingTransition = StateA.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateB);
		PassingTransition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));
		auto& PassingCondition = PassingTransition.AddConditionWithOuter<FTestCondition_AppendPayload>(&StateA);
		PassingCondition.GetInstanceData().Value = 3;

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();

		Exec.Tick(0.1f);
		AITEST_FALSE(TEXT("Failing edge must not be taken"), Exec.Expect(TaskC.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("Condition payload replaces the authored payload of the same type"), Exec.Expect(TaskB.GetName(), PayloadMessage(3)));
		AITEST_FALSE(TEXT("Authored payload was replaced"), Exec.Expect(TaskB.GetName(), PayloadMessage(1)));
		AITEST_FALSE(TEXT("Failed edge payloads do not leak"), Exec.Expect(TaskB.GetName(), PayloadMessage(101)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_TransitionCondition, "System.StateTree.TransitionPayload.TransitionCondition");

/** An enter condition on the target state appends a payload; a sibling whose enter condition fails contributes nothing. */
struct FStateTreeTest_TransitionPayload_EnterCondition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		/*
			- Root
				- A : TaskA -> Completed -> Parent
				- Parent (TrySelectChildrenInOrder)
					- Rejected : enter condition appends 50 then fails
					- Accepted : enter condition appends 5 and passes, TaskAccepted
		*/
		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& Parent = Root.AddChildState(FName(TEXT("Parent")));
		Parent.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
		UStateTreeState& Rejected = Parent.AddChildState(FName(TEXT("Rejected")));
		UStateTreeState& Accepted = Parent.AddChildState(FName(TEXT("Accepted")));

		StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Parent);

		auto& RejectedCondition = Rejected.AddEnterCondition<FTestCondition_AppendPayload>();
		RejectedCondition.GetInstanceData().Value = 50;
		RejectedCondition.GetNode().bResult = false;
		auto& TaskRejected = Rejected.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskRejected")));

		auto& AcceptedCondition = Accepted.AddEnterCondition<FTestCondition_AppendPayload>();
		AcceptedCondition.GetInstanceData().Value = 5;
		auto& TaskAccepted = Accepted.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskAccepted")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();

		Exec.Tick(0.1f);
		AITEST_FALSE(TEXT("Rejected state is not entered"), Exec.Expect(TaskRejected.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("Accepted state's enter condition payload reaches its task"), Exec.Expect(TaskAccepted.GetName(), PayloadMessage(5)));
		AITEST_FALSE(TEXT("Rejected state's payload is discarded"), Exec.Expect(TaskAccepted.GetName(), PayloadMessage(50)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_EnterCondition, "System.StateTree.TransitionPayload.EnterCondition");

/** Payloads supplied on a code transition request are delivered. */
struct FStateTreeTest_TransitionPayload_ExternalRequest : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		TaskA.GetNode().TicksToCompletion = 100;
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();

		const FStateTreeStateHandle StateBHandle = StateTree.GetStateHandleFromId(StateB.ID);
		AITEST_TRUE(TEXT("Compiled handle for B is valid"), StateBHandle.IsValid());

		// Two of the same struct: the request's payloads go through the same resolution as every other source, newest wins
		FStateTreeTransitionRequest Request(StateBHandle);
		Request.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(41));
		Request.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(42));
		Exec.RequestTransition(Request);

		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("Requested transition enters B"), Exec.Expect(TaskB.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("Requested transition delivers its payload"), Exec.Expect(TaskB.GetName(), PayloadMessage(42)));
		AITEST_FALSE(TEXT("The request's older duplicate was resolved away"), Exec.Expect(TaskB.GetName(), PayloadMessage(41)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_ExternalRequest, "System.StateTree.TransitionPayload.ExternalRequest");

/** A transition followed during selection appends its payload after the originating edge's; Resolve() can refuse the override. */
struct FStateTreeTest_TransitionPayload_FollowedTransition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		/*
			- Root
				- A : TaskA -> Completed -> B [payload 1]
				- B (TryFollowTransitions) : OnTick -> C [payload 9]
				- C : TaskC
			Run three times: as is, with A -> B's payload set to KeepExisting, and with B -> C carrying a derived payload.
		*/
		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		UStateTreeState& StateC = Root.AddChildState(FName(TEXT("C")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		auto& TaskC = StateC.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskC")));

		FStateTreeTransition& TransitionAToB = StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateB);
		TransitionAToB.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));

		StateB.SelectionBehavior = EStateTreeStateSelectionBehavior::TryFollowTransitions;
		FStateTreeTransition& TransitionBToC = StateB.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateC);
		TransitionBToC.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(9));

		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

			FStateTreeInstanceData InstanceData;
			FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
			AITEST_TRUE("StateTree should init", Exec.IsValid());

			Exec.Start();
			Exec.LogClear();
			Exec.Tick(0.1f);
			AITEST_TRUE(TEXT("Followed edge's payload wins by default"), Exec.Expect(TaskC.GetName(), PayloadMessage(9)));
			AITEST_FALSE(TEXT("Originating edge's payload was replaced"), Exec.Expect(TaskC.GetName(), PayloadMessage(1)));
			Exec.Stop();
		}

		// Same tree, but the originating payload refuses to be replaced.
		TransitionAToB.Payloads.Reset();
		TransitionAToB.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1, /*bInKeepExisting=*/ true));
		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

			FStateTreeInstanceData InstanceData;
			FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
			AITEST_TRUE("StateTree should init", Exec.IsValid());

			Exec.Start();
			Exec.LogClear();
			Exec.Tick(0.1f);
			AITEST_TRUE(TEXT("KeepExisting payload survives the followed edge"), Exec.Expect(TaskC.GetName(), PayloadMessage(1)));
			AITEST_FALSE(TEXT("Followed edge's payload was dropped"), Exec.Expect(TaskC.GetName(), PayloadMessage(9)));
			Exec.Stop();
		}

		// Same tree, but the followed edge carries a derived struct: no conflict, both are delivered.
		TransitionAToB.Payloads.Reset();
		TransitionAToB.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));
		TransitionBToC.Payloads.Reset();
		TransitionBToC.Payloads.Add(FInstancedStruct::Make<FTestPayload_DerivedInt>(9));
		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

			FStateTreeInstanceData InstanceData;
			FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
			AITEST_TRUE("StateTree should init", Exec.IsValid());

			Exec.Start();
			Exec.LogClear();
			Exec.Tick(0.1f);
			AITEST_TRUE(TEXT("Base payload is delivered"), Exec.Expect(TaskC.GetName(), PayloadMessage(1)));
			AITEST_TRUE(TEXT("Derived payload is delivered alongside it"), Exec.Expect(TaskC.GetName(), PayloadMessage(9)));
			Exec.Stop();
		}

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_FollowedTransition, "System.StateTree.TransitionPayload.FollowedTransition");

/** A delayed transition keeps the payload its condition appended and delivers it when the delay expires. */
struct FStateTreeTest_TransitionPayload_Delayed : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		TaskA.GetNode().TicksToCompletion = 100;
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));

		FStateTreeTransition& Transition = StateA.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateB);
		Transition.bDelayTransition = true;
		Transition.DelayDuration = 0.25f;
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));
		auto& Condition = Transition.AddConditionWithOuter<FTestCondition_AppendPayload>(&StateA);
		Condition.GetInstanceData().Value = 8;

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();

		// The delay is armed on the first tick and counts down on the following ones, so it expires on the fourth.
		for (int32 TickIndex = 0; TickIndex < 3; ++TickIndex)
		{
			Exec.Tick(0.1f);
			AITEST_FALSE(TEXT("Delay not yet expired"), Exec.Expect(TaskB.GetName(), TEXT("EnterState")));
		}
		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("Expired delayed transition enters B"), Exec.Expect(TaskB.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("Expired delayed transition delivers the captured condition payload"), Exec.Expect(TaskB.GetName(), PayloadMessage(8)));
		AITEST_FALSE(TEXT("Captured condition payload replaced the authored one"), Exec.Expect(TaskB.GetName(), PayloadMessage(1)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_Delayed, "System.StateTree.TransitionPayload.Delayed");

/** Recorded transitions keep their payloads and deliver them when replayed with ForceTransition. */
struct FStateTreeTest_TransitionPayload_Recorded : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		TaskA.GetNode().TicksToCompletion = 100;
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));
		TaskB.GetNode().TicksToCompletion = 100;

		FStateTreeTransition& Transition = StateA.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateB);
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(11));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		TArray<FRecordedStateTreeTransitionResult> RecordedTransitions;
		{
			FStateTreeInstanceData InstanceData;
			FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData, {}, EStateTreeRecordTransitions::Yes);
			AITEST_TRUE("StateTree should init", Exec.IsValid());

			Exec.Start();
			Exec.Tick(0.1f);
			AITEST_TRUE(TEXT("A -> B delivers the payload"), Exec.Expect(TaskB.GetName(), PayloadMessage(11)));
			RecordedTransitions = Exec.GetRecordedTransitions();
			Exec.Stop();
		}

		// Start() records the initial selection too; the A -> B transition is the last entry.
		AITEST_EQUAL(TEXT("Start and A -> B were recorded"), RecordedTransitions.Num(), 2);
		AITEST_EQUAL(TEXT("Start's transition has no payload"), RecordedTransitions[0].Payloads.Num(), 0);
		AITEST_EQUAL(TEXT("Recorded A -> B keeps the payload"), RecordedTransitions[1].Payloads.Num(), 1);

		{
			FStateTreeInstanceData InstanceData;
			FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
			AITEST_TRUE("StateTree should init", Exec.IsValid());

			Exec.Start();
			Exec.LogClear();
			Exec.ForceTransition(RecordedTransitions[1]);
			AITEST_TRUE(TEXT("Replayed transition delivers the recorded payload"), Exec.Expect(TaskB.GetName(), PayloadMessage(11)));
			Exec.Stop();
		}

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_Recorded, "System.StateTree.TransitionPayload.Recorded");

/** In a passing set, a condition that failed on its own (A || B with A false) hands over nothing. */
struct FStateTreeTest_TransitionPayload_FailedConditionInPassingSet : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));

		auto& TaskA = StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		TaskA.GetNode().TicksToCompletion = 100;
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));

		// Passing first, failing second: if the failing one were collected it would replace the passing one's payload.
		FStateTreeTransition& Transition = StateA.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateB);
		auto& PassingCondition = Transition.AddConditionWithOuter<FTestCondition_AppendPayload>(&StateA);
		PassingCondition.GetInstanceData().Value = 22;
		auto& FailingCondition = Transition.AddConditionWithOuter<FTestCondition_AppendPayload>(&StateA);
		FailingCondition.GetInstanceData().Value = 11;
		FailingCondition.GetNode().bResult = false;
		FailingCondition.ExpressionOperand = EStateTreeExpressionOperand::Or;

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();
		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("The passing condition's payload is delivered"), Exec.Expect(TaskB.GetName(), PayloadMessage(22)));
		AITEST_FALSE(TEXT("The failing condition's payload is not"), Exec.Expect(TaskB.GetName(), PayloadMessage(11)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_FailedConditionInPassingSet, "System.StateTree.TransitionPayload.FailedConditionInPassingSet");

/** A state whose enter condition passes and produces, but whose children all fail, contributes nothing to the sibling selected instead. */
struct FStateTreeTest_TransitionPayload_EnterConditionChildrenFail : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		/*
			- Root
				- A : TaskA -> Completed -> Outer
				- Outer (TrySelectChildrenInOrder)
					- Dead : enter condition produces 30 and passes
						- Unreachable : enter condition fails
					- Alive : TaskAlive
		*/
		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& Outer = Root.AddChildState(FName(TEXT("Outer")));
		Outer.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
		UStateTreeState& Dead = Outer.AddChildState(FName(TEXT("Dead")));
		Dead.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
		UStateTreeState& Unreachable = Dead.AddChildState(FName(TEXT("Unreachable")));
		UStateTreeState& Alive = Outer.AddChildState(FName(TEXT("Alive")));

		StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Outer);

		auto& DeadCondition = Dead.AddEnterCondition<FTestCondition_AppendPayload>();
		DeadCondition.GetInstanceData().Value = 30;
		auto& UnreachableCondition = Unreachable.AddEnterCondition<FTestCondition_AppendPayload>();
		UnreachableCondition.GetInstanceData().Value = 31;
		UnreachableCondition.GetNode().bResult = false;
		Unreachable.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskUnreachable")));
		auto& TaskAlive = Alive.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskAlive")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();
		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("The sibling is selected"), Exec.Expect(TaskAlive.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("It carries no payload"), Exec.Expect(TaskAlive.GetName(), TEXT("NoPayload")));
		AITEST_FALSE(TEXT("The failed branch's enter payload is not delivered"), Exec.Expect(TaskAlive.GetName(), PayloadMessage(30)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_EnterConditionChildrenFail, "System.StateTree.TransitionPayload.EnterConditionChildrenFail");

/** A TryFollowTransitions state is not entered when its transition is followed, so its own enter payloads are not delivered. */
struct FStateTreeTest_TransitionPayload_FollowedStateEnterCondition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		/*
			- Root
				- A : TaskA -> Completed -> B
				- B (TryFollowTransitions) : enter condition produces 40; OnTick -> C [derived payload 9]
				- C : TaskC
		*/
		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		UStateTreeState& StateC = Root.AddChildState(FName(TEXT("C")));

		StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateB);

		StateB.SelectionBehavior = EStateTreeStateSelectionBehavior::TryFollowTransitions;
		auto& BCondition = StateB.AddEnterCondition<FTestCondition_AppendPayload>();
		BCondition.GetInstanceData().Value = 40;
		// A different struct than the enter condition's, so the two cannot resolve into one
		FStateTreeTransition& TransitionBToC = StateB.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateC);
		TransitionBToC.Payloads.Add(FInstancedStruct::Make<FTestPayload_DerivedInt>(9));

		auto& TaskC = StateC.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskC")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();
		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("The followed edge's payload is delivered"), Exec.Expect(TaskC.GetName(), PayloadMessage(9)));
		AITEST_FALSE(TEXT("B's enter payload is not, B was never entered"), Exec.Expect(TaskC.GetName(), PayloadMessage(40)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_FollowedStateEnterCondition, "System.StateTree.TransitionPayload.FollowedStateEnterCondition");

/** When a higher priority followed transition replaces an earlier successful one, the earlier one's payloads go with it. */
struct FStateTreeTest_TransitionPayload_FollowedTransitionReplaced : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		/*
			- Root
				- A : TaskA -> Completed -> B
				- B (TryFollowTransitions) : OnTick -> C [payload 1, KeepExisting], OnTick High -> D [payload 2]
				- C : TaskC
				- D : TaskD
			Both followed edges succeed; the High one replaces the Normal one. Had the first one's payload stayed, KeepExisting would keep 1.
			The targets differ because a state already in the selection is skipped as a loop.
		*/
		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		UStateTreeState& StateC = Root.AddChildState(FName(TEXT("C")));
		UStateTreeState& StateD = Root.AddChildState(FName(TEXT("D")));

		StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateB);

		StateB.SelectionBehavior = EStateTreeStateSelectionBehavior::TryFollowTransitions;
		FStateTreeTransition& NormalTransition = StateB.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateC);
		NormalTransition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1, /*bInKeepExisting=*/ true));
		FStateTreeTransition& HighTransition = StateB.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &StateD);
		HighTransition.Priority = EStateTreeTransitionPriority::High;
		HighTransition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(2));

		auto& TaskC = StateC.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskC")));
		auto& TaskD = StateD.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskD")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();
		Exec.Tick(0.1f);
		AITEST_FALSE(TEXT("The replaced edge's target is not entered"), Exec.Expect(TaskC.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("The higher priority edge's payload is delivered"), Exec.Expect(TaskD.GetName(), PayloadMessage(2)));
		AITEST_FALSE(TEXT("The replaced edge's payload is not"), Exec.Expect(TaskD.GetName(), PayloadMessage(1)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_FollowedTransitionReplaced, "System.StateTree.TransitionPayload.FollowedTransitionReplaced");

/** Two authored payloads of the same struct on one transition are a compile error unless the struct keeps both by design. */
struct FStateTreeTest_TransitionPayload_AuthoredDuplicate : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));

		FStateTreeTransition& Transition = StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateB);
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(2));

		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_FALSE(TEXT("Two payloads of the same struct do not compile"), Compiler.Compile(StateTree));
		}

		// A base and a derived struct are different structs and coexist.
		Transition.Payloads.Reset();
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_DerivedInt>(2));
		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_TRUE(TEXT("A base and a derived payload compile"), Compiler.Compile(StateTree));
		}
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_AuthoredDuplicate, "System.StateTree.TransitionPayload.AuthoredDuplicate");

/** Lookup prefers the exact struct, so a newer base payload is not shadowed by an older derived one; a derived one still answers otherwise. */
struct FStateTreeTest_TransitionPayload_FindPrefersExactStruct : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		FStateTreeTransitionResult Transition;
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_DerivedInt>(1));
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(2));

		const FTestPayload_Int* Base = Transition.FindPayload<FTestPayload_Int>();
		AITEST_NOT_NULL(TEXT("A base payload is found"), Base);
		AITEST_EQUAL(TEXT("The exact struct wins over an older derived one"), Base->Value, 2);

		const FTestPayload_DerivedInt* Derived = Transition.FindPayload<FTestPayload_DerivedInt>();
		AITEST_NOT_NULL(TEXT("The derived payload is found"), Derived);
		AITEST_EQUAL(TEXT("Asking for the derived struct returns it"), Derived->Value, 1);

		FStateTreeTransitionResult DerivedOnly;
		DerivedOnly.Payloads.Add(FInstancedStruct::Make<FTestPayload_DerivedInt>(3));
		const FTestPayload_Int* Fallback = DerivedOnly.FindPayload<FTestPayload_Int>();
		AITEST_NOT_NULL(TEXT("Without an exact match a derived payload answers"), Fallback);
		AITEST_EQUAL(TEXT("The derived payload's value"), Fallback->Value, 3);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_FindPrefersExactStruct, "System.StateTree.TransitionPayload.FindPrefersExactStruct");

/** Payloads are shared by every instance of a tree, so an instanced object property in one is a compile error. */
struct FStateTreeTest_TransitionPayload_InstancedRejected : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));
		StateA.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskA")));
		StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));

		FStateTreeTransition& Transition = StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &StateB);
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Instanced>());

		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_FALSE(TEXT("A payload with an instanced object property does not compile"), Compiler.Compile(StateTree));
		}

		// The same tree with a payload without instanced properties compiles, so the failure above is the instanced property.
		Transition.Payloads.Reset();
		Transition.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(1));
		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler(Log);
			AITEST_TRUE(TEXT("The same tree with a plain payload compiles"), Compiler.Compile(StateTree));
		}
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_InstancedRejected, "System.StateTree.TransitionPayload.InstancedRejected");

/** A transition requested while transitions are triggered is applied directly; its payloads go through the same resolution as the queued path. */
struct FStateTreeTest_TransitionPayload_DirectRequest : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace TransitionPayloadTestPrivate;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName(TEXT("Root")));
		UStateTreeState& StateA = Root.AddChildState(FName(TEXT("A")));
		UStateTreeState& StateB = Root.AddChildState(FName(TEXT("B")));

		// Requests B with two payloads of the same struct while transitions are triggered; the newer one wins. The handle is
		// filled in after compiling, as the other transition tests do.
		FStateTreeStateHandle StateBHandle;
		auto& Requester = StateA.AddTask<FTestTask_PrintValue_TransitionTick>(FName(TEXT("Requester")));
		Requester.GetNode().CustomTriggerTransitionsFunc = [&StateBHandle](FStateTreeExecutionContext& Context, const FTestTask_PrintValue*)
			{
				FStateTreeTransitionRequest Request(StateBHandle);
				Request.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(51));
				Request.Payloads.Add(FInstancedStruct::Make<FTestPayload_Int>(52));
				Context.RequestTransition(Request);
			};
		auto& TaskB = StateB.AddTask<FTestTask_RecordPayloads>(FName(TEXT("TaskB")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE("StateTree should get compiled", Compiler.Compile(StateTree));

		StateBHandle = StateTree.GetStateHandleFromId(StateB.ID);
		AITEST_TRUE(TEXT("Compiled handle for B is valid"), StateBHandle.IsValid());

		FStateTreeInstanceData InstanceData;
		FTestStateTreeExecutionContext Exec(StateTree, StateTree, InstanceData);
		AITEST_TRUE("StateTree should init", Exec.IsValid());

		Exec.Start();
		Exec.LogClear();
		Exec.Tick(0.1f);
		AITEST_TRUE(TEXT("The direct request enters B"), Exec.Expect(TaskB.GetName(), TEXT("EnterState")));
		AITEST_TRUE(TEXT("The newer duplicate is delivered"), Exec.Expect(TaskB.GetName(), PayloadMessage(52)));
		AITEST_FALSE(TEXT("The older duplicate was resolved away"), Exec.Expect(TaskB.GetName(), PayloadMessage(51)));

		Exec.Stop();
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_TransitionPayload_DirectRequest, "System.StateTree.TransitionPayload.DirectRequest");

} // namespace UE::StateTree::Tests

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE
