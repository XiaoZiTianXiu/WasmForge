// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestTypes.h"

#include "StateTreeConsiderationBase.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeState.h"

#include "Editor.h"

#define LOCTEXT_NAMESPACE "AITestSuite_StateTreeK2API"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::StateTree::Tests
{

struct FStateTreeTest_K2API_NullSafety : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		AITEST_FALSE(TEXT("Remove null SubTree should fail"), EditorData.K2_RemoveSubTree(nullptr));
		AITEST_FALSE(TEXT("Move null SubTree should fail"), EditorData.K2_MoveSubTree(nullptr, 0));

		AITEST_FALSE(TEXT("Add null Evaluator should fail"), EditorData.K2_AddEvaluator(nullptr).IsValid());
		AITEST_FALSE(TEXT("Add null Blueprint Evaluator should fail"), EditorData.K2_AddBlueprintEvaluator(nullptr).IsValid());
		AITEST_FALSE(TEXT("Move null Evaluator should fail"), EditorData.K2_MoveEvaluator(FGuid(), -1));
		AITEST_FALSE(TEXT("Remove null Evaluator should fail"), EditorData.K2_RemoveEvaluator(FGuid()));

		AITEST_FALSE(TEXT("Add null Global Task should fail"), EditorData.K2_AddGlobalTask(nullptr).IsValid());
		AITEST_FALSE(TEXT("Add null Blueprint Global Task should fail"), EditorData.K2_AddBlueprintGlobalTask(nullptr).IsValid());
		AITEST_FALSE(TEXT("Move null Global Task should fail"), EditorData.K2_MoveGlobalTask(FGuid(), -1));
		AITEST_FALSE(TEXT("Remove null Global Task should fail"), EditorData.K2_RemoveGlobalTask(FGuid()));

		UStateTreeState* SubTree1 = EditorData.K2_AddSubTree(FName("SubTree1"), EStateTreeStateType::State);

		AITEST_FALSE(TEXT("Remove null ChildState should fail"), SubTree1->K2_RemoveChildState(nullptr));
		AITEST_FALSE(TEXT("Move null ChildState should fail"), SubTree1->K2_MoveChildState(nullptr, 0));

		AITEST_FALSE(TEXT("Add null Condition should fail"), SubTree1->K2_AddEnterCondition(nullptr).IsValid());
		AITEST_FALSE(TEXT("Add null Blueprint Condition should fail"), SubTree1->K2_AddBlueprintEnterCondition(nullptr).IsValid());
		AITEST_FALSE(TEXT("Move null EnterCondition should fail"), SubTree1->K2_MoveEnterCondition(FGuid(), -1));
		AITEST_FALSE(TEXT("Remove null EnterCondition should fail"), SubTree1->K2_RemoveEnterCondition(FGuid()));

		AITEST_FALSE(TEXT("Add null Task should fail"), SubTree1->K2_AddTask(nullptr).IsValid());
		AITEST_FALSE(TEXT("Add null Blueprint Task should fail"), SubTree1->K2_AddBlueprintTask(nullptr).IsValid());
		AITEST_FALSE(TEXT("Move null Task should fail"), SubTree1->K2_MoveTask(FGuid(), -1));
		AITEST_FALSE(TEXT("Remove null Task should fail"), SubTree1->K2_RemoveTask(FGuid()));

		AITEST_FALSE(TEXT("Add null Consideration should fail"), SubTree1->K2_AddConsideration(nullptr).IsValid());
		AITEST_FALSE(TEXT("Add null Blueprint Consideration should fail"), SubTree1->K2_AddBlueprintConsideration(nullptr).IsValid());
		AITEST_FALSE(TEXT("Move null Consideration should fail"), SubTree1->K2_MoveConsideration(FGuid(), -1));
		AITEST_FALSE(TEXT("Remove null Consideration should fail"), SubTree1->K2_RemoveConsideration(FGuid()));

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_NullSafety, "System.StateTree.K2API.NullSafety");

