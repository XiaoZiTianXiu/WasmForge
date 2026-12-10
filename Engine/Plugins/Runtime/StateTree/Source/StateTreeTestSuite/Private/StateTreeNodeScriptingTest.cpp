// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestTypes.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeState.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "Conditions/StateTreeCommonConditions.h"
#include "UObject/PropertyAccessUtil.h"
#include "Editor.h"

// The error paths raise a script error, which is silent without a script frame, so they are checked by the state being left unchanged.

namespace UE::StateTree::Tests
{

struct FStateTreeTest_NodeScriptingTaskCompletion : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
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

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		TStateTreeEditorNode<FTestTask_Stand>& StateTask = Root.AddTask<FTestTask_Stand>(FName("StateTask"));
		AITEST_TRUE(TEXT("A new task should be considered for completion"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));
		AITEST_TRUE(TEXT("A new task should let its completion setting be changed"), Subsystem->CanEditTaskConsideredForCompletion(&StateTree, StateTask.ID));

		Subsystem->SetTaskConsideredForCompletion(&StateTree, StateTask.ID, false);
		AITEST_FALSE(TEXT("A state task should be opted out of completion"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));
		AITEST_FALSE(TEXT("The native task flag should follow"), static_cast<bool>(StateTask.GetNode().bConsideredForCompletion));

		Subsystem->SetTaskConsideredForCompletion(&StateTree, StateTask.ID, true);
		AITEST_TRUE(TEXT("A state task should be opted back in"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));

		TStateTreeEditorNode<FTestTask_Stand>& GlobalTask = EditorData.AddGlobalTask<FTestTask_Stand>(FName("GlobalTask"));
		Subsystem->SetTaskConsideredForCompletion(&StateTree, GlobalTask.ID, false);
		AITEST_FALSE(TEXT("A global task should be opted out of completion"), Subsystem->IsTaskConsideredForCompletion(&StateTree, GlobalTask.ID));

		StateTask.GetNode().bCanEditConsideredForCompletion = false;
		AITEST_FALSE(TEXT("A locked task should report that its completion setting cannot be changed"), Subsystem->CanEditTaskConsideredForCompletion(&StateTree, StateTask.ID));
		Subsystem->SetTaskConsideredForCompletion(&StateTree, StateTask.ID, false);
		AITEST_TRUE(TEXT("A locked task should keep its completion setting"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));

		TStateTreeEditorNode<FStateTreeCompareIntCondition>& Condition = Root.AddEnterCondition<FStateTreeCompareIntCondition>();
		AITEST_FALSE(TEXT("A condition is not a task"), Subsystem->IsTaskConsideredForCompletion(&StateTree, Condition.ID));
		Subsystem->SetTaskConsideredForCompletion(&StateTree, Condition.ID, false);

		const FGuid UnknownID = FGuid::NewGuid();
		AITEST_FALSE(TEXT("An unknown ID is not a task"), Subsystem->IsTaskConsideredForCompletion(&StateTree, UnknownID));
		Subsystem->SetTaskConsideredForCompletion(&StateTree, UnknownID, false);
		Subsystem->SetTaskConsideredForCompletion(nullptr, StateTask.ID, false);
		AITEST_TRUE(TEXT("Failed calls should leave the task unchanged"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_NodeScriptingTaskCompletion, "System.StateTree.NodeScripting.TaskCompletion");

struct FStateTreeTest_NodeScriptingTaskCompletionDisabledTask : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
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

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		TStateTreeEditorNode<FTestTask_Stand>& StateTask = Root.AddTask<FTestTask_Stand>(FName("StateTask"));

		// The task row hides the completion toggle on a disabled task, so script follows the same rule.
		Subsystem->SetTaskEnabled(&StateTree, StateTask.ID, false);
		AITEST_FALSE(TEXT("A disabled task should report that its completion setting cannot be changed"), Subsystem->CanEditTaskConsideredForCompletion(&StateTree, StateTask.ID));
		Subsystem->SetTaskConsideredForCompletion(&StateTree, StateTask.ID, false);
		AITEST_TRUE(TEXT("A disabled task should keep its completion setting"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));

		Subsystem->SetTaskEnabled(&StateTree, StateTask.ID, true);
		AITEST_TRUE(TEXT("A re-enabled task should let its completion setting be changed"), Subsystem->CanEditTaskConsideredForCompletion(&StateTree, StateTask.ID));
		Subsystem->SetTaskConsideredForCompletion(&StateTree, StateTask.ID, false);
		AITEST_FALSE(TEXT("A re-enabled task should be opted out of completion"), Subsystem->IsTaskConsideredForCompletion(&StateTree, StateTask.ID));

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_NodeScriptingTaskCompletionDisabledTask, "System.StateTree.NodeScripting.TaskCompletionDisabledTask");

struct FStateTreeTest_NodeScriptingTaskEnabled : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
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

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		TStateTreeEditorNode<FTestTask_Stand>& StateTask = Root.AddTask<FTestTask_Stand>(FName("StateTask"));
		AITEST_TRUE(TEXT("A new task should be enabled"), Subsystem->IsTaskEnabled(&StateTree, StateTask.ID));

		Subsystem->SetTaskEnabled(&StateTree, StateTask.ID, false);
		AITEST_FALSE(TEXT("The task should be disabled"), Subsystem->IsTaskEnabled(&StateTree, StateTask.ID));
		AITEST_FALSE(TEXT("The node flag should follow"), static_cast<bool>(StateTask.GetNode().bTaskEnabled));

		Subsystem->SetTaskEnabled(&StateTree, StateTask.ID, true);
		AITEST_TRUE(TEXT("The task should be enabled again"), Subsystem->IsTaskEnabled(&StateTree, StateTask.ID));

