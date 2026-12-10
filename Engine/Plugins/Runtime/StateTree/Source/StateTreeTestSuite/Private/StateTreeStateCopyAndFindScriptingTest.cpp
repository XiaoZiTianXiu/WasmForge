// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTypes.h"

#include "Conditions/StateTreeCommonConditions.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "StateTree.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeState.h"
#include "StateTreeTaskBase.h"

namespace UE::StateTree::Tests
{

struct FStateTreeTest_StateCopyAndFindScripting_ScriptExposure : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FName ScriptFunctions[] = { GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, DuplicateStates),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, CopyStates),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, PasteStates),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, FindInStateTree),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, FindNodesOfType) };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = UStateTreeEditingSubsystem::StaticClass()->FindFunctionByName(FunctionName);
			AITEST_NOT_NULL(*FString::Printf(TEXT("%s is reflected"), *FunctionName.ToString()), Function);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE(*FString::Printf(TEXT("%s is not exposed to Blueprints"), *FunctionName.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
		AITEST_TRUE(TEXT("The search result struct is exported to Python"), FStateTreeFindResult::StaticStruct()->HasMetaData(TEXT("PythonType")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_StateCopyAndFindScripting_ScriptExposure, "System.StateTree.StateCopyAndFindScripting.ScriptExposure");

struct FStateTreeTest_StateCopyAndFindScripting_DuplicateStates : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		EditorData.SetFlags(RF_Transactional);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		Root.SetFlags(RF_Transactional);
		UStateTreeState& StateA = Root.AddChildState(FName("A"));
		UStateTreeState& StateB = Root.AddChildState(FName("B"));
		UStateTreeState& ChildA1 = StateA.AddChildState(FName("A1"));
		const FGuid SourceTaskID = StateA.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetTaskID = ChildA1.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		EditorData.AddPropertyBinding(FPropertyBindingPath(SourceTaskID, FName("OutputValue")), FPropertyBindingPath(TargetTaskID, FName("Value")));
		StateA.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &ChildA1);
		StateA.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &StateB);

		AITEST_FALSE(TEXT("No user transaction is active"), GEditor->Trans->IsActive() || GIsTransacting);
		const TArray<UStateTreeState*> Copies = Subsystem->DuplicateStates(&StateTree, { &ChildA1, &StateA });
		AITEST_EQUAL(TEXT("A state inside another duplicated state is copied once, with its parent"), Copies.Num(), 1);
		UStateTreeState* Copy = Copies[0];
		AITEST_TRUE(TEXT("The copy goes right after the original"), Root.Children.Num() == 3 && Root.Children[1] == Copy);
		AITEST_TRUE(TEXT("The copy has a new ID and the original's contents"), Copy->ID != StateA.ID && Copy->Name == StateA.Name && Copy->Tasks.Num() == 1 && Copy->Children.Num() == 1);
		UStateTreeState* CopyChild = Copy->Children[0];
		AITEST_TRUE(TEXT("The copied child has a new ID and its parent is the copy"), CopyChild->ID != ChildA1.ID && CopyChild->Parent == Copy);
		AITEST_TRUE(TEXT("The copies have the originals' tasks and transitions"), Copy->Transitions.Num() == 2 && CopyChild->Tasks.Num() == 1);
		AITEST_TRUE(TEXT("The copied task has a new ID"), Copy->Tasks[0].ID != SourceTaskID);
		AITEST_EQUAL(TEXT("A transition into the copied subtree targets the copy's child"), Copy->Transitions[0].State.ID, CopyChild->ID);
		AITEST_EQUAL(TEXT("A transition out of the copied subtree keeps its target"), Copy->Transitions[1].State.ID, StateB.ID);
		const FGuid CopySourceID = Copy->Tasks[0].ID;
		const FGuid CopyTargetID = CopyChild->Tasks[0].ID;
		AITEST_TRUE(TEXT("The binding inside the subtree is copied between the copies"), EditorData.EditorBindings.GetBindings().ContainsByPredicate([CopySourceID, CopyTargetID](const FStateTreePropertyPathBinding& Binding)
			{
				return Binding.GetSourcePath().GetStructID() == CopySourceID && Binding.GetTargetPath().GetStructID() == CopyTargetID
					&& Binding.GetSourcePath().NumSegments() == 1 && Binding.GetSourcePath().GetSegments()[0].GetName() == FName("OutputValue")
					&& Binding.GetTargetPath().NumSegments() == 1 && Binding.GetTargetPath().GetSegments()[0].GetName() == FName("Value");
			}));

		AITEST_TRUE(TEXT("The duplication can be undone"), GEditor->UndoTransaction());
		AITEST_EQUAL(TEXT("Undo removes the copy"), Root.Children.Num(), 2);
		AITEST_FALSE(TEXT("Undo removes the copied binding"), EditorData.EditorBindings.GetBindings().ContainsByPredicate([CopySourceID](const FStateTreePropertyPathBinding& Binding)
			{
				return Binding.GetSourcePath().GetStructID() == CopySourceID;
			}));

		const TArray<UStateTreeState*> FromRepeated = Subsystem->DuplicateStates(&StateTree, { &StateB, &StateB });
		AITEST_TRUE(TEXT("A state listed twice is duplicated once"), FromRepeated.Num() == 1 && Root.Children.Num() == 3 && Root.Children[2] == FromRepeated[0]);

		const FString NoState = TEXT("Pass at least one state.");
		AITEST_EQUAL(TEXT("Duplicating nothing raises"), CaptureScriptErrors([Subsystem, &StateTree]() { Subsystem->DuplicateStates(&StateTree, {}); }), NoState);
		AITEST_EQUAL(TEXT("Duplicating in None raises"), CaptureScriptErrors([Subsystem, &StateA]() { Subsystem->DuplicateStates(nullptr, { &StateA }); }), FString(TEXT("Pass a State Tree; got None.")));
		UStateTree& OtherTree = NewStateTree();
		AITEST_EQUAL(TEXT("A state of another tree raises"), CaptureScriptErrors([Subsystem, &OtherTree, &StateA]() { Subsystem->DuplicateStates(&OtherTree, { &StateA }); }),
			FString::Printf(TEXT("State '%s' is not in State Tree '%s'."), *StateA.GetName(), *OtherTree.GetName()));
		AITEST_EQUAL(TEXT("A None state raises"), CaptureScriptErrors([Subsystem, &StateTree]() { Subsystem->DuplicateStates(&StateTree, { nullptr }); }),
			FString::Printf(TEXT("State 'None' is not in State Tree '%s'."), *StateTree.GetName()));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_StateCopyAndFindScripting_DuplicateStates, "System.StateTree.StateCopyAndFindScripting.DuplicateStates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_StateCopyAndFindScripting_CopyPasteStates : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& SourceTree = NewStateTree();
		UStateTreeEditorData& SourceData = *Cast<UStateTreeEditorData>(SourceTree.EditorData);
		UStateTreeState& SourceRoot = SourceData.AddSubTree(FName("Root"));
		UStateTreeState& Patrol = SourceRoot.AddChildState(FName("Patrol"));
		Patrol.AddChildState(FName("Walk"));
		const FGuid PatrolTaskID = Patrol.AddTask<FTestTask_Stand>(FName("Wait")).ID;

		const FString Text = Subsystem->CopyStates(&SourceTree, { &Patrol });
		AITEST_FALSE(TEXT("Copying gives text"), Text.IsEmpty());

		UStateTree& TargetTree = NewStateTree();
		UStateTreeEditorData& TargetData = *Cast<UStateTreeEditorData>(TargetTree.EditorData);
		UStateTreeState& TargetRoot = TargetData.AddSubTree(FName("Root"));
		TargetRoot.AddChildState(FName("Idle"));

		const TArray<UStateTreeState*> AsSubtree = Subsystem->PasteStates(&TargetTree, Text, nullptr, -1);
		AITEST_EQUAL(TEXT("One state is pasted"), AsSubtree.Num(), 1);
		AITEST_TRUE(TEXT("Pasting without a parent appends a subtree"), TargetData.SubTrees.Num() == 2 && TargetData.SubTrees[1] == AsSubtree[0]);
		AITEST_TRUE(TEXT("The pasted state is the copied one, with new IDs"), AsSubtree[0]->Name == FName("Patrol") && AsSubtree[0]->ID != Patrol.ID
			&& AsSubtree[0]->Children.Num() == 1 && AsSubtree[0]->Tasks.Num() == 1 && AsSubtree[0]->Tasks[0].ID != PatrolTaskID);
		AITEST_TRUE(TEXT("The pasted state is in the target tree"), TargetData.GetStateByID(AsSubtree[0]->ID) == AsSubtree[0] && SourceData.GetStateByID(AsSubtree[0]->ID) == nullptr);

		const TArray<UStateTreeState*> AsChild = Subsystem->PasteStates(&TargetTree, Text, &TargetRoot, 0);
		AITEST_TRUE(TEXT("Pasting into a state inserts at the index"), AsChild.Num() == 1 && TargetRoot.Children.Num() == 2 && TargetRoot.Children[0] == AsChild[0] && AsChild[0]->Parent == &TargetRoot);

		UStateTreeState& Rest = SourceRoot.AddChildState(FName("Rest"));
		const FString TwoStates = Subsystem->CopyStates(&SourceTree, { &Patrol, &Rest });
		const TArray<UStateTreeState*> Middle = Subsystem->PasteStates(&TargetTree, TwoStates, &TargetRoot, 1);
		AITEST_TRUE(TEXT("Several states are pasted in order at a middle index"), Middle.Num() == 2 && TargetRoot.Children.Num() == 4
			&& TargetRoot.Children[1] == Middle[0] && TargetRoot.Children[2] == Middle[1] && Middle[0]->Name == FName("Patrol") && Middle[1]->Name == FName("Rest"));

		const FString NoStates = TEXT("The text holds no State Tree states to paste; copy them with CopyStates or Copy in the State Tree view.");
		AITEST_EQUAL(TEXT("Text without states raises"), CaptureScriptErrors([Subsystem, &TargetTree]() { Subsystem->PasteStates(&TargetTree, TEXT("not states"), nullptr, -1); }), NoStates);
		const int32 SubTreesBefore = TargetData.SubTrees.Num();
		const FString BindingsOnly = TEXT("Begin Object Class=/Script/StateTreeEditorModule.StateTreeClipboardBindings Name=\"Bindings\"\r\nEnd Object\r\n");
		AITEST_EQUAL(TEXT("Text with only bindings raises"), CaptureScriptErrors([Subsystem, &TargetTree, &BindingsOnly]() { Subsystem->PasteStates(&TargetTree, BindingsOnly, nullptr, -1); }), NoStates);
		AITEST_EQUAL(TEXT("A refused paste adds nothing"), TargetData.SubTrees.Num(), SubTreesBefore);
		AITEST_EQUAL(TEXT("A parent from another tree raises"), CaptureScriptErrors([Subsystem, &TargetTree, &Text, &Patrol]() { Subsystem->PasteStates(&TargetTree, Text, &Patrol, -1); }),
			FString::Printf(TEXT("State '%s' is not in State Tree '%s'."), *Patrol.GetName(), *TargetTree.GetName()));
		AITEST_EQUAL(TEXT("An index past the end raises"), CaptureScriptErrors([Subsystem, &TargetTree, &Text, &TargetRoot]() { Subsystem->PasteStates(&TargetTree, Text, &TargetRoot, 5); }),
			FString(TEXT("Index 5 is out of range: State 'Root' has 4 children; pass 0 to 4, or -1 to append.")));
		AITEST_EQUAL(TEXT("Copying nothing raises"), CaptureScriptErrors([Subsystem, &SourceTree]() { Subsystem->CopyStates(&SourceTree, {}); }), FString(TEXT("Pass at least one state.")));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_StateCopyAndFindScripting_CopyPasteStates, "System.StateTree.StateCopyAndFindScripting.CopyPasteStates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_StateCopyAndFindScripting_Find : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& LinkedTree = NewStateTree();
		UStateTreeEditorData& LinkedData = *Cast<UStateTreeEditorData>(LinkedTree.EditorData);
		UStateTreeState& LinkedRoot = LinkedData.AddSubTree(FName("LinkedRoot"));
		UStateTreeState& Guard = LinkedRoot.AddChildState(FName("GuardPost"));

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		UStateTreeState& Patrol = Root.AddChildState(FName("Patrol"));
		TStateTreeEditorNode<FTestTask_Stand>& Task = Patrol.AddTask<FTestTask_Stand>(FName("WaitAtPoint"));
		Task.GetNode().TicksToCompletion = 4242;
		const FGuid ConditionID = Patrol.AddEnterCondition<FStateTreeCompareIntCondition>().ID;
		const FGuid GlobalTaskID = EditorData.AddGlobalTask<FTestTask_Stand>(FName("GlobalWait")).ID;
		UStateTreeState& Linked = Root.AddChildState(FName("UseGuard"), EStateTreeStateType::LinkedAsset);
		Linked.LinkedAsset = &LinkedTree;

		auto HasResult = [](const TArray<FStateTreeFindResult>& Results, TFunctionRef<bool(const FStateTreeFindResult&)> Predicate)
			{
				return Results.ContainsByPredicate(Predicate);
			};

		const TArray<FStateTreeFindResult> ByValue = Subsystem->FindInStateTree(&StateTree, TEXT("4242"));
		AITEST_TRUE(TEXT("A value inside a task's node data is found, with its state and node"), HasResult(ByValue, [&Patrol, &Task](const FStateTreeFindResult& Result)
			{
				return Result.StateID == Patrol.ID && Result.NodeID == Task.ID && Result.Value == TEXT("4242") && Result.PropertyPath.EndsWith(TEXT("TicksToCompletion"));
			}));

		const TArray<FStateTreeFindResult> ByStateName = Subsystem->FindInStateTree(&StateTree, TEXT("patrol"));
		AITEST_TRUE(TEXT("A state name is found ignoring case"), HasResult(ByStateName, [&Patrol](const FStateTreeFindResult& Result)
			{
				return Result.StateID == Patrol.ID && !Result.NodeID.IsValid() && Result.Value == TEXT("Patrol");
			}));
		AITEST_FALSE(TEXT("A child's parent pointer is not reported as a match"), HasResult(ByStateName, [](const FStateTreeFindResult& Result) { return Result.PropertyPath.EndsWith(TEXT("Parent")); }));

		const TArray<FStateTreeFindResult> ByType = Subsystem->FindInStateTree(&StateTree, TEXT("TestTask_Stand"));
		const FString StandPath = FTestTask_Stand::StaticStruct()->GetPathName();
		AITEST_TRUE(TEXT("A task type is found on the state's task"), HasResult(ByType, [&Task, &StandPath](const FStateTreeFindResult& Result) { return Result.NodeID == Task.ID && Result.Value == StandPath; }));
		AITEST_TRUE(TEXT("A task type is found on a global task"), HasResult(ByType, [GlobalTaskID, &StandPath](const FStateTreeFindResult& Result) { return Result.NodeID == GlobalTaskID && !Result.StateID.IsValid() && Result.Value == StandPath; }));
		AITEST_FALSE(TEXT("Only node types match, not instance data types"), HasResult(ByType, [](const FStateTreeFindResult& Result) { return Result.Value.Contains(TEXT("InstanceData")); }));
		const TArray<FStateTreeFindResult> ByDisplayName = Subsystem->FindInStateTree(&StateTree, FTestTask_Stand::StaticStruct()->GetDisplayNameText().ToString());
		AITEST_TRUE(TEXT("A task type is found by its display name"), HasResult(ByDisplayName, [&Task, &StandPath](const FStateTreeFindResult& Result) { return Result.NodeID == Task.ID && Result.Value == StandPath; }));

		const TArray<FStateTreeFindResult> InLinked = Subsystem->FindInStateTree(&StateTree, TEXT("GuardPost"));
		AITEST_TRUE(TEXT("A linked asset is searched too"), HasResult(InLinked, [&LinkedTree, &Guard](const FStateTreeFindResult& Result) { return Result.StateTree == &LinkedTree && Result.StateID == Guard.ID; }));
		AITEST_TRUE(TEXT("Text that matches nothing finds nothing"), Subsystem->FindInStateTree(&StateTree, TEXT("NoSuchTextAnywhere123")).IsEmpty());

		const TArray<FGuid> StandNodes = Subsystem->FindNodesOfType(&StateTree, FTestTask_Stand::StaticStruct());
		AITEST_TRUE(TEXT("Nodes of a task type are found, global ones included"), StandNodes.Num() == 2 && StandNodes.Contains(Task.ID) && StandNodes.Contains(GlobalTaskID));
		const TArray<FGuid> AllTasks = Subsystem->FindNodesOfType(&StateTree, FStateTreeTaskBase::StaticStruct());
		AITEST_TRUE(TEXT("A base type finds the derived nodes, and not conditions"), AllTasks.Num() == 2 && !AllTasks.Contains(ConditionID));
		AITEST_EQUAL(TEXT("Nodes of a condition type are found"), Subsystem->FindNodesOfType(&StateTree, FStateTreeCompareIntCondition::StaticStruct()), TArray<FGuid>({ ConditionID }));

		AITEST_EQUAL(TEXT("A type that is not a node raises"), CaptureScriptErrors([Subsystem, &StateTree]() { Subsystem->FindNodesOfType(&StateTree, UStateTreeState::StaticClass()); }),
			FString::Printf(TEXT("'%s' is not a State Tree node struct or Blueprint node class."), *UStateTreeState::StaticClass()->GetPathName()));
		AITEST_EQUAL(TEXT("A None type raises"), CaptureScriptErrors([Subsystem, &StateTree]() { Subsystem->FindNodesOfType(&StateTree, nullptr); }),
			FString(TEXT("'None' is not a State Tree node struct or Blueprint node class.")));
		AITEST_EQUAL(TEXT("Searching for nothing raises"), CaptureScriptErrors([Subsystem, &StateTree]() { Subsystem->FindInStateTree(&StateTree, FString()); }),
			FString(TEXT("Pass the text to search for; got an empty string.")));
		AITEST_EQUAL(TEXT("Searching None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->FindInStateTree(nullptr, TEXT("x")); }), FString(TEXT("Pass a State Tree; got None.")));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_StateCopyAndFindScripting_Find, "System.StateTree.StateCopyAndFindScripting.Find",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

} // UE::StateTree::Tests