struct FStateTreeTest_K2API_AddRemove_SubTree : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		// Test K2_AddSubTree
		UStateTreeState* SubTree1 = EditorData.K2_AddSubTree(FName("SubTree1"), EStateTreeStateType::State);
		AITEST_TRUE(TEXT("SubTree1 should be added"), SubTree1 != nullptr);
		AITEST_TRUE(TEXT("SubTree1 should be in list"), EditorData.SubTrees.Contains(SubTree1));

		UStateTreeState* SubTree2 = EditorData.K2_AddSubTree(FName("SubTree2"), EStateTreeStateType::State);
		AITEST_TRUE(TEXT("SubTree2 should be added"), SubTree2 != nullptr);
		AITEST_TRUE(TEXT("Should have 2 subtrees"), EditorData.SubTrees.Num() == 2);

		// Test K2_RemoveSubTree
		const bool bRemoveSuccess = EditorData.K2_RemoveSubTree(SubTree1);
		AITEST_TRUE(TEXT("Remove should succeed"), bRemoveSuccess);
		AITEST_FALSE(TEXT("SubTree1 should be removed"), EditorData.SubTrees.Contains(SubTree1));
		AITEST_TRUE(TEXT("Should have 1 subtree"), EditorData.SubTrees.Num() == 1);

		// Test remove non-existent
		const bool bRemoveAgain = EditorData.K2_RemoveSubTree(SubTree1);
		AITEST_FALSE(TEXT("Remove already-removed should fail"), bRemoveAgain);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_AddRemove_SubTree, "System.StateTree.K2API.AddRemove.SubTree");

struct FStateTreeTest_K2API_AddRemove_ChildState : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Test K2_AddChildState
		UStateTreeState* Child1 = Root.K2_AddChildState(FName("Child1"), EStateTreeStateType::State);
		AITEST_TRUE(TEXT("Child1 should be added"), Child1 != nullptr);
		AITEST_TRUE(TEXT("Child1 should be in children"), Root.Children.Contains(Child1));

		UStateTreeState* Child2 = Root.K2_AddChildState(FName("Child2"), EStateTreeStateType::State);
		AITEST_TRUE(TEXT("Child2 should be added"), Child2 != nullptr);
		AITEST_TRUE(TEXT("Root should have 2 children"), Root.Children.Num() == 2);

		// Test K2_RemoveChildState
		const bool bRemoveSuccess = Root.K2_RemoveChildState(Child1);
		AITEST_TRUE(TEXT("Remove should succeed"), bRemoveSuccess);
		AITEST_FALSE(TEXT("Child1 should be removed"), Root.Children.Contains(Child1));
		AITEST_TRUE(TEXT("Root should have 1 child"), Root.Children.Num() == 1);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_AddRemove_ChildState, "System.StateTree.K2API.AddRemove.ChildState");

struct FStateTreeTest_K2API_AddRemove_Task : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Test K2_AddTask
		FGuid TaskID1 = Root.K2_AddTask(FStateTreeTaskBase::StaticStruct());
		AITEST_TRUE(TEXT("TaskID1 should be valid"), TaskID1.IsValid());
		AITEST_TRUE(TEXT("Should have 1 task"), Root.Tasks.Num() == 1);

		FGuid TaskID2 = Root.K2_AddTask(FStateTreeTaskBase::StaticStruct());
		AITEST_TRUE(TEXT("TaskID2 should be valid"), TaskID2.IsValid());
		AITEST_TRUE(TEXT("Should have 2 tasks"), Root.Tasks.Num() == 2);

		// Test K2_RemoveTask
		const bool bRemoveSuccess = Root.K2_RemoveTask(TaskID1);
		AITEST_TRUE(TEXT("Remove should succeed"), bRemoveSuccess);
		AITEST_TRUE(TEXT("Should have 1 task"), Root.Tasks.Num() == 1);

		// Test remove non-existent
		const bool bRemoveAgain = Root.K2_RemoveTask(TaskID1);
		AITEST_FALSE(TEXT("Remove already-removed should fail"), bRemoveAgain);

		// Test remove with invalid GUID
		FGuid InvalidID = FGuid::NewGuid();
		const bool bRemoveInvalid = Root.K2_RemoveTask(InvalidID);
		AITEST_FALSE(TEXT("Remove invalid ID should fail"), bRemoveInvalid);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_AddRemove_Task, "System.StateTree.K2API.AddRemove.Task");