		TStateTreeEditorNode<FTestTask_Stand>& GlobalTask = EditorData.AddGlobalTask<FTestTask_Stand>(FName("GlobalTask"));
		Subsystem->SetTaskEnabled(&StateTree, GlobalTask.ID, false);
		AITEST_FALSE(TEXT("A global task should be disabled"), Subsystem->IsTaskEnabled(&StateTree, GlobalTask.ID));

		TStateTreeEditorNode<FStateTreeCompareIntCondition>& Condition = Root.AddEnterCondition<FStateTreeCompareIntCondition>();
		AITEST_FALSE(TEXT("A condition is not a task"), Subsystem->IsTaskEnabled(&StateTree, Condition.ID));
		Subsystem->SetTaskEnabled(&StateTree, Condition.ID, false);
		Subsystem->SetTaskEnabled(&StateTree, FGuid::NewGuid(), false);
		Subsystem->SetTaskEnabled(nullptr, StateTask.ID, false);
		AITEST_TRUE(TEXT("Failed calls should leave the task unchanged"), Subsystem->IsTaskEnabled(&StateTree, StateTask.ID));

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_NodeScriptingTaskEnabled, "System.StateTree.NodeScripting.TaskEnabled");

struct FStateTreeTest_NodeScriptingConditionEvaluationMode : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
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

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));

		TStateTreeEditorNode<FStateTreeCompareIntCondition>& Condition = Root.AddEnterCondition<FStateTreeCompareIntCondition>();
		AITEST_TRUE(TEXT("A new condition should be evaluated"), Subsystem->GetConditionEvaluationMode(&StateTree, Condition.ID) == EStateTreeConditionEvaluationMode::Evaluated);

		Subsystem->SetConditionEvaluationMode(&StateTree, Condition.ID, EStateTreeConditionEvaluationMode::ForcedTrue);
		AITEST_TRUE(TEXT("The condition should be forced true"), Subsystem->GetConditionEvaluationMode(&StateTree, Condition.ID) == EStateTreeConditionEvaluationMode::ForcedTrue);
		AITEST_TRUE(TEXT("The node field should follow"), Condition.GetNode().EvaluationMode == EStateTreeConditionEvaluationMode::ForcedTrue);

		Subsystem->SetConditionEvaluationMode(&StateTree, Condition.ID, EStateTreeConditionEvaluationMode::Evaluated);
		AITEST_TRUE(TEXT("The condition should be evaluated again"), Subsystem->GetConditionEvaluationMode(&StateTree, Condition.ID) == EStateTreeConditionEvaluationMode::Evaluated);

		TStateTreeEditorNode<FTestTask_Stand>& Task = Root.AddTask<FTestTask_Stand>(FName("Task"));
		Subsystem->SetConditionEvaluationMode(&StateTree, Task.ID, EStateTreeConditionEvaluationMode::ForcedFalse);
		Subsystem->SetConditionEvaluationMode(&StateTree, FGuid::NewGuid(), EStateTreeConditionEvaluationMode::ForcedFalse);
		Subsystem->SetConditionEvaluationMode(nullptr, Condition.ID, EStateTreeConditionEvaluationMode::ForcedFalse);
		AITEST_TRUE(TEXT("Failed calls should leave the condition unchanged"), Subsystem->GetConditionEvaluationMode(&StateTree, Condition.ID) == EStateTreeConditionEvaluationMode::Evaluated);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_NodeScriptingConditionEvaluationMode, "System.StateTree.NodeScripting.ConditionEvaluationMode");

/**
 * The node flags are reached through UStateTreeEditingSubsystem rather than made editable: an editable node flag
 * becomes a source in the State Tree binding menus, and Blueprint task wrappers would inherit a writable but ignored completion flag.
 */
struct FStateTreeTest_NodeScriptingFlagsStayProtected : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		auto IsProtected = [](const UStruct* Struct, const FName PropertyName)
		{
			const FProperty* Property = FindFProperty<FProperty>(Struct, PropertyName);
			return Property && EnumHasAnyFlags(PropertyAccessUtil::CanSetPropertyValue(Property, PropertyAccessUtil::EditorReadOnlyFlags, /*bOwnerIsTemplate*/false), EPropertyAccessResultFlags::AccessProtected);
		};

		AITEST_TRUE(TEXT("bTaskEnabled should not be editable"), IsProtected(FStateTreeTaskBase::StaticStruct(), GET_MEMBER_NAME_CHECKED(FStateTreeTaskBase, bTaskEnabled)));
		AITEST_TRUE(TEXT("EvaluationMode should not be editable"), IsProtected(FStateTreeConditionBase::StaticStruct(), GET_MEMBER_NAME_CHECKED(FStateTreeConditionBase, EvaluationMode)));
#if WITH_EDITORONLY_DATA
		AITEST_TRUE(TEXT("bConsideredForCompletion should not be editable on a Blueprint task wrapper"),
			IsProtected(FStateTreeBlueprintTaskWrapper::StaticStruct(), GET_MEMBER_NAME_CHECKED(FStateTreeTaskBase, bConsideredForCompletion)));
#endif // WITH_EDITORONLY_DATA

#if WITH_METADATA
		// The setter takes this enum, so Python must be able to convert it.
		AITEST_TRUE(TEXT("EStateTreeConditionEvaluationMode should be exported to Python"),
			StaticEnum<EStateTreeConditionEvaluationMode>()->HasMetaData(TEXT("PythonType")));
#endif // WITH_METADATA

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_NodeScriptingFlagsStayProtected, "System.StateTree.NodeScripting.FlagsStayProtected");

} // namespace UE::StateTree::Tests
