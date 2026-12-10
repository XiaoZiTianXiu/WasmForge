// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestBlueprintNodes.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTransactions.h"
#include "StateTreeTestTypes.h"

#include "Blueprint/ScriptExceptionCapture.h"
#include "Considerations/StateTreeCommonConsiderations.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "PropertyBindingPath.h"
#include "ScopedTransaction.h"
#include "StateTree.h"
#include "StateTreeConditionBase.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorModule.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeState.h"
#include "StateTreeTransitionViewModel.h"
#include "StateTreeViewModel.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::StateTree::Tests
{

namespace Private
{
	/** Calls Edit inside a script frame. @return the raised errors, empty when none; OutResult is what Edit returned. */
	static FString CallEdit(TFunction<bool()>&& Edit, bool& OutResult)
	{
		return CaptureScriptErrors([&Edit, &OutResult]()
			{
				OutResult = Edit();
			});
	}

	/** @return true if Edit, called from script, succeeds without an error. */
	static bool Succeeds(TFunction<bool()>&& Edit)
	{
		bool bResult = false;
		return CallEdit(MoveTemp(Edit), bResult).IsEmpty() && bResult;
	}

	/** @return true if Edit, called from script, raises exactly one error, Message, and returns false. */
	static bool Raises(TFunction<bool()>&& Edit, const FString& Message)
	{
		bool bResult = true;
		return CallEdit(MoveTemp(Edit), bResult) == Message && !bResult;
	}

	/** @return true if Edit, called from script, returns false without an error. */
	static bool DoesNothingQuietly(TFunction<bool()>&& Edit)
	{
		bool bResult = true;
		return CallEdit(MoveTemp(Edit), bResult).IsEmpty() && !bResult;
	}

	/** @return true if Edit, called from C++ outside any script frame, returns false and reports no error. */
	static bool FailsSilentlyFromCpp(TFunctionRef<bool()> Edit)
	{
		FScopedScriptExceptionCapture Capture;
		const bool bResult = Edit();
		return Capture.GetCapturedMessage().IsEmpty() && !bResult;
	}

	static bool HasNode(const TConstArrayView<FStateTreeEditorNode> Nodes, const FGuid& ID)
	{
		return Nodes.ContainsByPredicate([&ID](const FStateTreeEditorNode& Node) { return Node.ID == ID; });
	}

	static FString DescribeNodes(const TConstArrayView<FStateTreeEditorNode> Nodes)
	{
		TArray<FString> IDs;
		for (const FStateTreeEditorNode& Node : Nodes)
		{
			IDs.Add(Node.ID.ToString());
		}
		return FString::Join(IDs, TEXT(","));
	}

	static FString DescribeTransitions(const TConstArrayView<FStateTreeTransition> Transitions)
	{
		TArray<FString> Descriptions;
		for (const FStateTreeTransition& Transition : Transitions)
		{
			Descriptions.Add(FString::Printf(TEXT("%s(%s %s %s '%s' %s %s consume=%d %s delay=%d %g %g %s enabled=%d){%s}"), *Transition.ID.ToString(),
				*UEnum::GetValueAsString(Transition.Trigger), *UEnum::GetValueAsString(Transition.State.LinkType), *Transition.State.ID.ToString(),
				*Transition.State.Name.ToString(),
				*Transition.RequiredEvent.Tag.ToString(), *GetNameSafe(Transition.RequiredEvent.PayloadStruct), Transition.RequiredEvent.bConsumeEventOnSelect,
				*UEnum::GetValueAsString(Transition.Priority), Transition.bDelayTransition, Transition.DelayDuration, Transition.DelayRandomVariance,
				*UEnum::GetValueAsString(Transition.ReactivateTargetState), Transition.bTransitionEnabled, *DescribeNodes(Transition.Conditions)));
		}
		return FString::Join(Descriptions, TEXT(","));
	}

	static void DescribeState(const UStateTreeState& State, FString& OutDescription)
	{
		OutDescription += FString::Printf(TEXT("%s(parent=%s tasks=[%s] conditions=[%s] considerations=[%s] transitions=[%s] children={"),
			*State.Name.ToString(), State.Parent ? *State.Parent->Name.ToString() : TEXT("None"),
			*DescribeNodes(State.Tasks), *DescribeNodes(State.EnterConditions), *DescribeNodes(State.Considerations), *DescribeTransitions(State.Transitions));
		for (const UStateTreeState* Child : State.Children)
		{
			DescribeState(*Child, OutDescription);
		}
		OutDescription += TEXT("})");
	}

	/** Everything the K2 mutators change, so an undo can be compared with the state before the edit. */
	static FString DescribeTree(const UStateTreeEditorData& EditorData)
	{
		FString Description = FString::Printf(TEXT("evaluators=[%s] globaltasks=[%s] bindings=%d "),
			*DescribeNodes(EditorData.Evaluators), *DescribeNodes(EditorData.GlobalTasks), EditorData.GetBindings().Num());
		for (const UStateTreeState* SubTree : EditorData.SubTrees)
		{
			DescribeState(*SubTree, Description);
		}
		return Description;
	}
}

struct FStateTreeTest_K2Scripting_MoveRemoveRaise : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using Private::DoesNothingQuietly;
		using Private::FailsSilentlyFromCpp;
		using Private::HasNode;
		using Private::Raises;
		using Private::Succeeds;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState& Other = EditorData->AddSubTree(FName("Other"));
		UStateTreeState& ChildA = Root.AddChildState(FName("A"));
		UStateTreeState& ChildB = Root.AddChildState(FName("B"));
		Root.AddChildState(FName("C"));
		const FGuid TaskA = Root.AddTask<FTestTask_PrintValue>(FName("TaskA")).ID;
		const FGuid TaskB = Root.AddTask<FTestTask_PrintValue>(FName("TaskB")).ID;
		const FGuid ConditionA = Root.AddEnterCondition<FTestCondition_PrintValue>().ID;
		const FGuid ConditionB = Root.AddEnterCondition<FTestCondition_PrintValue>().ID;
		const FGuid ConsiderationA = Root.AddConsideration<FStateTreeFloatInputConsideration>().ID;
		const FGuid ConsiderationB = Root.AddConsideration<FStateTreeFloatInputConsideration>().ID;
		const FGuid EvaluatorA = EditorData->AddEvaluator<FTestEval_A>().ID;
		const FGuid EvaluatorB = EditorData->AddEvaluator<FTestEval_A>().ID;
		const FGuid GlobalTaskA = EditorData->AddGlobalTask<FTestTask_PrintValue>(FName("GlobalA")).ID;
		const FGuid GlobalTaskB = EditorData->AddGlobalTask<FTestTask_PrintValue>(FName("GlobalB")).ID;
		const FGuid UnknownID = FGuid::NewGuid();
		const FString Unknown = UnknownID.ToString();
		const FString TreeName = FString::Printf(TEXT("State Tree '%s'"), *StateTree.GetName());

		// Child states
		AITEST_TRUE(TEXT("Moving a None child state raises"), Raises([&Root]() { return Root.K2_MoveChildState(nullptr, 0); }, TEXT("Pass the child state to move in state 'Root'; got None.")));
		AITEST_TRUE(TEXT("Moving a state that is not a child raises"), Raises([&Root, &Other]() { return Root.K2_MoveChildState(&Other, 0); }, TEXT("State 'Other' is not a child state of state 'Root'.")));
		AITEST_TRUE(TEXT("Moving a child past the end raises"), Raises([&Root, &ChildA]() { return Root.K2_MoveChildState(&ChildA, 3); }, TEXT("Index 3 is out of range for the child states of state 'Root' (count 3).")));
		AITEST_TRUE(TEXT("Moving a child to a negative index raises"), Raises([&Root, &ChildA]() { return Root.K2_MoveChildState(&ChildA, -1); }, TEXT("Index -1 is out of range for the child states of state 'Root' (count 3).")));
		AITEST_TRUE(TEXT("Moving a child to its own index does nothing, quietly"), DoesNothingQuietly([&Root, &ChildA]() { return Root.K2_MoveChildState(&ChildA, 0); }));
		AITEST_TRUE(TEXT("A child moves"), Succeeds([&Root, &ChildA]() { return Root.K2_MoveChildState(&ChildA, 2); }));
		AITEST_TRUE(TEXT("The moved child is last"), Root.Children.Last() == &ChildA);
		AITEST_TRUE(TEXT("Removing a None child state raises"), Raises([&Root]() { return Root.K2_RemoveChildState(nullptr); }, TEXT("Pass the child state to remove in state 'Root'; got None.")));
		AITEST_TRUE(TEXT("Removing a state that is not a child raises"), Raises([&Root, &Other]() { return Root.K2_RemoveChildState(&Other); }, TEXT("State 'Other' is not a child state of state 'Root'.")));
		AITEST_TRUE(TEXT("A child is removed"), Succeeds([&Root, &ChildB]() { return Root.K2_RemoveChildState(&ChildB); }));
		AITEST_FALSE(TEXT("The removed child is no longer listed"), Root.Children.Contains(&ChildB));
		AITEST_TRUE(TEXT("Removing it again raises"), Raises([&Root, &ChildB]() { return Root.K2_RemoveChildState(&ChildB); }, TEXT("State 'B' is not a child state of state 'Root'.")));

		// Subtrees
		AITEST_TRUE(TEXT("Moving a None subtree raises"), Raises([EditorData]() { return EditorData->K2_MoveSubTree(nullptr, 0); }, FString::Printf(TEXT("Pass the subtree to move in %s; got None."), *TreeName)));
		AITEST_TRUE(TEXT("Moving a state that is not a subtree raises, naming it by its path"), Raises([EditorData, &ChildA]() { return EditorData->K2_MoveSubTree(&ChildA, 0); }, FString::Printf(TEXT("State 'Root/A' is not a subtree of %s."), *TreeName)));
		AITEST_TRUE(TEXT("Moving a subtree past the end raises"), Raises([EditorData, &Root]() { return EditorData->K2_MoveSubTree(&Root, 2); }, FString::Printf(TEXT("Index 2 is out of range for the subtrees of %s (count 2)."), *TreeName)));
		AITEST_TRUE(TEXT("Moving a subtree to a negative index raises"), Raises([EditorData, &Root]() { return EditorData->K2_MoveSubTree(&Root, -1); }, FString::Printf(TEXT("Index -1 is out of range for the subtrees of %s (count 2)."), *TreeName)));
		AITEST_TRUE(TEXT("Moving a subtree to its own index does nothing, quietly"), DoesNothingQuietly([EditorData, &Root]() { return EditorData->K2_MoveSubTree(&Root, 0); }));
		AITEST_TRUE(TEXT("A subtree moves"), Succeeds([EditorData, &Other]() { return EditorData->K2_MoveSubTree(&Other, 0); }));
		AITEST_TRUE(TEXT("The moved subtree is first"), EditorData->SubTrees[0] == &Other);
		AITEST_TRUE(TEXT("Removing a None subtree raises"), Raises([EditorData]() { return EditorData->K2_RemoveSubTree(nullptr); }, FString::Printf(TEXT("Pass the subtree to remove in %s; got None."), *TreeName)));
		AITEST_TRUE(TEXT("Removing a state that is not a subtree raises"), Raises([EditorData, &ChildA]() { return EditorData->K2_RemoveSubTree(&ChildA); }, FString::Printf(TEXT("State 'Root/A' is not a subtree of %s."), *TreeName)));
		AITEST_TRUE(TEXT("A subtree is removed"), Succeeds([EditorData, &Other]() { return EditorData->K2_RemoveSubTree(&Other); }));
		AITEST_FALSE(TEXT("The removed subtree is no longer listed"), EditorData->SubTrees.Contains(&Other));

		// Nodes on a state: tasks, enter conditions, considerations
		AITEST_TRUE(TEXT("Moving an unknown task raises"), Raises([&Root, UnknownID]() { return Root.K2_MoveTask(UnknownID, 0); }, FString::Printf(TEXT("No task with ID '%s' in state 'Root'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving a task past the end raises"), Raises([&Root, TaskA]() { return Root.K2_MoveTask(TaskA, 2); }, TEXT("Index 2 is out of range for the tasks of state 'Root' (count 2).")));
		AITEST_TRUE(TEXT("Moving a task to a negative index raises"), Raises([&Root, TaskA]() { return Root.K2_MoveTask(TaskA, -1); }, TEXT("Index -1 is out of range for the tasks of state 'Root' (count 2).")));
		AITEST_TRUE(TEXT("Moving a task to its own index does nothing, quietly"), DoesNothingQuietly([&Root, TaskA]() { return Root.K2_MoveTask(TaskA, 0); }));
		AITEST_TRUE(TEXT("A task moves"), Succeeds([&Root, TaskB]() { return Root.K2_MoveTask(TaskB, 0); }));
		AITEST_TRUE(TEXT("The moved task is first"), Root.Tasks[0].ID == TaskB);
		AITEST_TRUE(TEXT("Removing an unknown task raises"), Raises([&Root, UnknownID]() { return Root.K2_RemoveTask(UnknownID); }, FString::Printf(TEXT("No task with ID '%s' in state 'Root'."), *Unknown)));
		AITEST_TRUE(TEXT("A task is removed"), Succeeds([&Root, TaskA]() { return Root.K2_RemoveTask(TaskA); }));
		AITEST_FALSE(TEXT("The removed task is gone"), HasNode(Root.Tasks, TaskA));

		AITEST_TRUE(TEXT("Moving an unknown enter condition raises"), Raises([&Root, UnknownID]() { return Root.K2_MoveEnterCondition(UnknownID, 0); }, FString::Printf(TEXT("No enter condition with ID '%s' in state 'Root'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving an enter condition past the end raises"), Raises([&Root, ConditionA]() { return Root.K2_MoveEnterCondition(ConditionA, 2); }, TEXT("Index 2 is out of range for the enter conditions of state 'Root' (count 2).")));
		AITEST_TRUE(TEXT("Moving an enter condition to its own index does nothing, quietly"), DoesNothingQuietly([&Root, ConditionA]() { return Root.K2_MoveEnterCondition(ConditionA, 0); }));
		AITEST_TRUE(TEXT("An enter condition moves"), Succeeds([&Root, ConditionB]() { return Root.K2_MoveEnterCondition(ConditionB, 0); }));
		AITEST_TRUE(TEXT("The moved enter condition is first"), Root.EnterConditions[0].ID == ConditionB);
		AITEST_TRUE(TEXT("Removing an unknown enter condition raises"), Raises([&Root, UnknownID]() { return Root.K2_RemoveEnterCondition(UnknownID); }, FString::Printf(TEXT("No enter condition with ID '%s' in state 'Root'."), *Unknown)));
		AITEST_TRUE(TEXT("An enter condition is removed"), Succeeds([&Root, ConditionA]() { return Root.K2_RemoveEnterCondition(ConditionA); }));
		AITEST_FALSE(TEXT("The removed enter condition is gone"), HasNode(Root.EnterConditions, ConditionA));

		AITEST_TRUE(TEXT("Moving an unknown consideration raises"), Raises([&Root, UnknownID]() { return Root.K2_MoveConsideration(UnknownID, 0); }, FString::Printf(TEXT("No consideration with ID '%s' in state 'Root'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving a consideration past the end raises"), Raises([&Root, ConsiderationA]() { return Root.K2_MoveConsideration(ConsiderationA, 2); }, TEXT("Index 2 is out of range for the considerations of state 'Root' (count 2).")));
		AITEST_TRUE(TEXT("Moving a consideration to its own index does nothing, quietly"), DoesNothingQuietly([&Root, ConsiderationA]() { return Root.K2_MoveConsideration(ConsiderationA, 0); }));
		AITEST_TRUE(TEXT("A consideration moves"), Succeeds([&Root, ConsiderationB]() { return Root.K2_MoveConsideration(ConsiderationB, 0); }));
		AITEST_TRUE(TEXT("The moved consideration is first"), Root.Considerations[0].ID == ConsiderationB);
		AITEST_TRUE(TEXT("Removing an unknown consideration raises"), Raises([&Root, UnknownID]() { return Root.K2_RemoveConsideration(UnknownID); }, FString::Printf(TEXT("No consideration with ID '%s' in state 'Root'."), *Unknown)));
		AITEST_TRUE(TEXT("A consideration is removed"), Succeeds([&Root, ConsiderationA]() { return Root.K2_RemoveConsideration(ConsiderationA); }));
		AITEST_FALSE(TEXT("The removed consideration is gone"), HasNode(Root.Considerations, ConsiderationA));

		// Nodes on the tree: evaluators, global tasks
		AITEST_TRUE(TEXT("Moving an unknown evaluator raises"), Raises([EditorData, UnknownID]() { return EditorData->K2_MoveEvaluator(UnknownID, 0); }, FString::Printf(TEXT("No evaluator with ID '%s' in %s."), *Unknown, *TreeName)));
		AITEST_TRUE(TEXT("Moving an evaluator past the end raises"), Raises([EditorData, EvaluatorA]() { return EditorData->K2_MoveEvaluator(EvaluatorA, 2); }, FString::Printf(TEXT("Index 2 is out of range for the evaluators of %s (count 2)."), *TreeName)));
		AITEST_TRUE(TEXT("Moving an evaluator to its own index does nothing, quietly"), DoesNothingQuietly([EditorData, EvaluatorA]() { return EditorData->K2_MoveEvaluator(EvaluatorA, 0); }));
		AITEST_TRUE(TEXT("An evaluator moves"), Succeeds([EditorData, EvaluatorB]() { return EditorData->K2_MoveEvaluator(EvaluatorB, 0); }));
		AITEST_TRUE(TEXT("The moved evaluator is first"), EditorData->Evaluators[0].ID == EvaluatorB);
		AITEST_TRUE(TEXT("Removing an unknown evaluator raises"), Raises([EditorData, UnknownID]() { return EditorData->K2_RemoveEvaluator(UnknownID); }, FString::Printf(TEXT("No evaluator with ID '%s' in %s."), *Unknown, *TreeName)));
		AITEST_TRUE(TEXT("An evaluator is removed"), Succeeds([EditorData, EvaluatorA]() { return EditorData->K2_RemoveEvaluator(EvaluatorA); }));
		AITEST_FALSE(TEXT("The removed evaluator is gone"), HasNode(EditorData->Evaluators, EvaluatorA));

		AITEST_TRUE(TEXT("Moving an unknown global task raises"), Raises([EditorData, UnknownID]() { return EditorData->K2_MoveGlobalTask(UnknownID, 0); }, FString::Printf(TEXT("No global task with ID '%s' in %s."), *Unknown, *TreeName)));
		AITEST_TRUE(TEXT("Moving a global task past the end raises"), Raises([EditorData, GlobalTaskA]() { return EditorData->K2_MoveGlobalTask(GlobalTaskA, 2); }, FString::Printf(TEXT("Index 2 is out of range for the global tasks of %s (count 2)."), *TreeName)));
		AITEST_TRUE(TEXT("Moving a global task to its own index does nothing, quietly"), DoesNothingQuietly([EditorData, GlobalTaskA]() { return EditorData->K2_MoveGlobalTask(GlobalTaskA, 0); }));
		AITEST_TRUE(TEXT("A global task moves"), Succeeds([EditorData, GlobalTaskB]() { return EditorData->K2_MoveGlobalTask(GlobalTaskB, 0); }));
		AITEST_TRUE(TEXT("The moved global task is first"), EditorData->GlobalTasks[0].ID == GlobalTaskB);
		AITEST_TRUE(TEXT("Removing an unknown global task raises"), Raises([EditorData, UnknownID]() { return EditorData->K2_RemoveGlobalTask(UnknownID); }, FString::Printf(TEXT("No global task with ID '%s' in %s."), *Unknown, *TreeName)));
		AITEST_TRUE(TEXT("A global task is removed"), Succeeds([EditorData, GlobalTaskA]() { return EditorData->K2_RemoveGlobalTask(GlobalTaskA); }));
		AITEST_FALSE(TEXT("The removed global task is gone"), HasNode(EditorData->GlobalTasks, GlobalTaskA));

		// C++ callers outside a script frame keep the old silent false.
		AITEST_TRUE(TEXT("A None child from C++"), FailsSilentlyFromCpp([&Root]() { return Root.K2_RemoveChildState(nullptr); }));
		AITEST_TRUE(TEXT("A state that is not a child from C++"), FailsSilentlyFromCpp([&Root, &ChildB]() { return Root.K2_MoveChildState(&ChildB, 0); }));
		AITEST_TRUE(TEXT("A bad index from C++"), FailsSilentlyFromCpp([&Root, &ChildA]() { return Root.K2_MoveChildState(&ChildA, 99); }));
		AITEST_TRUE(TEXT("An unknown task from C++"), FailsSilentlyFromCpp([&Root, UnknownID]() { return Root.K2_RemoveTask(UnknownID); }));
		AITEST_TRUE(TEXT("An unknown evaluator from C++"), FailsSilentlyFromCpp([EditorData, UnknownID]() { return EditorData->K2_MoveEvaluator(UnknownID, 0); }));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2Scripting_MoveRemoveRaise, "System.StateTree.K2Scripting.MoveRemoveRaise");

struct FStateTreeTest_K2Scripting_Transitions : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using Private::DoesNothingQuietly;
		using Private::FailsSilentlyFromCpp;
		using Private::HasNode;
		using Private::Raises;
		using Private::Succeeds;

		const FName ScriptFunctions[] = { GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_AddTransition), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_MoveTransition),
			GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_RemoveTransition), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_AddTransitionCondition),
			GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_AddBlueprintTransitionCondition), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_MoveTransitionCondition),
			GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_RemoveTransitionCondition) };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = UStateTreeState::StaticClass()->FindFunctionByName(FunctionName);
			AITEST_NOT_NULL(*FString::Printf(TEXT("%s is reflected"), *FunctionName.ToString()), Function);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE(*FString::Printf(TEXT("%s is not exposed to Blueprints"), *FunctionName.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}

		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		const FScopedTestTransactionBuffer Transactions;
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState& Idle = Root.AddChildState(FName("Idle"));
		UStateTreeState& Combat = Root.AddChildState(FName("Combat"));
		UStateTree& OtherTree = NewStateTree();
		UStateTreeEditorData* OtherEditorData = Cast<UStateTreeEditorData>(OtherTree.EditorData);
		AITEST_NOT_NULL(TEXT("The other tree has editor data"), OtherEditorData);
		UStateTreeState& OtherRoot = OtherEditorData->AddSubTree(FName("OtherRoot"));
		const FGameplayTag EventTag = GetTestTag1();
		const FGuid UnknownID = FGuid::NewGuid();
		const FString Unknown = UnknownID.ToString();

		// Adding
		FGuid GotoCombat;
		AITEST_TRUE(TEXT("A Go To State transition is added"), Succeeds([&Idle, &Combat, &GotoCombat]()
			{
				GotoCombat = Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Combat, FGameplayTag());
				return GotoCombat.IsValid();
			}));
		const FStateTreeTransition* Goto = Idle.GetTransitionByID(GotoCombat);
		AITEST_NOT_NULL(TEXT("The Go To State transition is listed under its ID"), Goto);
		AITEST_TRUE(TEXT("It keeps its trigger"), Goto->Trigger == EStateTreeTransitionTrigger::OnStateCompleted);
		AITEST_TRUE(TEXT("It links to the target as the editor's state picker does"), Goto->State.LinkType == EStateTreeTransitionType::GotoState && Goto->State.ID == Combat.ID && Goto->State.Name == Combat.Name);

		FGuid OnEvent;
		AITEST_TRUE(TEXT("An On Event transition is added"), Succeeds([&Idle, &Combat, &OnEvent, EventTag]()
			{
				OnEvent = Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnEvent, EStateTreeTransitionType::GotoState, &Combat, EventTag);
				return OnEvent.IsValid();
			}));
		AITEST_TRUE(TEXT("It waits for the event tag"), Idle.GetTransitionByID(OnEvent)->RequiredEvent.Tag == EventTag);

		FGuid Succeeded;
		AITEST_TRUE(TEXT("A transition without a target is added"), Succeeds([&Idle, &Succeeded]()
			{
				Succeeded = Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded, nullptr, FGameplayTag());
				return Succeeded.IsValid();
			}));
		AITEST_TRUE(TEXT("It keeps its type"), Idle.GetTransitionByID(Succeeded)->State.LinkType == EStateTreeTransitionType::Succeeded);

		const auto RaisesOnAdd = [&Idle](const EStateTreeTransitionTrigger Trigger, const EStateTreeTransitionType Type, UStateTreeState* Target, const FGameplayTag Tag, const FString& Message)
			{
				return Raises([&Idle, Trigger, Type, Target, Tag]() { return Idle.K2_AddTransition(Trigger, Type, Target, Tag).IsValid(); }, Message);
			};
		AITEST_TRUE(TEXT("A Go To State without a target raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, nullptr, FGameplayTag(),
			TEXT("Pass the target state of the Go To State transition on state 'Root/Idle'; got None.")));
		AITEST_TRUE(TEXT("A target in another tree raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &OtherRoot, FGameplayTag(),
			TEXT("State 'OtherRoot' is not in the State Tree of state 'Root/Idle'.")));
		AITEST_TRUE(TEXT("A target on a type that takes none raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded, &Combat, FGameplayTag(),
			TEXT("Only a Go To State transition takes a target state; got 'EStateTreeTransitionType::Succeeded' with state 'Root/Combat'.")));
		AITEST_TRUE(TEXT("An event tag on a trigger other than On Event raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded, nullptr, EventTag,
			FString::Printf(TEXT("Only an On Event transition takes an event tag; got 'EStateTreeTransitionTrigger::OnTick' with tag '%s'."), *EventTag.ToString())));
		AITEST_TRUE(TEXT("The hidden None trigger raises"), RaisesOnAdd(EStateTreeTransitionTrigger::None, EStateTreeTransitionType::Succeeded, nullptr, FGameplayTag(),
			TEXT("'EStateTreeTransitionTrigger::None' is not a transition trigger.")));
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		AITEST_TRUE(TEXT("The deprecated NotSet type, which Python still lists, raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::NotSet, nullptr, FGameplayTag(),
			TEXT("'EStateTreeTransitionType::NotSet' is not a transition type.")));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		AITEST_TRUE(TEXT("An On Event transition without an event tag raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnEvent, EStateTreeTransitionType::Succeeded, nullptr, FGameplayTag(),
			TEXT("Pass the event tag of the On Event transition on state 'Root/Idle'; got an empty tag.")));
		AITEST_TRUE(TEXT("Type None on a completion trigger raises, as the compiler refuses it"), RaisesOnAdd(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::None, nullptr, FGameplayTag(),
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateCompleted' must go somewhere; type 'EStateTreeTransitionType::None' is only for the other triggers.")));
		AITEST_TRUE(TEXT("Type None on On State Failed raises too"), RaisesOnAdd(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::None, nullptr, FGameplayTag(),
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateFailed' must go somewhere; type 'EStateTreeTransitionType::None' is only for the other triggers.")));
		AITEST_TRUE(TEXT("Type None on another trigger is added"), Succeeds([&Combat]()
			{
				return Combat.K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::None, nullptr, FGameplayTag()).IsValid();
			}));

		// The editor's state picker offers neither a removed state nor one that cannot be selected, and the compiler refuses both.
		UStateTreeState& Removed = Root.AddChildState(FName("Removed"));
		AITEST_TRUE(TEXT("The state to remove is removed"), Root.K2_RemoveChildState(&Removed));
		AITEST_TRUE(TEXT("A removed state as the target raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Removed, FGameplayTag(),
			TEXT("State 'Removed' is not in the State Tree of state 'Root/Idle'.")));
		AITEST_TRUE(TEXT("A Go To State on a removed state raises, though the state keeps the editor data as its outer"), Raises([&Removed, &Combat]()
			{
				return Removed.K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Combat, FGameplayTag()).IsValid();
			}, TEXT("A Go To State transition needs a state in a State Tree; state 'Removed' is not in one.")));
		AITEST_TRUE(TEXT("The removed state got no transition"), Removed.Transitions.IsEmpty());
		UStateTreeState& Unselectable = Root.AddChildState(FName("Unselectable"));
		Unselectable.SelectionBehavior = EStateTreeStateSelectionBehavior::None;
		AITEST_TRUE(TEXT("A target that cannot be selected raises"), RaisesOnAdd(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Unselectable, FGameplayTag(),
			TEXT("State 'Root/Unselectable' cannot be selected (its selection behavior is None), so a transition cannot go to it.")));
		UStateTreeState* Loose = NewObject<UStateTreeState>(GetTransientPackage());
		Loose->Name = FName("Loose");
		AITEST_TRUE(TEXT("A Go To State on a state outside any tree raises, naming that state"), Raises([Loose, &Combat]()
			{
				return Loose->K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Combat, FGameplayTag()).IsValid();
			}, TEXT("A Go To State transition needs a state in a State Tree; state 'Loose' is not in one.")));
		AITEST_EQUAL(TEXT("Refused transitions are not added"), Idle.Transitions.Num(), 3);

		// Moving and removing
		AITEST_TRUE(TEXT("Moving an unknown transition raises"), Raises([&Idle, UnknownID]() { return Idle.K2_MoveTransition(UnknownID, 0); }, FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving a transition past the end raises"), Raises([&Idle, GotoCombat]() { return Idle.K2_MoveTransition(GotoCombat, 3); }, TEXT("Index 3 is out of range for the transitions of state 'Root/Idle' (count 3).")));
		AITEST_TRUE(TEXT("Moving a transition to a negative index raises"), Raises([&Idle, GotoCombat]() { return Idle.K2_MoveTransition(GotoCombat, -1); }, TEXT("Index -1 is out of range for the transitions of state 'Root/Idle' (count 3).")));
		AITEST_TRUE(TEXT("Moving a transition to its own index does nothing, quietly"), DoesNothingQuietly([&Idle, GotoCombat]() { return Idle.K2_MoveTransition(GotoCombat, 0); }));
		AITEST_TRUE(TEXT("A transition moves"), Succeeds([&Idle, Succeeded]() { return Idle.K2_MoveTransition(Succeeded, 0); }));
		AITEST_TRUE(TEXT("The moved transition is first"), Idle.Transitions[0].ID == Succeeded);

		// Conditions on a transition
		FGuid ConditionA;
		FGuid ConditionB;
		AITEST_TRUE(TEXT("A transition condition is added"), Succeeds([&Idle, GotoCombat, &ConditionA]()
			{
				ConditionA = Idle.K2_AddTransitionCondition(GotoCombat, FTestCondition_PrintValue::StaticStruct());
				return ConditionA.IsValid();
			}));
		AITEST_TRUE(TEXT("A second transition condition is added"), Succeeds([&Idle, GotoCombat, &ConditionB]()
			{
				ConditionB = Idle.K2_AddTransitionCondition(GotoCombat, FTestCondition_PrintValue::StaticStruct());
				return ConditionB.IsValid();
			}));
		const auto GotoConditions = [&Idle, GotoCombat]() { return TConstArrayView<FStateTreeEditorNode>(Idle.GetTransitionByID(GotoCombat)->Conditions); };
		AITEST_TRUE(TEXT("The conditions are on the transition, typed"), HasNode(GotoConditions(), ConditionA) && GotoConditions()[0].Node.GetScriptStruct() == FTestCondition_PrintValue::StaticStruct());
		AITEST_TRUE(TEXT("The common base condition struct raises"), Raises([&Idle, GotoCombat]() { return Idle.K2_AddTransitionCondition(GotoCombat, FStateTreeConditionCommonBase::StaticStruct()).IsValid(); },
			TEXT("'StateTreeConditionCommonBase' is a base State Tree transition condition struct without instance data, which the compiler refuses; pass a struct derived from it.")));
		AITEST_TRUE(TEXT("Adding a condition to an unknown transition raises"), Raises([&Idle, UnknownID]() { return Idle.K2_AddTransitionCondition(UnknownID, FTestCondition_PrintValue::StaticStruct()).IsValid(); },
			FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("Adding a Blueprint condition to an unknown transition raises"), Raises([&Idle, UnknownID]() { return Idle.K2_AddBlueprintTransitionCondition(UnknownID, nullptr).IsValid(); },
			FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving a condition of an unknown transition raises"), Raises([&Idle, UnknownID, ConditionA]() { return Idle.K2_MoveTransitionCondition(UnknownID, ConditionA, 0); },
			FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving an unknown transition condition raises"), Raises([&Idle, GotoCombat, UnknownID]() { return Idle.K2_MoveTransitionCondition(GotoCombat, UnknownID, 0); },
			FString::Printf(TEXT("No transition condition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("Moving a transition condition past the end raises"), Raises([&Idle, GotoCombat, ConditionA]() { return Idle.K2_MoveTransitionCondition(GotoCombat, ConditionA, 2); },
			TEXT("Index 2 is out of range for the transition conditions of state 'Root/Idle' (count 2).")));
		AITEST_TRUE(TEXT("Moving a transition condition to a negative index raises"), Raises([&Idle, GotoCombat, ConditionA]() { return Idle.K2_MoveTransitionCondition(GotoCombat, ConditionA, -1); },
			TEXT("Index -1 is out of range for the transition conditions of state 'Root/Idle' (count 2).")));
		AITEST_TRUE(TEXT("Moving a transition condition to its own index does nothing, quietly"), DoesNothingQuietly([&Idle, GotoCombat, ConditionA]() { return Idle.K2_MoveTransitionCondition(GotoCombat, ConditionA, 0); }));
		AITEST_TRUE(TEXT("A transition condition moves"), Succeeds([&Idle, GotoCombat, ConditionB]() { return Idle.K2_MoveTransitionCondition(GotoCombat, ConditionB, 0); }));
		AITEST_TRUE(TEXT("The moved transition condition is first"), GotoConditions()[0].ID == ConditionB);
		AITEST_TRUE(TEXT("Removing an unknown transition condition raises"), Raises([&Idle, GotoCombat, UnknownID]() { return Idle.K2_RemoveTransitionCondition(GotoCombat, UnknownID); },
			FString::Printf(TEXT("No transition condition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("Removing a condition from an unknown transition raises"), Raises([&Idle, UnknownID, ConditionA]() { return Idle.K2_RemoveTransitionCondition(UnknownID, ConditionA); },
			FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));

		// A binding into a transition condition is removed with the condition, as when the editor deletes it.
		const FGuid Task = Root.AddTask<FTestTask_PrintValue>(FName("Task")).ID;
		EditorData->AddPropertyBinding(FPropertyBindingPath(Task, FName("OutputValue")), FPropertyBindingPath(ConditionA, FName("Value")));
		AITEST_EQUAL(TEXT("The binding into the transition condition exists"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("A transition condition is removed"), Succeeds([&Idle, GotoCombat, ConditionA]() { return Idle.K2_RemoveTransitionCondition(GotoCombat, ConditionA); }));
		AITEST_FALSE(TEXT("The removed transition condition is gone"), HasNode(GotoConditions(), ConditionA));
		AITEST_TRUE(TEXT("Removing a transition condition removes the bindings into it"), EditorData->GetBindings().IsEmpty());

		EditorData->AddPropertyBinding(FPropertyBindingPath(Task, FName("OutputValue")), FPropertyBindingPath(ConditionB, FName("Value")));
		AITEST_TRUE(TEXT("Removing an unknown transition raises"), Raises([&Idle, UnknownID]() { return Idle.K2_RemoveTransition(UnknownID); }, FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));
		AITEST_TRUE(TEXT("A transition is removed"), Succeeds([&Idle, GotoCombat]() { return Idle.K2_RemoveTransition(GotoCombat); }));
		AITEST_NULL(TEXT("The removed transition is gone"), Idle.GetTransitionByID(GotoCombat));
		AITEST_TRUE(TEXT("Removing a transition removes the bindings into its conditions"), EditorData->GetBindings().IsEmpty());

		// An On Delegate transition is itself a binding target, through its delegate listener.
		FGuid OnDelegate;
		AITEST_TRUE(TEXT("An On Delegate transition is added"), Succeeds([&Idle, &OnDelegate]()
			{
				OnDelegate = Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnDelegate, EStateTreeTransitionType::Succeeded, nullptr, FGameplayTag());
				return OnDelegate.IsValid();
			}));
		EditorData->AddPropertyBinding(FPropertyBindingPath(Task, FName("OutputValue")), FPropertyBindingPath(OnDelegate, GET_MEMBER_NAME_CHECKED(FStateTreeTransition, DelegateListener)));
		AITEST_EQUAL(TEXT("The binding into the delegate listener exists"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("The On Delegate transition is removed"), Succeeds([&Idle, OnDelegate]() { return Idle.K2_RemoveTransition(OnDelegate); }));
		AITEST_TRUE(TEXT("Removing a transition removes the binding into its delegate listener"), EditorData->GetBindings().IsEmpty());

		// C++ callers outside a script frame keep a silent invalid result.
		AITEST_TRUE(TEXT("A Go To State without a target from C++"), FailsSilentlyFromCpp([&Idle]()
			{
				return Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, nullptr, FGameplayTag()).IsValid();
			}));
		AITEST_TRUE(TEXT("An unknown transition from C++"), FailsSilentlyFromCpp([&Idle, UnknownID]() { return Idle.K2_RemoveTransition(UnknownID); }));
		AITEST_EQUAL(TEXT("Nothing was added from C++"), Idle.Transitions.Num(), 2);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_K2Scripting_Transitions, "System.StateTree.K2Scripting.Transitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_K2Scripting_TransitionNotifications : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using Private::Succeeds;

		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The editing subsystem exists"), EditingSubsystem);
		const FScopedTestTransactionBuffer Transactions;
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState& Idle = Root.AddChildState(FName("Idle"));

		// An open editor's transition view model, as the state-centric view listens to it.
		const TSharedRef<FStateTreeViewModel> ViewModel = EditingSubsystem->FindOrAddViewModel(&StateTree);
		FStateTreeTransitionViewModel& TransitionViewModel = ViewModel->GetTransitionViewModel();
		TArray<FString> Events;
		const auto Describe = [](const TCHAR* What, const UStateTreeState* State, const TSet<FGuid>& IDs)
			{
				return FString::Printf(TEXT("%s %s %s"), What, State ? *State->Name.ToString() : TEXT("None"), *FString::JoinBy(IDs, TEXT(","), [](const FGuid& ID) { return ID.ToString(); }));
			};
		const FDelegateHandle Added = TransitionViewModel.GetOnTransitionsAdded().AddLambda([&Events, &Describe](const UStateTreeState* State, const TSet<FGuid>& IDs) { Events.Add(Describe(TEXT("added"), State, IDs)); });
		const FDelegateHandle Removed = TransitionViewModel.GetOnTransitionsRemoved().AddLambda([&Events, &Describe](const UStateTreeState* State, const TSet<FGuid>& IDs) { Events.Add(Describe(TEXT("removed"), State, IDs)); });
		const FDelegateHandle Moved = TransitionViewModel.GetOnTransitionsMoved().AddLambda([&Events, &Describe](const UStateTreeState* State, const TSet<FGuid>& IDs) { Events.Add(Describe(TEXT("moved"), State, IDs)); });
		const FDelegateHandle Modified = TransitionViewModel.GetOnTransitionModified().AddLambda([&Events, &Describe](const UStateTreeState* State, const FGuid& ID) { Events.Add(Describe(TEXT("modified"), State, { ID })); });
		// The tree view's state rows, which summarize the transitions, refresh on this.
		const FDelegateHandle StatesChanged = ViewModel->GetOnStatesChanged().AddLambda([&Events](const TSet<UStateTreeState*>& States, const FPropertyChangedEvent&)
			{
				for (const UStateTreeState* State : States)
				{
					Events.Add(FString::Printf(TEXT("state changed %s"), *State->Name.ToString()));
				}
			});
		// The editor mode rebuilds an open details panel on this.
		const FDelegateHandle NodesChanged = ViewModel->GetOnStateNodesChanged().AddLambda([&Events](const UStateTreeState* State)
			{
				Events.Add(FString::Printf(TEXT("nodes changed %s"), State ? *State->Name.ToString() : TEXT("None")));
			});
		ON_SCOPE_EXIT
		{
			TransitionViewModel.GetOnTransitionsAdded().Remove(Added);
			TransitionViewModel.GetOnTransitionsRemoved().Remove(Removed);
			TransitionViewModel.GetOnTransitionsMoved().Remove(Moved);
			TransitionViewModel.GetOnTransitionModified().Remove(Modified);
			ViewModel->GetOnStatesChanged().Remove(StatesChanged);
			ViewModel->GetOnStateNodesChanged().Remove(NodesChanged);
		};
		const FString IdleChanged = TEXT("state changed Idle");
		const FString IdleNodesChanged = TEXT("nodes changed Idle");

		FGuid First;
		AITEST_TRUE(TEXT("A transition is added"), Succeeds([&Idle, &First]()
			{
				First = Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded, nullptr, FGameplayTag());
				return First.IsValid();
			}));
		AITEST_TRUE(TEXT("The view model hears of the added transition"), Events.Contains(Describe(TEXT("added"), &Idle, { First })));
		AITEST_TRUE(TEXT("The tree view hears that the state changed"), Events.Contains(IdleChanged));
		const FStateTreeTransition* FirstTransition = Idle.GetTransitionByID(First);
		AITEST_NOT_NULL(TEXT("The added transition keeps its ID"), FirstTransition);
		AITEST_TRUE(TEXT("It keeps the trigger and type asked for, not the add button's default"),
			FirstTransition->Trigger == EStateTreeTransitionTrigger::OnTick && FirstTransition->State.LinkType == EStateTreeTransitionType::Succeeded);

		FGuid Second;
		AITEST_TRUE(TEXT("A second transition is added"), Succeeds([&Idle, &Second]()
			{
				Second = Idle.K2_AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Failed, nullptr, FGameplayTag());
				return Second.IsValid();
			}));
		Events.Reset();
		AITEST_TRUE(TEXT("A transition moves"), Succeeds([&Idle, Second]() { return Idle.K2_MoveTransition(Second, 0); }));
		AITEST_TRUE(TEXT("The view model hears of the moved transitions"), Events.Contains(Describe(TEXT("moved"), &Idle, { First, Second }))
			|| Events.Contains(Describe(TEXT("moved"), &Idle, { Second, First })));
		AITEST_TRUE(TEXT("The tree view hears of the move"), Events.Contains(IdleChanged));

		Events.Reset();
		FGuid Condition;
		AITEST_TRUE(TEXT("A transition condition is added"), Succeeds([&Idle, First, &Condition]()
			{
				Condition = Idle.K2_AddTransitionCondition(First, FTestCondition_PrintValue::StaticStruct());
				return Condition.IsValid();
			}));
		AITEST_TRUE(TEXT("The view model hears that the transition changed"), Events.Contains(Describe(TEXT("modified"), &Idle, { First })));
		AITEST_TRUE(TEXT("The tree view hears of the added condition"), Events.Contains(IdleChanged));
		Events.Reset();
		AITEST_TRUE(TEXT("The transition condition is removed"), Succeeds([&Idle, First, Condition]() { return Idle.K2_RemoveTransitionCondition(First, Condition); }));
		AITEST_TRUE(TEXT("The view model hears that the transition changed again"), Events.Contains(Describe(TEXT("modified"), &Idle, { First })));
		AITEST_TRUE(TEXT("The editor mode hears that the state's nodes changed, to rebuild an open details panel"), Events.Contains(IdleNodesChanged));

		Events.Reset();
		AITEST_TRUE(TEXT("A transition setting is set"), Succeeds([&Idle, First]()
			{
				Idle.K2_SetTransitionPriority(First, EStateTreeTransitionPriority::High);
				const FStateTreeTransition* Transition = Idle.GetTransitionByID(First);
				return Transition && Transition->Priority == EStateTreeTransitionPriority::High;
			}));
		AITEST_TRUE(TEXT("The view model hears that the transition changed with the setting"), Events.Contains(Describe(TEXT("modified"), &Idle, { First })));
		AITEST_TRUE(TEXT("The tree view hears of the setting"), Events.Contains(IdleChanged));
		AITEST_TRUE(TEXT("The editor mode hears of the setting"), Events.Contains(IdleNodesChanged));

		Events.Reset();
		AITEST_TRUE(TEXT("A transition is removed"), Succeeds([&Idle, First]() { return Idle.K2_RemoveTransition(First); }));
		AITEST_TRUE(TEXT("The view model hears of the removed transition"), Events.Contains(Describe(TEXT("removed"), &Idle, { First })));
		AITEST_TRUE(TEXT("The tree view hears of the removal"), Events.Contains(IdleChanged));
		AITEST_TRUE(TEXT("The editor mode hears of the removal"), Events.Contains(IdleNodesChanged));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_K2Scripting_TransitionNotifications, "System.StateTree.K2Scripting.TransitionNotifications",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_K2Scripting_TransitionSettings : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using Private::FailsSilentlyFromCpp;
		using Private::Raises;
		using Private::Succeeds;

		const FName ScriptFunctions[] = { GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_GetTransition), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionTrigger),
			GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionTarget), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionPriority),
			GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionDelay), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionRequiredEvent),
			GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionReactivateTargetState), GET_FUNCTION_NAME_CHECKED(UStateTreeState, K2_SetTransitionEnabled) };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = UStateTreeState::StaticClass()->FindFunctionByName(FunctionName);
			AITEST_NOT_NULL(*FString::Printf(TEXT("%s is reflected"), *FunctionName.ToString()), Function);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE(*FString::Printf(TEXT("%s is not exposed to Blueprints"), *FunctionName.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}

		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		const FScopedTestTransactionBuffer Transactions;
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState& Idle = Root.AddChildState(FName("Idle"));
		UStateTreeState& Combat = Root.AddChildState(FName("Combat"));
		UStateTreeState& Unselectable = Root.AddChildState(FName("Unselectable"));
		Unselectable.SelectionBehavior = EStateTreeStateSelectionBehavior::None;
		const FGameplayTag EventTag = GetTestTag1();
		const UScriptStruct* Payload = FTestTask_PrintValueInstanceData::StaticStruct();
		const FGuid UnknownID = FGuid::NewGuid();
		const FString Unknown = UnknownID.ToString();
		const FString TreeName = FString::Printf(TEXT("State Tree '%s'"), *StateTree.GetName());
		const FGuid Edited = Idle.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded).ID;
		const FGuid Completed = Idle.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Combat).ID;
		const FGuid GoesNowhere = Idle.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::None).ID;

		// Looked up on each use: an edit may reallocate the transitions. A missing transition fails the test instead of crashing it.
		const auto Get = [this, &Idle](const FGuid& ID) -> const FStateTreeTransition&
			{
				static const FStateTreeTransition Missing;
				const FStateTreeTransition* Transition = Idle.GetTransitionByID(ID);
				if (Transition == nullptr)
				{
					GetTestRunner().AddError(FString::Printf(TEXT("No transition with ID '%s' on state 'Idle'."), *ID.ToString()));
					return Missing;
				}
				return *Transition;
			};
		/** Calls Set from script. @return true if it raised exactly Message and changed no transition. */
		const auto RaisesAndKeeps = [&Idle](TFunction<void()>&& Set, const FString& Message)
			{
				const FString Before = Private::DescribeTransitions(Idle.Transitions);
				return Raises([&Set]() { Set(); return false; }, Message) && Private::DescribeTransitions(Idle.Transitions) == Before;
			};
		/** Calls Set from script. @return true if it raised nothing and Check then holds. */
		const auto Sets = [](TFunction<void()>&& Set, TFunction<bool()>&& Check)
			{
				return Succeeds([&Set, &Check]() { Set(); return Check(); });
			};

		// Reading
		AITEST_TRUE(TEXT("A transition is read by its ID"), Succeeds([&Idle, Edited]()
			{
				const FStateTreeTransition Copy = Idle.K2_GetTransition(Edited);
				return Copy.ID == Edited && Copy.Trigger == EStateTreeTransitionTrigger::OnTick && Copy.State.LinkType == EStateTreeTransitionType::Succeeded;
			}));
		AITEST_TRUE(TEXT("Reading an unknown transition raises"), Raises([&Idle, UnknownID]() { return Idle.K2_GetTransition(UnknownID).ID.IsValid(); },
			FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));

		// Trigger and required event
		AITEST_TRUE(TEXT("The trigger is set to On Event with a tag"), Sets([&Idle, Edited, EventTag]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnEvent, EventTag, nullptr); },
			[&Get, Edited, EventTag]()
			{
				const FStateTreeEventDesc& Event = Get(Edited).RequiredEvent;
				return Get(Edited).Trigger == EStateTreeTransitionTrigger::OnEvent && Event.Tag == EventTag && Event.PayloadStruct == nullptr;
			}));
		AITEST_TRUE(TEXT("The required event is set to a payload struct alone"), Sets([&Idle, Edited, Payload]() { Idle.K2_SetTransitionRequiredEvent(Edited, FGameplayTag(), Payload, false); },
			[&Get, Edited, Payload]()
			{
				const FStateTreeEventDesc& Event = Get(Edited).RequiredEvent;
				return !Event.Tag.IsValid() && Event.PayloadStruct == Payload && !Event.bConsumeEventOnSelect;
			}));
		AITEST_TRUE(TEXT("A required event with neither a tag nor a payload struct raises"), RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionRequiredEvent(Edited, FGameplayTag(), nullptr, true); },
			TEXT("Pass the event tag or the payload struct of the On Event transition in state 'Root/Idle'; got neither.")));
		AITEST_TRUE(TEXT("Another trigger keeps the required event, as the details panel does when it hides it"),
			Sets([&Idle, Edited]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnTick, FGameplayTag(), nullptr); },
			[&Get, Edited, Payload]() { return Get(Edited).Trigger == EStateTreeTransitionTrigger::OnTick && Get(Edited).RequiredEvent.PayloadStruct == Payload; }));
		AITEST_TRUE(TEXT("A required event on another trigger raises"), RaisesAndKeeps([&Idle, Edited, EventTag]() { Idle.K2_SetTransitionRequiredEvent(Edited, EventTag, nullptr, true); },
			TEXT("Only an On Event transition takes a required event; this transition in state 'Root/Idle' is on 'EStateTreeTransitionTrigger::OnTick'.")));
		AITEST_TRUE(TEXT("On Event is set with a payload struct and no tag"),
			Sets([&Idle, Edited, EventTag]()
			{
				// The first call clears the hidden payload struct and leaves a tag, so the last call alone must clear the tag and set the struct.
				Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnEvent, EventTag, nullptr);
				Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnTick, FGameplayTag(), nullptr);
				Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnEvent, FGameplayTag(), FTestTask_PrintValueInstanceData::StaticStruct());
			},
			[&Get, Edited, Payload]()
			{
				const FStateTreeEventDesc& Event = Get(Edited).RequiredEvent;
				return Get(Edited).Trigger == EStateTreeTransitionTrigger::OnEvent && !Event.Tag.IsValid() && Event.PayloadStruct == Payload;
			}));
		AITEST_TRUE(TEXT("The trigger is set back to On Tick"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnTick, FGameplayTag(), nullptr); },
			[&Get, Edited]() { return Get(Edited).Trigger == EStateTreeTransitionTrigger::OnTick; }));
		AITEST_TRUE(TEXT("The hidden None trigger raises"), RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::None, FGameplayTag(), nullptr); },
			TEXT("'EStateTreeTransitionTrigger::None' is not a transition trigger.")));
		AITEST_TRUE(TEXT("An event tag on another trigger raises"), RaisesAndKeeps([&Idle, Edited, EventTag]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnTick, EventTag, nullptr); },
			FString::Printf(TEXT("Only an On Event transition takes an event tag; got 'EStateTreeTransitionTrigger::OnTick' with tag '%s'."), *EventTag.ToString())));
		AITEST_TRUE(TEXT("On Event without a tag or a payload struct raises"), RaisesAndKeeps([&Idle, Completed]() { Idle.K2_SetTransitionTrigger(Completed, EStateTreeTransitionTrigger::OnEvent, FGameplayTag(), nullptr); },
			TEXT("Pass the event tag or the payload struct of the On Event transition in state 'Root/Idle'; got neither.")));
		AITEST_TRUE(TEXT("A payload struct on another trigger raises"), RaisesAndKeeps([&Idle, Edited, Payload]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnTick, FGameplayTag(), Payload); },
			FString::Printf(TEXT("Only an On Event transition takes an event payload struct; got 'EStateTreeTransitionTrigger::OnTick' with struct '%s'."), *Payload->GetName())));
		AITEST_TRUE(TEXT("A completion trigger on a transition of type None raises"), RaisesAndKeeps([&Idle, GoesNowhere]() { Idle.K2_SetTransitionTrigger(GoesNowhere, EStateTreeTransitionTrigger::OnStateCompleted, FGameplayTag(), nullptr); },
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateCompleted' must go somewhere; type 'EStateTreeTransitionType::None' is only for the other triggers.")));

		// Delay
		AITEST_TRUE(TEXT("The delay is set"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionDelay(Edited, true, 1.5f, 0.5f); },
			[&Get, Edited]() { return Get(Edited).bDelayTransition && Get(Edited).DelayDuration == 1.5f && Get(Edited).DelayRandomVariance == 0.5f; }));
		AITEST_TRUE(TEXT("A delay on a completion trigger raises"), RaisesAndKeeps([&Idle, Completed]() { Idle.K2_SetTransitionDelay(Completed, true, 1.0f, 0.0f); },
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateCompleted' has no delay; set it on a transition with another trigger in state 'Root/Idle'.")));
		AITEST_TRUE(TEXT("A negative duration raises"), RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionDelay(Edited, true, -1.0f, 0.0f); },
			TEXT("The transition delay's duration must be 0 to 25 seconds; got -1.")));
		AITEST_TRUE(TEXT("A random variance past the details panel's range raises"), RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionDelay(Edited, true, 1.0f, 30.0f); },
			TEXT("The transition delay's random variance must be 0 to 25 seconds; got 30.")));
		AITEST_TRUE(TEXT("A completion trigger turns the delay off, as in the details panel"),
			Sets([&Idle, Edited]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnStateSucceeded, FGameplayTag(), nullptr); },
			[&Get, Edited]() { return Get(Edited).Trigger == EStateTreeTransitionTrigger::OnStateSucceeded && !Get(Edited).bDelayTransition; }));
		AITEST_TRUE(TEXT("The trigger is set back to On Tick again"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionTrigger(Edited, EStateTreeTransitionTrigger::OnTick, FGameplayTag(), nullptr); },
			[&Get, Edited]() { return Get(Edited).Trigger == EStateTreeTransitionTrigger::OnTick; }));

		// Priority
		AITEST_TRUE(TEXT("The priority is set"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionPriority(Edited, EStateTreeTransitionPriority::High); },
			[&Get, Edited]() { return Get(Edited).Priority == EStateTreeTransitionPriority::High; }));
		AITEST_TRUE(TEXT("The hidden priority None raises"), RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionPriority(Edited, EStateTreeTransitionPriority::None); },
			TEXT("'EStateTreeTransitionPriority::None' is not a transition priority.")));
		AITEST_TRUE(TEXT("A priority on a completion trigger raises"), RaisesAndKeeps([&Idle, Completed]() { Idle.K2_SetTransitionPriority(Completed, EStateTreeTransitionPriority::High); },
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateCompleted' has no priority; set it on a transition with another trigger in state 'Root/Idle'.")));

		// Target
		AITEST_TRUE(TEXT("The target is set to a state"), Sets([&Idle, Edited, &Combat]() { Idle.K2_SetTransitionTarget(Edited, EStateTreeTransitionType::GotoState, &Combat); },
			[&Get, Edited, &Combat]()
			{
				const FStateTreeStateLink& Link = Get(Edited).State;
				return Link.LinkType == EStateTreeTransitionType::GotoState && Link.ID == Combat.ID && Link.Name == Combat.Name;
			}));
		AITEST_TRUE(TEXT("The target is set to a type without a state"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionTarget(Edited, EStateTreeTransitionType::Succeeded, nullptr); },
			[&Get, Edited]() { return Get(Edited).State.LinkType == EStateTreeTransitionType::Succeeded && !Get(Edited).State.ID.IsValid(); }));
		AITEST_TRUE(TEXT("A Go To State without a target raises"), RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionTarget(Edited, EStateTreeTransitionType::GotoState, nullptr); },
			TEXT("Pass the target state of the Go To State transition on state 'Root/Idle'; got None.")));
		AITEST_TRUE(TEXT("A target on a type that takes none raises"), RaisesAndKeeps([&Idle, Edited, &Combat]() { Idle.K2_SetTransitionTarget(Edited, EStateTreeTransitionType::Succeeded, &Combat); },
			TEXT("Only a Go To State transition takes a target state; got 'EStateTreeTransitionType::Succeeded' with state 'Root/Combat'.")));
		AITEST_TRUE(TEXT("A target that cannot be selected raises"), RaisesAndKeeps([&Idle, Edited, &Unselectable]() { Idle.K2_SetTransitionTarget(Edited, EStateTreeTransitionType::GotoState, &Unselectable); },
			TEXT("State 'Root/Unselectable' cannot be selected (its selection behavior is None), so a transition cannot go to it.")));
		AITEST_TRUE(TEXT("Type None on a completion trigger raises"), RaisesAndKeeps([&Idle, Completed]() { Idle.K2_SetTransitionTarget(Completed, EStateTreeTransitionType::None, nullptr); },
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateCompleted' must go somewhere; type 'EStateTreeTransitionType::None' is only for the other triggers.")));

		// Reactivation, which the default editor schema hides
		AITEST_TRUE(TEXT("Reactivation raises when the editor schema does not allow it"),
			RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionReactivateTargetState(Edited, EStateTreeTransitionChangeTypeRules::ForceChanged); },
			FString::Printf(TEXT("The editor schema of %s does not allow transitions to set target-state reactivation."), *TreeName)));
		EditorData->EditorSchema = NewObject<UStateTreeTestReactivationEditorSchema>(EditorData);
		// As in the details panel, only for a target the state is nested in.
		AITEST_TRUE(TEXT("Reactivation on a transition without a target state raises"),
			RaisesAndKeeps([&Idle, Edited]() { Idle.K2_SetTransitionReactivateTargetState(Edited, EStateTreeTransitionChangeTypeRules::ForceChanged); },
			TEXT("Target-state reactivation applies only to a transition to state 'Root/Idle' or to a state it is nested in; this transition goes to 'EStateTreeTransitionType::Succeeded'.")));
		AITEST_TRUE(TEXT("Reactivation on a transition to a sibling state raises"),
			RaisesAndKeeps([&Idle, Completed]() { Idle.K2_SetTransitionReactivateTargetState(Completed, EStateTreeTransitionChangeTypeRules::ForceChanged); },
			TEXT("Target-state reactivation applies only to a transition to state 'Root/Idle' or to a state it is nested in; this transition goes to state 'Root/Combat'.")));
		const FGuid ToParent = Idle.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root).ID;
		AITEST_TRUE(TEXT("Reactivation is set on a transition to a parent state"),
			Sets([&Idle, ToParent]() { Idle.K2_SetTransitionReactivateTargetState(ToParent, EStateTreeTransitionChangeTypeRules::ForceChanged); },
			[&Get, ToParent]() { return Get(ToParent).ReactivateTargetState == EStateTreeTransitionChangeTypeRules::ForceChanged; }));
		const FGuid ToSelf = Idle.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Idle).ID;
		AITEST_TRUE(TEXT("Reactivation is set on a transition to the state itself"),
			Sets([&Idle, ToSelf]() { Idle.K2_SetTransitionReactivateTargetState(ToSelf, EStateTreeTransitionChangeTypeRules::ForceSustained); },
			[&Get, ToSelf]() { return Get(ToSelf).ReactivateTargetState == EStateTreeTransitionChangeTypeRules::ForceSustained; }));

		// A state in a subtree is nested in the states that link to the subtree.
		UStateTreeState& SubTree = EditorData->AddSubTree(FName("Sub"));
		SubTree.Type = EStateTreeStateType::Subtree;
		UStateTreeState& InSubTree = SubTree.AddChildState(FName("InSub"));
		UStateTreeState& Link = Combat.AddChildState(FName("Link"), EStateTreeStateType::Linked);
		Link.SetLinkedState(SubTree.GetLinkToState());
		const FGuid ToLinkParent = InSubTree.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Combat).ID;
		AITEST_TRUE(TEXT("Reactivation is set on a transition to the parent of a state that links to the subtree"), Succeeds([&InSubTree, ToLinkParent]()
			{
				InSubTree.K2_SetTransitionReactivateTargetState(ToLinkParent, EStateTreeTransitionChangeTypeRules::ForceChanged);
				const FStateTreeTransition* Transition = InSubTree.GetTransitionByID(ToLinkParent);
				return Transition && Transition->ReactivateTargetState == EStateTreeTransitionChangeTypeRules::ForceChanged;
			}));

		// A tree validation has not yet given an editor schema follows the editor schema its schema registers, which validation would create.
		{
			UStateTree& UnvalidatedTree = NewStateTree();
			UStateTreeEditorData* UnvalidatedData = Cast<UStateTreeEditorData>(UnvalidatedTree.EditorData);
			AITEST_NOT_NULL(TEXT("The unvalidated tree has editor data"), UnvalidatedData);
			UnvalidatedData->Schema = NewObject<UStateTreeTestSchema2>(UnvalidatedData);
			AITEST_NULL(TEXT("The unvalidated tree has no editor schema"), UnvalidatedData->EditorSchema.Get());
			UStateTreeState& UnvalidatedRoot = UnvalidatedData->AddSubTree(FName("Root"));
			const FGuid ToItself = UnvalidatedRoot.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &UnvalidatedRoot).ID;
			FStateTreeEditorModule::GetModule().RegisterEditorSchemaClass(UStateTreeTestSchema2::StaticClass(), UStateTreeTestReactivationEditorSchema::StaticClass());
			ON_SCOPE_EXIT
			{
				FStateTreeEditorModule::GetModule().UnregisterEditorSchemaClass(UStateTreeTestSchema2::StaticClass());
			};
			AITEST_TRUE(TEXT("Reactivation is set when the registered editor schema allows it"), Succeeds([&UnvalidatedRoot, ToItself]()
				{
					UnvalidatedRoot.K2_SetTransitionReactivateTargetState(ToItself, EStateTreeTransitionChangeTypeRules::ForceChanged);
					const FStateTreeTransition* Transition = UnvalidatedRoot.GetTransitionByID(ToItself);
					return Transition && Transition->ReactivateTargetState == EStateTreeTransitionChangeTypeRules::ForceChanged;
				}));
			// An editor schema of another class than the schema registers is converted by validation, so the registered class decides.
			UnvalidatedData->EditorSchema = NewObject<UStateTreeEditorSchema>(UnvalidatedData);
			AITEST_TRUE(TEXT("Reactivation follows the registered editor schema over an editor schema of another class"), Succeeds([&UnvalidatedRoot, ToItself]()
				{
					UnvalidatedRoot.K2_SetTransitionReactivateTargetState(ToItself, EStateTreeTransitionChangeTypeRules::ForceSustained);
					const FStateTreeTransition* Transition = UnvalidatedRoot.GetTransitionByID(ToItself);
					return Transition && Transition->ReactivateTargetState == EStateTreeTransitionChangeTypeRules::ForceSustained;
				}));
		}

		// The nested-state visit cannot follow a linked state that links to nothing, so the setting is refused rather than ensuring.
		UStateTreeState& Unlinked = Combat.AddChildState(FName("Unlinked"), EStateTreeStateType::Linked);
		AITEST_TRUE(TEXT("Reactivation raises while the tree has a linked state that links to nothing"),
			RaisesAndKeeps([&Idle, ToParent]() { Idle.K2_SetTransitionReactivateTargetState(ToParent, EStateTreeTransitionChangeTypeRules::Default); },
			FString::Printf(TEXT("Linked state 'Root/Combat/Unlinked' links to no state in %s; link it or change its type before setting target-state reactivation."), *TreeName)));
		AITEST_TRUE(TEXT("The unlinked state is removed"), Combat.K2_RemoveChildState(&Unlinked));

		// Setting the value a transition already has changes nothing: no transaction, no notification of a change.
		const int32 TransactionsBefore = GEditor->Trans->GetQueueLength();
		const FString TransitionsBefore = Private::DescribeTransitions(Idle.Transitions);
		AITEST_TRUE(TEXT("Setting the current priority succeeds"), Succeeds([&Idle, Edited]()
			{
				Idle.K2_SetTransitionPriority(Edited, EStateTreeTransitionPriority::High);
				return true;
			}));
		AITEST_TRUE(TEXT("Setting the current target succeeds"), Succeeds([&Idle, Edited]()
			{
				Idle.K2_SetTransitionTarget(Edited, EStateTreeTransitionType::Succeeded, nullptr);
				return true;
			}));
		AITEST_EQUAL(TEXT("Setting current values opens no transaction"), GEditor->Trans->GetQueueLength(), TransactionsBefore);
		AITEST_EQUAL(TEXT("Setting current values changes no transition"), Private::DescribeTransitions(Idle.Transitions), TransitionsBefore);
		AITEST_TRUE(TEXT("A refused value raises even when it is the current one"),
			RaisesAndKeeps([&Idle, Completed]() { Idle.K2_SetTransitionPriority(Completed, EStateTreeTransitionPriority::Normal); },
			TEXT("A transition on 'EStateTreeTransitionTrigger::OnStateCompleted' has no priority; set it on a transition with another trigger in state 'Root/Idle'.")));
		AITEST_TRUE(TEXT("Setting a new value opens a transaction"), Succeeds([&Idle, Edited]()
			{
				Idle.K2_SetTransitionPriority(Edited, EStateTreeTransitionPriority::Low);
				return true;
			}));
		AITEST_EQUAL(TEXT("The new value is in one transaction"), GEditor->Trans->GetQueueLength(), TransactionsBefore + 1);

		// Enabling
		AITEST_TRUE(TEXT("The transition is disabled"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionEnabled(Edited, false); }, [&Get, Edited]() { return !Get(Edited).bTransitionEnabled; }));
		AITEST_TRUE(TEXT("The transition is enabled again"), Sets([&Idle, Edited]() { Idle.K2_SetTransitionEnabled(Edited, true); }, [&Get, Edited]() { return Get(Edited).bTransitionEnabled; }));
		AITEST_TRUE(TEXT("Setting a transition that does not exist raises"), RaisesAndKeeps([&Idle, UnknownID]() { Idle.K2_SetTransitionEnabled(UnknownID, false); },
			FString::Printf(TEXT("No transition with ID '%s' in state 'Root/Idle'."), *Unknown)));

		// C++ callers outside a script frame get no change and no error.
		const FString BeforeCpp = Private::DescribeTransitions(Idle.Transitions);
		AITEST_TRUE(TEXT("A refused setting from C++"), FailsSilentlyFromCpp([&Idle, Completed]() { Idle.K2_SetTransitionPriority(Completed, EStateTreeTransitionPriority::High); return false; }));
		AITEST_TRUE(TEXT("An unknown transition from C++"), FailsSilentlyFromCpp([&Idle, UnknownID]() { return Idle.K2_GetTransition(UnknownID).ID.IsValid(); }));
		AITEST_EQUAL(TEXT("Nothing was changed from C++"), Private::DescribeTransitions(Idle.Transitions), BeforeCpp);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_K2Scripting_TransitionSettings, "System.StateTree.K2Scripting.TransitionSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_K2Scripting_UndoRedo : FStateTreeTestBase
{
	/** Runs Edit in its own transaction, then checks that one undo restores the tree and one redo applies the edit again. */
	bool UndoesAndRedoes(const TCHAR* What, const UStateTreeEditorData& EditorData, TFunctionRef<void()> Edit)
	{
		const FString Before = Private::DescribeTree(EditorData);
		{
			FScopedTransaction Transaction(FText::FromString(What));
			Edit();
		}
		const FString After = Private::DescribeTree(EditorData);
		AITEST_TRUE(*FString::Printf(TEXT("%s changes the tree"), What), After != Before);
		AITEST_TRUE(*FString::Printf(TEXT("%s can be undone"), What), GEditor->UndoTransaction());
		AITEST_EQUAL(*FString::Printf(TEXT("Undoing %s restores the tree"), What), Private::DescribeTree(EditorData), Before);
		AITEST_TRUE(*FString::Printf(TEXT("%s can be redone"), What), GEditor->RedoTransaction());
		AITEST_EQUAL(*FString::Printf(TEXT("Redoing %s applies it again"), What), Private::DescribeTree(EditorData), After);
		return true;
	}

	/** Runs Set in its own transaction and checks Read before, after, after undo and after redo. */
	bool SetUndoesAndRedoes(const TCHAR* What, TFunctionRef<bool()> Set, TFunctionRef<TOptional<int32>()> Read, const int32 Old, const int32 New)
	{
		AITEST_TRUE(*FString::Printf(TEXT("%s starts at the old value"), What), Read() == Old);
		{
			FScopedTransaction Transaction(FText::FromString(What));
			AITEST_TRUE(*FString::Printf(TEXT("%s succeeds"), What), Set());
		}
		AITEST_TRUE(*FString::Printf(TEXT("%s stores the new value"), What), Read() == New);
		AITEST_TRUE(*FString::Printf(TEXT("%s can be undone"), What), GEditor->UndoTransaction());
		AITEST_TRUE(*FString::Printf(TEXT("Undoing %s restores the old value"), What), Read() == Old);
		AITEST_TRUE(*FString::Printf(TEXT("%s can be redone"), What), GEditor->RedoTransaction());
		AITEST_TRUE(*FString::Printf(TEXT("Redoing %s stores the new value again"), What), Read() == New);
		return true;
	}

	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		AITEST_NOT_NULL(TEXT("The transaction buffer exists"), GEditor->Trans.Get());
		AITEST_FALSE(TEXT("No user transaction is active"), GEditor->Trans->IsActive() || GIsTransacting);
		const TStrongObjectPtr<UTransactor> OriginalTransactions(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestTransactions(NewObject<UTransBuffer>());
		TestTransactions->Initialize(8 * 1024 * 1024);
		GEditor->Trans = TestTransactions.Get();
		ON_SCOPE_EXIT
		{
			GEditor->Trans = OriginalTransactions.Get();
		};

		const Private::FBlueprintNodeClasses Classes = Private::MakeBlueprintNodeClasses();
		AITEST_TRUE(TEXT("The Blueprint node classes are created"), Classes.Task && Classes.Condition && Classes.Consideration && Classes.Evaluator);
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		EditorData->SetFlags(RF_Transactional);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState& ChildA = Root.AddChildState(FName("A"));
		UStateTreeState& ChildB = Root.AddChildState(FName("B"));
		const FGuid TaskA = Root.AddTask<FTestTask_PrintValue>(FName("TaskA")).ID;
		const FGuid TaskB = Root.AddTask<FTestTask_PrintValue>(FName("TaskB")).ID;
		const FGuid ConditionA = Root.AddEnterCondition<FTestCondition_PrintValue>().ID;
		const FGuid ConsiderationA = Root.AddConsideration<FStateTreeFloatInputConsideration>().ID;
		const FGuid EvaluatorA = EditorData->AddEvaluator<FTestEval_A>().ID;
		const FGuid GlobalTaskA = EditorData->AddGlobalTask<FTestTask_PrintValue>(FName("GlobalA")).ID;
		const FGuid GlobalTaskB = EditorData->AddGlobalTask<FTestTask_PrintValue>(FName("GlobalB")).ID;

		// States
		UStateTreeState* Added = nullptr;
		AITEST_TRUE(TEXT("Add child state"), UndoesAndRedoes(TEXT("Add child state"), *EditorData, [&Root, &Added]() { Added = Root.K2_AddChildState(FName("Added"), EStateTreeStateType::State); }));
		AITEST_NOT_NULL(TEXT("The child is added"), Added);
		AITEST_TRUE(TEXT("The child added again by redo keeps its name"), Added->Name == FName("Added"));
		AITEST_TRUE(TEXT("The child added again by redo keeps its parent"), Added->Parent == &Root);
		AITEST_TRUE(TEXT("Move child state"), UndoesAndRedoes(TEXT("Move child state"), *EditorData, [&Root, &ChildA]() { Root.K2_MoveChildState(&ChildA, 1); }));
		// A binding into a node of the removed state is removed with it, and restored by undo.
		const FGuid ChildBTask = ChildB.AddTask<FTestTask_PrintValue>(FName("ChildBTask")).ID;
		EditorData->AddPropertyBinding(FPropertyBindingPath(TaskB, FName("OutputValue")), FPropertyBindingPath(ChildBTask, FName("Value")));
		AITEST_EQUAL(TEXT("The binding into the child's task exists"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("Remove child state"), UndoesAndRedoes(TEXT("Remove child state"), *EditorData, [&Root, &ChildB]() { Root.K2_RemoveChildState(&ChildB); }));
		AITEST_TRUE(TEXT("Removing a child state removes the bindings into its nodes"), EditorData->GetBindings().IsEmpty());
		AITEST_TRUE(TEXT("The removal can be undone again"), GEditor->UndoTransaction());
		AITEST_TRUE(TEXT("Undo gives the removed child its parent back"), ChildB.Parent == &Root);
		AITEST_TRUE(TEXT("The removal can be redone again"), GEditor->RedoTransaction());
		AITEST_NULL(TEXT("Redo clears the removed child's parent"), ChildB.Parent.Get());

		UStateTreeState* AddedSubTree = nullptr;
		AITEST_TRUE(TEXT("Add subtree"), UndoesAndRedoes(TEXT("Add subtree"), *EditorData, [EditorData, &AddedSubTree]() { AddedSubTree = EditorData->K2_AddSubTree(FName("Second"), EStateTreeStateType::State); }));
		AITEST_TRUE(TEXT("Move subtree"), UndoesAndRedoes(TEXT("Move subtree"), *EditorData, [EditorData, AddedSubTree]() { EditorData->K2_MoveSubTree(AddedSubTree, 0); }));
		if (AddedSubTree == nullptr)
		{
			GetTestRunner().AddError(TEXT("The subtree is added"));
			return false;
		}
		const FGuid SubTreeTask = AddedSubTree->AddTask<FTestTask_PrintValue>(FName("SubTreeTask")).ID;
		EditorData->AddPropertyBinding(FPropertyBindingPath(TaskB, FName("OutputValue")), FPropertyBindingPath(SubTreeTask, FName("Value")));
		AITEST_EQUAL(TEXT("The binding into the subtree's task exists"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("Remove subtree"), UndoesAndRedoes(TEXT("Remove subtree"), *EditorData, [EditorData, AddedSubTree]() { EditorData->K2_RemoveSubTree(AddedSubTree); }));
		AITEST_TRUE(TEXT("Removing a subtree removes the bindings into its nodes"), EditorData->GetBindings().IsEmpty());

		// A scripted batch: several edits in one transaction undo and redo as one.
		UStateTreeState* Batch = nullptr;
		AITEST_TRUE(TEXT("Batch"), UndoesAndRedoes(TEXT("Batch of edits"), *EditorData, [&Root, &Batch]()
			{
				Batch = Root.K2_AddChildState(FName("Batch"), EStateTreeStateType::State);
				Batch->K2_AddTask(FTestTask_PrintValue::StaticStruct());
				Root.K2_MoveChildState(Batch, 0);
			}));
		AITEST_NOT_NULL(TEXT("The batch child is added"), Batch);
		AITEST_EQUAL(TEXT("Redo brings the batch child back with its task"), Batch->Tasks.Num(), 1);

		// Nodes on a state. As when the editor deletes a node, a binding into the removed task is removed with it, and restored by undo.
		EditorData->AddPropertyBinding(FPropertyBindingPath(TaskB, FName("OutputValue")), FPropertyBindingPath(TaskA, FName("Value")));
		AITEST_EQUAL(TEXT("The binding from TaskB into TaskA exists"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("Add task"), UndoesAndRedoes(TEXT("Add task"), *EditorData, [&Root]() { Root.K2_AddTask(FTestTask_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("Move task"), UndoesAndRedoes(TEXT("Move task"), *EditorData, [&Root, TaskB]() { Root.K2_MoveTask(TaskB, 0); }));
		AITEST_TRUE(TEXT("Remove task"), UndoesAndRedoes(TEXT("Remove task"), *EditorData, [&Root, TaskA]() { Root.K2_RemoveTask(TaskA); }));
		AITEST_TRUE(TEXT("Removing a task removes the bindings into it"), EditorData->GetBindings().IsEmpty());
		AITEST_TRUE(TEXT("Add enter condition"), UndoesAndRedoes(TEXT("Add enter condition"), *EditorData, [&Root]() { Root.K2_AddEnterCondition(FTestCondition_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("Move enter condition"), UndoesAndRedoes(TEXT("Move enter condition"), *EditorData, [&Root, ConditionA]() { Root.K2_MoveEnterCondition(ConditionA, 1); }));
		AITEST_TRUE(TEXT("Remove enter condition"), UndoesAndRedoes(TEXT("Remove enter condition"), *EditorData, [&Root, ConditionA]() { Root.K2_RemoveEnterCondition(ConditionA); }));
		AITEST_TRUE(TEXT("Add consideration"), UndoesAndRedoes(TEXT("Add consideration"), *EditorData, [&Root]() { Root.K2_AddConsideration(FStateTreeFloatInputConsideration::StaticStruct()); }));
		AITEST_TRUE(TEXT("Move consideration"), UndoesAndRedoes(TEXT("Move consideration"), *EditorData, [&Root, ConsiderationA]() { Root.K2_MoveConsideration(ConsiderationA, 1); }));
		AITEST_TRUE(TEXT("Remove consideration"), UndoesAndRedoes(TEXT("Remove consideration"), *EditorData, [&Root, ConsiderationA]() { Root.K2_RemoveConsideration(ConsiderationA); }));

		// Transitions and their conditions
		FGuid AddedTransition;
		AITEST_TRUE(TEXT("Add transition"), UndoesAndRedoes(TEXT("Add transition"), *EditorData, [&Root, &ChildA, &AddedTransition]()
			{
				AddedTransition = Root.K2_AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &ChildA, FGameplayTag());
			}));
		AITEST_NOT_NULL(TEXT("Redo brings the transition back"), Root.GetTransitionByID(AddedTransition));
		const FGuid SecondTransition = Root.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded).ID;
		AITEST_TRUE(TEXT("Move transition"), UndoesAndRedoes(TEXT("Move transition"), *EditorData, [&Root, SecondTransition]() { Root.K2_MoveTransition(SecondTransition, 0); }));
		const FGameplayTag EventTag = GetTestTag1();
		AITEST_TRUE(TEXT("Set transition trigger"), UndoesAndRedoes(TEXT("Set transition trigger"), *EditorData, [&Root, SecondTransition, EventTag]()
			{
				Root.K2_SetTransitionTrigger(SecondTransition, EStateTreeTransitionTrigger::OnEvent, EventTag, nullptr);
			}));
		AITEST_TRUE(TEXT("Set transition required event"), UndoesAndRedoes(TEXT("Set transition required event"), *EditorData, [&Root, SecondTransition, EventTag]()
			{
				Root.K2_SetTransitionRequiredEvent(SecondTransition, EventTag, FTestTask_PrintValueInstanceData::StaticStruct(), false);
			}));
		// To the state itself: Root has no parents, so only such a transition can set reactivation, below.
		AITEST_TRUE(TEXT("Set transition target"), UndoesAndRedoes(TEXT("Set transition target"), *EditorData, [&Root, SecondTransition]()
			{
				Root.K2_SetTransitionTarget(SecondTransition, EStateTreeTransitionType::GotoState, &Root);
			}));
		AITEST_TRUE(TEXT("Set transition priority"), UndoesAndRedoes(TEXT("Set transition priority"), *EditorData, [&Root, SecondTransition]()
			{
				Root.K2_SetTransitionPriority(SecondTransition, EStateTreeTransitionPriority::Critical);
			}));
		AITEST_TRUE(TEXT("Set transition delay"), UndoesAndRedoes(TEXT("Set transition delay"), *EditorData, [&Root, SecondTransition]()
			{
				Root.K2_SetTransitionDelay(SecondTransition, true, 2.0f, 1.0f);
			}));
		EditorData->EditorSchema = NewObject<UStateTreeTestReactivationEditorSchema>(EditorData);
		AITEST_TRUE(TEXT("Set transition reactivation"), UndoesAndRedoes(TEXT("Set transition reactivation"), *EditorData, [&Root, SecondTransition]()
			{
				Root.K2_SetTransitionReactivateTargetState(SecondTransition, EStateTreeTransitionChangeTypeRules::ForceSustained);
			}));
		AITEST_TRUE(TEXT("Set transition enabled"), UndoesAndRedoes(TEXT("Set transition enabled"), *EditorData, [&Root, SecondTransition]()
			{
				Root.K2_SetTransitionEnabled(SecondTransition, false);
			}));
		FGuid TransitionCondition;
		AITEST_TRUE(TEXT("Add transition condition"), UndoesAndRedoes(TEXT("Add transition condition"), *EditorData, [&Root, AddedTransition, &TransitionCondition]()
			{
				TransitionCondition = Root.K2_AddTransitionCondition(AddedTransition, FTestCondition_PrintValue::StaticStruct());
			}));
		const FGuid SecondCondition = Root.K2_AddTransitionCondition(AddedTransition, FTestCondition_PrintValue::StaticStruct());
		AITEST_TRUE(TEXT("Move transition condition"), UndoesAndRedoes(TEXT("Move transition condition"), *EditorData, [&Root, AddedTransition, TransitionCondition]() { Root.K2_MoveTransitionCondition(AddedTransition, TransitionCondition, 1); }));
		AITEST_TRUE(TEXT("Remove transition condition"), UndoesAndRedoes(TEXT("Remove transition condition"), *EditorData, [&Root, AddedTransition, TransitionCondition]() { Root.K2_RemoveTransitionCondition(AddedTransition, TransitionCondition); }));
		// A binding into a condition of the removed transition is removed with it, and restored by undo.
		EditorData->AddPropertyBinding(FPropertyBindingPath(TaskB, FName("OutputValue")), FPropertyBindingPath(SecondCondition, FName("Value")));
		AITEST_EQUAL(TEXT("The binding into the transition's condition exists"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("Remove transition"), UndoesAndRedoes(TEXT("Remove transition"), *EditorData, [&Root, AddedTransition]() { Root.K2_RemoveTransition(AddedTransition); }));
		AITEST_TRUE(TEXT("Removing a transition removes the bindings into its conditions"), EditorData->GetBindings().IsEmpty());

		// Nodes on the tree
		AITEST_TRUE(TEXT("Add evaluator"), UndoesAndRedoes(TEXT("Add evaluator"), *EditorData, [EditorData]() { EditorData->K2_AddEvaluator(FTestEval_A::StaticStruct()); }));
		AITEST_TRUE(TEXT("Move evaluator"), UndoesAndRedoes(TEXT("Move evaluator"), *EditorData, [EditorData, EvaluatorA]() { EditorData->K2_MoveEvaluator(EvaluatorA, 1); }));
		AITEST_TRUE(TEXT("Remove evaluator"), UndoesAndRedoes(TEXT("Remove evaluator"), *EditorData, [EditorData, EvaluatorA]() { EditorData->K2_RemoveEvaluator(EvaluatorA); }));
		AITEST_TRUE(TEXT("Add global task"), UndoesAndRedoes(TEXT("Add global task"), *EditorData, [EditorData]() { EditorData->K2_AddGlobalTask(FTestTask_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("Move global task"), UndoesAndRedoes(TEXT("Move global task"), *EditorData, [EditorData, GlobalTaskA]() { EditorData->K2_MoveGlobalTask(GlobalTaskA, 1); }));
		AITEST_TRUE(TEXT("Remove global task"), UndoesAndRedoes(TEXT("Remove global task"), *EditorData, [EditorData, GlobalTaskA]() { EditorData->K2_RemoveGlobalTask(GlobalTaskA); }));

		// Blueprint nodes, which also create an instance object. The test schema allows no Blueprint class; without a schema any is allowed.
		EditorData->Schema = nullptr;
		FGuid BlueprintTask;
		AITEST_TRUE(TEXT("Add Blueprint task"), UndoesAndRedoes(TEXT("Add Blueprint task"), *EditorData, [&Root, &Classes, &BlueprintTask]() { BlueprintTask = Root.K2_AddBlueprintTask(Classes.Task); }));
		const FStateTreeEditorNode* BlueprintTaskNode = Root.Tasks.FindByPredicate([BlueprintTask](const FStateTreeEditorNode& Node) { return Node.ID == BlueprintTask; });
		AITEST_NOT_NULL(TEXT("Redo brings the Blueprint task back"), BlueprintTaskNode);
		AITEST_TRUE(TEXT("The Blueprint task keeps its instance object"), BlueprintTaskNode->InstanceObject && BlueprintTaskNode->InstanceObject->IsA(Classes.Task));
		AITEST_TRUE(TEXT("Add Blueprint enter condition"), UndoesAndRedoes(TEXT("Add Blueprint enter condition"), *EditorData, [&Root, &Classes]() { Root.K2_AddBlueprintEnterCondition(Classes.Condition); }));
		AITEST_TRUE(TEXT("Add Blueprint consideration"), UndoesAndRedoes(TEXT("Add Blueprint consideration"), *EditorData, [&Root, &Classes]() { Root.K2_AddBlueprintConsideration(Classes.Consideration); }));
		AITEST_TRUE(TEXT("Add Blueprint transition condition"), UndoesAndRedoes(TEXT("Add Blueprint transition condition"), *EditorData, [&Root, SecondTransition, &Classes]() { Root.K2_AddBlueprintTransitionCondition(SecondTransition, Classes.Condition); }));
		AITEST_TRUE(TEXT("Add Blueprint evaluator"), UndoesAndRedoes(TEXT("Add Blueprint evaluator"), *EditorData, [EditorData, &Classes]() { EditorData->K2_AddBlueprintEvaluator(Classes.Evaluator); }));
		AITEST_TRUE(TEXT("Add Blueprint global task"), UndoesAndRedoes(TEXT("Add Blueprint global task"), *EditorData, [EditorData, &Classes]() { EditorData->K2_AddBlueprintGlobalTask(Classes.Task); }));

		// Node data set through the editing subsystem: on a state's node, on a tree's node, and on a property function.
		UStateTreeEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The editing subsystem exists"), EditingSubsystem);
		const auto FindNode = [EditorData](const FGuid ID) { return EditorData->FindNode(ID); };

		FTestTask_PrintValueInstanceData InstanceData;
		InstanceData.Value = 7;
		AITEST_TRUE(TEXT("Instance data on a state's task"), SetUndoesAndRedoes(TEXT("Set a task's instance data"),
			[EditingSubsystem, &StateTree, TaskB, &InstanceData]() { return EditingSubsystem->K2_SetNodeInstanceData(&StateTree, TaskB, FInstancedStruct::Make(InstanceData)); },
			[&FindNode, TaskB]() -> TOptional<int32>
			{
				const FStateTreeEditorNode* Node = FindNode(TaskB);
				const FTestTask_PrintValueInstanceData* Data = Node ? Node->Instance.GetPtr<FTestTask_PrintValueInstanceData>() : nullptr;
				return Data ? TOptional<int32>(Data->Value) : TOptional<int32>();
			}, 0, 7));

		AITEST_TRUE(TEXT("Instance data on a global task"), SetUndoesAndRedoes(TEXT("Set a global task's instance data"),
			[EditingSubsystem, &StateTree, GlobalTaskB, &InstanceData]() { return EditingSubsystem->K2_SetNodeInstanceData(&StateTree, GlobalTaskB, FInstancedStruct::Make(InstanceData)); },
			[&FindNode, GlobalTaskB]() -> TOptional<int32>
			{
				const FStateTreeEditorNode* Node = FindNode(GlobalTaskB);
				const FTestTask_PrintValueInstanceData* Data = Node ? Node->Instance.GetPtr<FTestTask_PrintValueInstanceData>() : nullptr;
				return Data ? TOptional<int32>(Data->Value) : TOptional<int32>();
			}, 0, 7));

		FTestTask_PrintValueExecutionRuntimeData RuntimeData;
		RuntimeData.Value = 5;
		AITEST_TRUE(TEXT("Execution runtime data on a state's task"), SetUndoesAndRedoes(TEXT("Set a task's execution runtime data"),
			[EditingSubsystem, &StateTree, TaskB, &RuntimeData]() { return EditingSubsystem->K2_SetNodeExecutionRuntimeData(&StateTree, TaskB, FInstancedStruct::Make(RuntimeData)); },
			[&FindNode, TaskB]() -> TOptional<int32>
			{
				const FStateTreeEditorNode* Node = FindNode(TaskB);
				const FTestTask_PrintValueExecutionRuntimeData* Data = Node ? Node->ExecutionRuntimeData.GetPtr<FTestTask_PrintValueExecutionRuntimeData>() : nullptr;
				return Data ? TOptional<int32>(Data->Value) : TOptional<int32>();
			}, 0, 5));

		const auto GetTaskBName = [&FindNode, TaskB]() -> FName
			{
				const FStateTreeEditorNode* Node = FindNode(TaskB);
				const FTestTask_PrintValue* Task = Node ? Node->Node.GetPtr<FTestTask_PrintValue>() : nullptr;
				return Task ? Task->Name : FName();
			};
		{
			FScopedTransaction Transaction(INVTEXT("Set node template data"));
			AITEST_TRUE(TEXT("Template data is set"), EditingSubsystem->K2_SetNodeTemplateData(&StateTree, TaskB, FInstancedStruct::Make(FTestTask_PrintValue(FName("Renamed")))));
		}
		AITEST_EQUAL(TEXT("The new template is stored"), GetTaskBName(), FName("Renamed"));
		AITEST_TRUE(TEXT("Setting template data can be undone"), GEditor->UndoTransaction());
		AITEST_EQUAL(TEXT("Undo restores the template"), GetTaskBName(), FName("TaskB"));
		AITEST_TRUE(TEXT("Setting template data can be redone"), GEditor->RedoTransaction());
		AITEST_EQUAL(TEXT("Redo stores the new template again"), GetTaskBName(), FName("Renamed"));

		// A property function bound to a state's task is stored in the editor data's bindings, not in the state.
		EditorData->AddPropertyBinding(FTestPropertyFunction::StaticStruct(), { FPropertyBindingPathSegment(FName("Result")) }, FPropertyBindingPath(TaskB, FName("Value")));
		const TArray<FStateTreeBindingInfo> Bindings = EditorData->GetBindings();
		AITEST_EQUAL(TEXT("The property function binding exists"), Bindings.Num(), 1);
		const FGuid FunctionID = Bindings[0].Binding.GetSourcePath().GetStructID();
		FTestPropertyFunction_InstanceData FunctionData;
		FunctionData.Input = 3;
		AITEST_TRUE(TEXT("Instance data on a property function"), SetUndoesAndRedoes(TEXT("Set a property function's instance data"),
			[EditingSubsystem, &StateTree, FunctionID, &FunctionData]() { return EditingSubsystem->K2_SetNodeInstanceData(&StateTree, FunctionID, FInstancedStruct::Make(FunctionData)); },
			[&FindNode, FunctionID]() -> TOptional<int32>
			{
				const FStateTreeEditorNode* Node = FindNode(FunctionID);
				const FTestPropertyFunction_InstanceData* Data = Node ? Node->Instance.GetPtr<FTestPropertyFunction_InstanceData>() : nullptr;
				return Data ? TOptional<int32>(Data->Input) : TOptional<int32>();
			}, 0, 3));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_K2Scripting_UndoRedo, "System.StateTree.K2Scripting.UndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

} // namespace UE::StateTree::Tests