struct FStateTreeTest_K2API_AddRemove_Condition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Test K2_AddEnterCondition
		FGuid CondID1 = Root.K2_AddEnterCondition(FStateTreeConditionBase::StaticStruct());
		AITEST_TRUE(TEXT("CondID1 should be valid"), CondID1.IsValid());
		AITEST_TRUE(TEXT("Should have 1 condition"), Root.EnterConditions.Num() == 1);

		FGuid CondID2 = Root.K2_AddEnterCondition(FStateTreeConditionBase::StaticStruct());
		AITEST_TRUE(TEXT("Should have 2 conditions"), Root.EnterConditions.Num() == 2);

		// Test K2_RemoveEnterCondition
		const bool bRemoveSuccess = Root.K2_RemoveEnterCondition(CondID1);
		AITEST_TRUE(TEXT("Remove should succeed"), bRemoveSuccess);
		AITEST_TRUE(TEXT("Should have 1 condition"), Root.EnterConditions.Num() == 1);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_AddRemove_Condition, "System.StateTree.K2API.AddRemove.Condition");

struct FStateTreeTest_K2API_Move_SubTree : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		// Add multiple subtrees
		UStateTreeState* Sub0 = EditorData.K2_AddSubTree(FName("Sub0"), EStateTreeStateType::State);
		UStateTreeState* Sub1 = EditorData.K2_AddSubTree(FName("Sub1"), EStateTreeStateType::State);
		UStateTreeState* Sub2 = EditorData.K2_AddSubTree(FName("Sub2"), EStateTreeStateType::State);

		AITEST_TRUE(TEXT("Initial order: Sub0, Sub1, Sub2"), EditorData.SubTrees.Num() == 3);
		AITEST_TRUE(TEXT("Sub0 at index 0"), EditorData.SubTrees[0] == Sub0);
		AITEST_TRUE(TEXT("Sub1 at index 1"), EditorData.SubTrees[1] == Sub1);
		AITEST_TRUE(TEXT("Sub2 at index 2"), EditorData.SubTrees[2] == Sub2);

		// Test move to different index - verify object identity is preserved
		const bool bMove = EditorData.K2_MoveSubTree(Sub0, 2);
		AITEST_TRUE(TEXT("Move should succeed"), bMove);
		AITEST_TRUE(TEXT("Sub0 should be at index 2"), EditorData.SubTrees[2] == Sub0);
		// Verify the exact same pointer is preserved (object identity)
		AITEST_TRUE(TEXT("Sub0 pointer should be same object after move"), EditorData.SubTrees[2] == Sub0);
		AITEST_TRUE(TEXT("Sub1 should be at index 0"), EditorData.SubTrees[0] == Sub1);

		// Test move to same index (no-op)
		const bool bMoveSame = EditorData.K2_MoveSubTree(Sub0, 2);
		AITEST_FALSE(TEXT("Move to same index should fail (no-op)"), bMoveSame);

		// Test move to invalid index
		const bool bMoveInvalid = EditorData.K2_MoveSubTree(Sub1, 999);
		AITEST_FALSE(TEXT("Move to invalid index should fail"), bMoveInvalid);

		// Test move to a negative index
		EditorData.K2_MoveSubTree(Sub1, 0);
		const bool bMoveNegative = EditorData.K2_MoveSubTree(Sub1, -5);
		AITEST_FALSE(TEXT("Move with negative index should fail validation"), bMoveNegative);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_Move_SubTree, "System.StateTree.K2API.Move.SubTree");

struct FStateTreeTest_K2API_Move_ChildState : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Add children
		UStateTreeState* Child0 = Root.K2_AddChildState(FName("Child0"), EStateTreeStateType::State);
		UStateTreeState* Child1 = Root.K2_AddChildState(FName("Child1"), EStateTreeStateType::State);
		UStateTreeState* Child2 = Root.K2_AddChildState(FName("Child2"), EStateTreeStateType::State);

		// Test move - verify object identity is preserved
		const bool bMove = Root.K2_MoveChildState(Child0, 2);
		AITEST_TRUE(TEXT("Move should succeed"), bMove);
		AITEST_TRUE(TEXT("Child0 should be at index 2"), Root.Children[2] == Child0);
		// Verify the exact same pointer is preserved (object identity)
		AITEST_TRUE(TEXT("Child0 pointer should be same object after move"), Root.Children[2] == Child0);

		// Test move to same index
		const bool bMoveSame = Root.K2_MoveChildState(Child0, 2);
		AITEST_FALSE(TEXT("Move to same index should fail"), bMoveSame);

		// Test move non-existent
		UStateTreeState* NotAChild = Root.K2_AddChildState(FName("Other"), EStateTreeStateType::State);
		Root.K2_RemoveChildState(NotAChild);
		const bool bMoveRemoved = Root.K2_MoveChildState(NotAChild, 0);
		AITEST_FALSE(TEXT("Move removed child should fail"), bMoveRemoved);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_Move_ChildState, "System.StateTree.K2API.Move.ChildState");

struct FStateTreeTest_K2API_Move_Task : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Add tasks
		FGuid Task0 = Root.K2_AddTask(FStateTreeTaskBase::StaticStruct());
		FGuid Task1 = Root.K2_AddTask(FStateTreeTaskBase::StaticStruct());
		FGuid Task2 = Root.K2_AddTask(FStateTreeTaskBase::StaticStruct());

		AITEST_TRUE(TEXT("Should have 3 tasks"), Root.Tasks.Num() == 3);

		// Test move - verify ID is preserved at new location
		const bool bMove = Root.K2_MoveTask(Task0, 2);
		AITEST_TRUE(TEXT("Move should succeed"), bMove);
		AITEST_TRUE(TEXT("Task0 should be at index 2"), Root.Tasks[2].ID == Task0);
		// Verify the ID is preserved (can still be found by original ID)
		const int32 Task0IndexAfterMove = Root.Tasks.IndexOfByPredicate([Task0](const FStateTreeEditorNode& Node) { return Node.ID == Task0; });
		AITEST_TRUE(TEXT("Task0 ID should be preserved at new location"), Task0IndexAfterMove == 2);

		// Test move to same index
		const bool bMoveSame = Root.K2_MoveTask(Task0, 2);
		AITEST_FALSE(TEXT("Move to same index should fail"), bMoveSame);

		// Test move invalid task
		FGuid InvalidID = FGuid::NewGuid();
		const bool bMoveInvalid = Root.K2_MoveTask(InvalidID, 0);
		AITEST_FALSE(TEXT("Move invalid task should fail"), bMoveInvalid);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_Move_Task, "System.StateTree.K2API.Move.Task");

struct FStateTreeTest_K2API_Move_EnterCondition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Add conditions
		FGuid Cond0 = Root.K2_AddEnterCondition(FStateTreeConditionBase::StaticStruct());
		FGuid Cond1 = Root.K2_AddEnterCondition(FStateTreeConditionBase::StaticStruct());
		FGuid Cond2 = Root.K2_AddEnterCondition(FStateTreeConditionBase::StaticStruct());

		// Test move - verify ID is preserved at new location
		const bool bMove = Root.K2_MoveEnterCondition(Cond0, 2);
		AITEST_TRUE(TEXT("Move should succeed"), bMove);
		AITEST_TRUE(TEXT("Cond0 should be at index 2"), Root.EnterConditions[2].ID == Cond0);
		// Verify the ID is preserved (can still be found by original ID)
		const int32 Cond0IndexAfterMove = Root.EnterConditions.IndexOfByPredicate([Cond0](const FStateTreeEditorNode& Node) { return Node.ID == Cond0; });
		AITEST_TRUE(TEXT("Cond0 ID should be preserved at new location"), Cond0IndexAfterMove == 2);

		// Test move to same index
		const bool bMoveSame = Root.K2_MoveEnterCondition(Cond0, 2);
		AITEST_FALSE(TEXT("Move to same index should fail"), bMoveSame);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_Move_EnterCondition, "System.StateTree.K2API.Move.EnterCondition");

struct FStateTreeTest_K2API_Move_Consideration : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Add considerations
		FGuid Consider0 = Root.K2_AddConsideration(FStateTreeConsiderationBase::StaticStruct());
		FGuid Consider1 = Root.K2_AddConsideration(FStateTreeConsiderationBase::StaticStruct());
		FGuid Consider2 = Root.K2_AddConsideration(FStateTreeConsiderationBase::StaticStruct());

		// Test move - verify ID is preserved at new location
		const bool bMove = Root.K2_MoveConsideration(Consider0, 2);
		AITEST_TRUE(TEXT("Move should succeed"), bMove);
		AITEST_TRUE(TEXT("Consider0 should be at index 2"), Root.Considerations[2].ID == Consider0);
		// Verify the ID is preserved (can still be found by original ID)
		const int32 Consider0IndexAfterMove = Root.Considerations.IndexOfByPredicate([Consider0](const FStateTreeEditorNode& Node) { return Node.ID == Consider0; });
		AITEST_TRUE(TEXT("Consider0 ID should be preserved at new location"), Consider0IndexAfterMove == 2);

		// Test move to same index
		const bool bMoveSame = Root.K2_MoveConsideration(Consider0, 2);
		AITEST_FALSE(TEXT("Move to same index should fail"), bMoveSame);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_Move_Consideration, "System.StateTree.K2API.Move.Consideration");

struct FStateTreeTest_K2API_UIRefresh : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();

		// GEditor can be null in unit tests
		if (!GEditor)
		{
			return true;
		}

		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		if (!Subsystem)
		{
			return true;
		}

		// Test RequestUIRefresh with valid StateTree
		Subsystem->RequestUIRefresh(&StateTree);

		// Test with nullptr
		Subsystem->K2_RequestUIRefresh(nullptr);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_UIRefresh, "System.StateTree.K2API.UIRefresh");

struct FStateTreeTest_K2API_Workflow : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		// Complete workflow: Create structure, add nodes, move them, remove some

		// Step 1: Create subtrees
		UStateTreeState* Root = EditorData.K2_AddSubTree(FName("Root"), EStateTreeStateType::State);
		UStateTreeState* Branch1 = EditorData.K2_AddSubTree(FName("Branch1"), EStateTreeStateType::State);
		UStateTreeState* Branch2 = EditorData.K2_AddSubTree(FName("Branch2"), EStateTreeStateType::State);
		AITEST_TRUE(TEXT("Should have 3 subtrees"), EditorData.SubTrees.Num() == 3);

		// Step 2: Add children to Root
		UStateTreeState* Child1 = Root->K2_AddChildState(FName("Child1"), EStateTreeStateType::State);
		UStateTreeState* Child2 = Root->K2_AddChildState(FName("Child2"), EStateTreeStateType::State);
		AITEST_TRUE(TEXT("Root should have 2 children"), Root->Children.Num() == 2);

		// Step 3: Add nodes to Child1
		FGuid Task1 = Child1->K2_AddTask(FStateTreeTaskBase::StaticStruct());
		FGuid Cond1 = Child1->K2_AddEnterCondition(FStateTreeConditionBase::StaticStruct());
		AITEST_TRUE(TEXT("Task1 should be valid"), Task1.IsValid());
		AITEST_TRUE(TEXT("Cond1 should be valid"), Cond1.IsValid());

		// Step 4: Move subtrees
		const bool bMoveRoot = EditorData.K2_MoveSubTree(Root, 2);
		AITEST_TRUE(TEXT("Root should move to end"), bMoveRoot);
		AITEST_TRUE(TEXT("Root should be at index 2"), EditorData.SubTrees[2] == Root);

		// Step 5: Move child state
		const bool bMoveChild = Root->K2_MoveChildState(Child2, 0);
		AITEST_TRUE(TEXT("Child2 should move to start"), bMoveChild);
		AITEST_TRUE(TEXT("Child2 should be at index 0"), Root->Children[0] == Child2);

		// Step 6: Move task
		FGuid Task2 = Child1->K2_AddTask(FStateTreeTaskBase::StaticStruct());
		const bool bMoveTask = Child1->K2_MoveTask(Task2, 0);
		AITEST_TRUE(TEXT("Task2 should move to start"), bMoveTask);
		AITEST_TRUE(TEXT("Task2 should be at index 0"), Child1->Tasks[0].ID == Task2);

		// Step 7: Remove a subtree
		const bool bRemoveBranch = EditorData.K2_RemoveSubTree(Branch1);
		AITEST_TRUE(TEXT("Branch1 should be removed"), bRemoveBranch);
		AITEST_TRUE(TEXT("Should have 2 subtrees"), EditorData.SubTrees.Num() == 2);

		// Step 8: Remove a child
		const bool bRemoveChild = Root->K2_RemoveChildState(Child1);
		AITEST_TRUE(TEXT("Child1 should be removed"), bRemoveChild);
		AITEST_TRUE(TEXT("Root should have 1 child"), Root->Children.Num() == 1);

		// Step 9: Request UI refresh
		if (GEditor)
		{
			UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
			if (Subsystem)
			{
				Subsystem->RequestUIRefresh(&StateTree);
				// Should not crash
			}
		}

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_Workflow, "System.StateTree.K2API.Workflow");

struct FStateTreeTest_K2API_GetSetNodeData : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		// Add a task to test with
		FGuid TaskID = Root.K2_AddTask(FTestTask_PrintValue::StaticStruct());
		AITEST_TRUE(TEXT("TaskID should be valid"), TaskID.IsValid());

		if (!GEditor)
		{
			return true; // Skip subsystem tests if no editor
		}

		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		if (!Subsystem)
		{
			return true;
		}

		// Test K2_GetNodeTemplateData with valid ID
		FInstancedStruct TemplateData = Subsystem->K2_GetNodeTemplateData(&StateTree, TaskID);
		AITEST_TRUE(TEXT("Template data should be valid"), TemplateData.IsValid());
		AITEST_TRUE(TEXT("Template data should be FTestTask_PrintValue"), TemplateData.GetScriptStruct() == FTestTask_PrintValue::StaticStruct());

		// Test K2_GetNodeInstanceData with valid ID
		FInstancedStruct InstanceData = Subsystem->K2_GetNodeInstanceData(&StateTree, TaskID);
		AITEST_TRUE(TEXT("Instance data should be retrievable"), InstanceData.GetScriptStruct() == FTestTask_PrintValueInstanceData::StaticStruct());

		// Test with invalid ID
		FGuid InvalidID = FGuid::NewGuid();
		FInstancedStruct InvalidTemplateData = Subsystem->K2_GetNodeTemplateData(&StateTree, InvalidID);
		AITEST_FALSE(TEXT("Invalid ID should return empty struct"), InvalidTemplateData.IsValid());

		// Test K2_GetNodeInstanceObject with valid ID
		UObject* InstanceObject = Subsystem->K2_GetNodeInstanceObject(&StateTree, TaskID);
		AITEST_TRUE(TEXT("GetNodeInstanceObject should not crash with valid ID"), InstanceObject == nullptr);

		// Test K2_GetNodeInstanceObject with invalid ID
		UObject* InvalidInstanceObject = Subsystem->K2_GetNodeInstanceObject(&StateTree, InvalidID);
		AITEST_TRUE(TEXT("GetNodeInstanceObject with invalid ID should return nullptr"), InvalidInstanceObject == nullptr);

		// Test K2_GetNodeExecutionRuntimeData
		FInstancedStruct RuntimeData = Subsystem->K2_GetNodeExecutionRuntimeData(&StateTree, TaskID);
		AITEST_TRUE(TEXT("GetNodeExecutionRuntimeData should not crash"), RuntimeData.GetScriptStruct() == FTestTask_PrintValueExecutionRuntimeData::StaticStruct());

		// Test K2_GetNodeExecutionRuntimeObject
		UObject* RuntimeObject = Subsystem->K2_GetNodeExecutionRuntimeObject(&StateTree, TaskID);
		AITEST_TRUE(TEXT("GetNodeExecutionRuntimeObject should not crash"), RuntimeObject == nullptr);

		// Test K2_SetNodeTemplateData
		FInstancedStruct NewTemplateData;
		NewTemplateData.InitializeAs(FTestTask_PrintValue::StaticStruct());
		const bool bSetTemplate = Subsystem->K2_SetNodeTemplateData(&StateTree, TaskID, NewTemplateData);
		AITEST_TRUE(TEXT("SetNodeTemplateData should succeed"), bSetTemplate);

		FInstancedStruct NewDifferentTemplateData;
		NewDifferentTemplateData.InitializeAs(FStateTreeTestCondition::StaticStruct());
		const bool bDifferentSetTemplate = Subsystem->K2_SetNodeTemplateData(&StateTree, TaskID, NewDifferentTemplateData);
		AITEST_FALSE(TEXT("SetNodeTemplateData should failed"), bDifferentSetTemplate);

		// Test K2_SetNodeInstanceData
		FInstancedStruct NewInstanceData;
		NewInstanceData.InitializeAs(FTestTask_PrintValueInstanceData::StaticStruct());
		const bool bSetInstance = Subsystem->K2_SetNodeInstanceData(&StateTree, TaskID, NewInstanceData);
		AITEST_TRUE(TEXT("SetNodeInstanceData should succeed"), bSetInstance);

		FInstancedStruct NewDifferentInstanceData;
		NewDifferentInstanceData.InitializeAs(FStateTreeTestConditionInstanceData::StaticStruct());
		const bool bDifferentSetInstance = Subsystem->K2_SetNodeInstanceData(&StateTree, TaskID, NewDifferentInstanceData);
		AITEST_FALSE(TEXT("SetNodeInstanceData should failed"), bDifferentSetInstance);

		// Test K2_SetNodeExecutionRuntimeData
		FInstancedStruct NewRuntimeData;
		NewRuntimeData.InitializeAs(FTestTask_PrintValueExecutionRuntimeData::StaticStruct());
		const bool bSetRuntime = Subsystem->K2_SetNodeExecutionRuntimeData(&StateTree, TaskID, NewRuntimeData);
		AITEST_TRUE(TEXT("SetNodeExecutionRuntimeData should succeed"), bSetRuntime);

		FInstancedStruct NewDifferentRuntimeData;
		NewDifferentRuntimeData.InitializeAs(FStateTreeTestConditionInstanceData::StaticStruct());
		const bool bDifferentSetRuntime = Subsystem->K2_SetNodeExecutionRuntimeData(&StateTree, TaskID, NewDifferentRuntimeData);
		AITEST_FALSE(TEXT("SetNodeExecutionRuntimeData should failed"), bDifferentSetRuntime);

		// Test SetNodeTemplateData with invalid ID
		const bool bSetInvalidTemplate = Subsystem->K2_SetNodeTemplateData(&StateTree, InvalidID, NewTemplateData);
		AITEST_FALSE(TEXT("SetNodeTemplateData with invalid ID should fail"), bSetInvalidTemplate);

		// Test SetNodeInstanceData with invalid ID
		const bool bSetInvalidInstance = Subsystem->K2_SetNodeInstanceData(&StateTree, InvalidID, NewInstanceData);
		AITEST_FALSE(TEXT("SetNodeInstanceData with invalid ID should fail"), bSetInvalidInstance);

		// Test SetNodeExecutionRuntimeData with invalid ID
		const bool bSetInvalidRuntime = Subsystem->K2_SetNodeExecutionRuntimeData(&StateTree, InvalidID, NewRuntimeData);
		AITEST_FALSE(TEXT("SetNodeExecutionRuntimeData with invalid ID should fail"), bSetInvalidRuntime);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_K2API_GetSetNodeData, "System.StateTree.K2API.GetSetNodeData");

} // namespace UE::StateTree::Tests

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE
