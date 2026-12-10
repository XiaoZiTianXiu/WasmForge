// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTypes.h"

#include "Editor.h"
#include "GameFramework/Actor.h"
#include "StateTree.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeReference.h"
#include "StateTreeState.h"
#include "StateTreeTypes.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::StateTree::Tests
{

struct FStateTreeTest_InstanceScripting_ScriptExposure : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FName ScriptFunctions[] = { GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, GetActiveStates),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, SyncStateTreeReferenceParameters),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, GetStateTreeReferenceParameterValue),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, SetStateTreeReferenceParameterValue),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, ClearStateTreeReferenceParameterOverride),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, GetStateTreeReferenceOverriddenParameterNames) };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = UStateTreeEditingSubsystem::StaticClass()->FindFunctionByName(FunctionName);
			AITEST_NOT_NULL(*FString::Printf(TEXT("%s is reflected"), *FunctionName.ToString()), Function);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE(*FString::Printf(TEXT("%s is not exposed to Blueprints"), *FunctionName.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}

		const UEnum* ComparisonOperator = StaticEnum<UE::StateTree::EComparisonOperator>();
		AITEST_TRUE(TEXT("The compare conditions' operator enum is exported to Python"), ComparisonOperator->UField::HasMetaData(TEXT("PythonType")));
		AITEST_FALSE(TEXT("The compare conditions' operator enum is not made a Blueprint type"), ComparisonOperator->GetBoolMetaData(TEXT("BlueprintType")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_InstanceScripting_ScriptExposure, "System.StateTree.InstanceScripting.ScriptExposure");

struct FStateTreeTest_InstanceScripting_ActiveStates : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		TStateTreeEditorNode<FTestTask_Stand>& GlobalTask = EditorData.AddGlobalTask<FTestTask_Stand>(FName("GlobalTask"));
		GlobalTask.GetNode().TicksToCompletion = 100;
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		UStateTreeState& State1 = Root.AddChildState(FName("State1"));
		UStateTreeState& State2 = Root.AddChildState(FName("State2"));
		TStateTreeEditorNode<FTestTask_Stand>& Task1 = State1.AddTask<FTestTask_Stand>(FName("Task1"));
		Task1.GetNode().TicksToCompletion = 2;
		State1.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::NextState);
		TStateTreeEditorNode<FTestTask_Stand>& Task2 = State2.AddTask<FTestTask_Stand>(FName("Task2"));
		Task2.GetNode().TicksToCompletion = 100;

		TStrongObjectPtr<UStateTreeTestRunningTreeOwner> Owner(NewObject<UStateTreeTestRunningTreeOwner>());
		AITEST_EQUAL(TEXT("An owner with no State Tree raises"), CaptureScriptErrors([Subsystem, &Owner]() { Subsystem->GetActiveStates(Owner.Get()); }),
			FString::Printf(TEXT("'%s' has no State Tree set."), *Owner->GetName()));
		Owner->StateTreeRef.SetStateTree(&StateTree);
		AITEST_EQUAL(TEXT("A tree that was never compiled raises"), CaptureScriptErrors([Subsystem, &Owner]() { Subsystem->GetActiveStates(Owner.Get()); }),
			FString::Printf(TEXT("State Tree '%s' of '%s' has not compiled successfully, so it cannot run; compile it first."), *StateTree.GetName(), *Owner->GetName()));

		AITEST_TRUE(TEXT("The tree compiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);
		AITEST_TRUE(TEXT("A tree that is not running has no active states"), Subsystem->GetActiveStates(Owner.Get()).IsEmpty());

		FTestStateTreeExecutionContext Exec(*Owner, StateTree, Owner->InstanceData);
		AITEST_EQUAL(TEXT("The tree starts"), Exec.Start(), EStateTreeRunStatus::Running);

		TArray<FStateTreeActiveStateInfo> Active = Subsystem->GetActiveStates(Owner.Get());
		AITEST_EQUAL(TEXT("The global tasks, Root and State1 are active"), Active.Num(), 3);
		AITEST_TRUE(TEXT("The global tasks come first, as their own entry"), Active[0].bGlobalTasks && !Active[0].StateID.IsValid() && Active[0].StateName.IsNone());
		AITEST_EQUAL(TEXT("The global task is reported"), Active[0].Tasks.Num(), 1);
		AITEST_EQUAL(TEXT("The global task's ID is its editor node ID"), Active[0].Tasks[0].ID, GlobalTask.ID);
		AITEST_EQUAL(TEXT("Root is the outermost state"), Active[1].StateName, FName("Root"));
		AITEST_EQUAL(TEXT("Root's ID is its editor ID"), Active[1].StateID, Root.ID);
		AITEST_EQUAL(TEXT("State1 is active"), Active[2].StateName, FName("State1"));
		AITEST_EQUAL(TEXT("State1's ID is its editor ID"), Active[2].StateID, State1.ID);
		AITEST_TRUE(TEXT("The states come from the running tree"), Active[2].StateTree == &StateTree && !Active[2].bGlobalTasks);
		AITEST_EQUAL(TEXT("State1 is still running"), Active[2].CompletionStatus, EStateTreeRunStatus::Running);
		AITEST_EQUAL(TEXT("State1's task is reported"), Active[2].Tasks.Num(), 1);
		AITEST_EQUAL(TEXT("The task's ID is its editor node ID"), Active[2].Tasks[0].ID, Task1.ID);
		AITEST_EQUAL(TEXT("The task's name is reported"), Active[2].Tasks[0].Name, FName("Task1"));
		AITEST_EQUAL(TEXT("The task is running"), Active[2].Tasks[0].Status, EStateTreeRunStatus::Running);
		AITEST_TRUE(TEXT("The task is enabled and counts toward completion"), Active[2].Tasks[0].bEnabled && Active[2].Tasks[0].bConsideredForCompletion);

		Exec.Tick(0.1f);
		Exec.Tick(0.1f);
		Active = Subsystem->GetActiveStates(Owner.Get());
		AITEST_EQUAL(TEXT("After State1 completes, the global tasks, Root and State2 are active"), Active.Num(), 3);
		AITEST_EQUAL(TEXT("State2 is active"), Active[2].StateName, FName("State2"));
		AITEST_EQUAL(TEXT("State2 has one task"), Active[2].Tasks.Num(), 1);
		AITEST_EQUAL(TEXT("State2's task is reported"), Active[2].Tasks[0].ID, Task2.ID);

		Exec.Stop();
		AITEST_TRUE(TEXT("A stopped tree has no active states"), Subsystem->GetActiveStates(Owner.Get()).IsEmpty());

		AITEST_EQUAL(TEXT("A None owner raises"), CaptureScriptErrors([Subsystem]() { Subsystem->GetActiveStates(nullptr); }),
			FString(TEXT("Pass the object that runs the State Tree, such as a State Tree component; got None.")));
		AITEST_EQUAL(TEXT("An object that holds no State Tree reference and instance data raises"), CaptureScriptErrors([Subsystem, &Root]() { Subsystem->GetActiveStates(&Root); }),
			FString::Printf(TEXT("'%s' must hold one State Tree reference and one State Tree instance data to run a State Tree; it holds 0 and 0."), *Root.GetName()));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_InstanceScripting_ActiveStates, "System.StateTree.InstanceScripting.ActiveStates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_InstanceScripting_ActiveStatesOnComponent : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		Root.AddTask<FTestTask_Stand>(FName("Task")).GetNode().TicksToCompletion = 100;
		AITEST_TRUE(TEXT("The tree compiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);

		// A State Tree component runs its tree with its actor as the context owner. Querying the component must name the same
		// owner, or State Tree's runtime validation reports an ensure, before the tree starts as well as while it runs.
		TStrongObjectPtr<AActor> Actor(NewObject<AActor>());
		UStateTreeTestRunningTreeComponent* Component = NewObject<UStateTreeTestRunningTreeComponent>(Actor.Get());
		AITEST_TRUE(TEXT("The component belongs to the actor"), Component->GetOwner() == Actor.Get());
		Component->StateTreeRef.SetStateTree(&StateTree);
		AITEST_TRUE(TEXT("A component whose tree has not started has no active states"), Subsystem->GetActiveStates(Component).IsEmpty());

		FTestStateTreeExecutionContext Exec(*Actor, StateTree, Component->InstanceData);
		AITEST_EQUAL(TEXT("The tree starts with the actor as owner"), Exec.Start(), EStateTreeRunStatus::Running);
		TArray<FStateTreeActiveStateInfo> Active = Subsystem->GetActiveStates(Component);
		AITEST_EQUAL(TEXT("The global tasks entry and Root are active"), Active.Num(), 2);
		AITEST_TRUE(TEXT("The global tasks entry comes first"), Active[0].bGlobalTasks);
		AITEST_EQUAL(TEXT("Root is reported by its editor ID"), Active[1].StateID, Root.ID);
		AITEST_EQUAL(TEXT("The tree keeps running after the query"), Exec.Tick(0.1f), EStateTreeRunStatus::Running);
		Exec.Stop();

		// A Behavior Tree's Run State Tree task instance lives inside its Behavior Tree component and runs with that actor as owner.
		UStateTreeTestRunningTreeOwner* NestedHolder = NewObject<UStateTreeTestRunningTreeOwner>(Component);
		NestedHolder->StateTreeRef.SetStateTree(&StateTree);
		AITEST_TRUE(TEXT("A nested holder whose tree has not started has no active states"), Subsystem->GetActiveStates(NestedHolder).IsEmpty());
		FTestStateTreeExecutionContext NestedExec(*Actor, StateTree, NestedHolder->InstanceData);
		AITEST_EQUAL(TEXT("The nested holder's tree starts with the actor as owner"), NestedExec.Start(), EStateTreeRunStatus::Running);
		AITEST_EQUAL(TEXT("The nested holder's active states are reported"), Subsystem->GetActiveStates(NestedHolder).Num(), 2);
		AITEST_EQUAL(TEXT("The nested holder's tree keeps running after the query"), NestedExec.Tick(0.1f), EStateTreeRunStatus::Running);
		NestedExec.Stop();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_InstanceScripting_ActiveStatesOnComponent, "System.StateTree.InstanceScripting.ActiveStatesOnComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_InstanceScripting_ReferenceParameters : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		FInstancedPropertyBag& RootParameters = const_cast<FInstancedPropertyBag&>(EditorData.GetRootParametersPropertyBag());
		RootParameters.AddProperty(FName("Speed"), EPropertyBagPropertyType::Float);
		RootParameters.SetValueFloat(FName("Speed"), 1.0f);
		RootParameters.AddProperty(FName("Count"), EPropertyBagPropertyType::Int32);
		RootParameters.AddProperty(FName("Target"), EPropertyBagPropertyType::Object, UObject::StaticClass());
		RootParameters.AddProperty(FName("Big"), EPropertyBagPropertyType::UInt64);
		RootParameters.AddProperty(FName("Wide"), EPropertyBagPropertyType::Int64);
		EditorData.AddSubTree(FName("Root")).AddTask<FTestTask_Stand>(FName("Task"));
		AITEST_TRUE(TEXT("The tree compiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);

		FStateTreeReference Reference;
		const FString NoStateTree = TEXT("The State Tree reference has no State Tree; set one before using its parameters.");
		AITEST_EQUAL(TEXT("Setting on a reference without a State Tree raises"), CaptureScriptErrors([Subsystem, &Reference]() { Subsystem->SetStateTreeReferenceParameterValue(Reference, FName("Speed"), TEXT("2.5")); }), NoStateTree);
		AITEST_EQUAL(TEXT("Getting on a reference without a State Tree raises"), CaptureScriptErrors([Subsystem, &Reference]() { Subsystem->GetStateTreeReferenceParameterValue(Reference, FName("Speed")); }), NoStateTree);
		AITEST_EQUAL(TEXT("Clearing on a reference without a State Tree raises"), CaptureScriptErrors([Subsystem, &Reference]() { Subsystem->ClearStateTreeReferenceParameterOverride(Reference, FName("Speed")); }), NoStateTree);
		Reference.SetStateTree(&StateTree);

		AITEST_EQUAL(TEXT("A parameter that is not overridden reads as the tree's default"), Subsystem->GetStateTreeReferenceParameterValue(Reference, FName("Speed")), FString(TEXT("1.000000")));
		AITEST_TRUE(TEXT("Nothing is overridden at first"), Subsystem->GetStateTreeReferenceOverriddenParameterNames(Reference).IsEmpty());

		FStateTreeReference Edited = Subsystem->SetStateTreeReferenceParameterValue(Reference, FName("Speed"), TEXT("2.5"));
		AITEST_EQUAL(TEXT("Setting a value overrides it"), Subsystem->GetStateTreeReferenceOverriddenParameterNames(Edited), TArray<FName>({ FName("Speed") }));
		AITEST_EQUAL(TEXT("The set value reads back"), Subsystem->GetStateTreeReferenceParameterValue(Edited, FName("Speed")), FString(TEXT("2.500000")));
		AITEST_EQUAL(TEXT("The set value is what the tree gets when it starts"), Edited.GetParameters().GetValueFloat(FName("Speed")).GetValue(), 2.5f);
		AITEST_TRUE(TEXT("The reference passed in is left unchanged"), Subsystem->GetStateTreeReferenceOverriddenParameterNames(Reference).IsEmpty());

		Edited = Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Target"), StateTree.GetPathName());
		AITEST_TRUE(TEXT("An object parameter is set from the object's path"), Edited.GetParameters().GetValueObject(FName("Target")).GetValue() == &StateTree);
		AITEST_EQUAL(TEXT("Overridden names follow the tree's parameter order"), Subsystem->GetStateTreeReferenceOverriddenParameterNames(Edited), TArray<FName>({ FName("Speed"), FName("Target") }));

		const FString UnknownName = FString::Printf(TEXT("State Tree '%s' has no parameter 'Missing'."), *StateTree.GetName());
		AITEST_EQUAL(TEXT("Getting an unknown parameter raises"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->GetStateTreeReferenceParameterValue(Edited, FName("Missing")); }), UnknownName);
		AITEST_EQUAL(TEXT("Setting an unknown parameter raises"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Missing"), TEXT("1")); }), UnknownName);
		AITEST_EQUAL(TEXT("Clearing an unknown parameter raises"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->ClearStateTreeReferenceParameterOverride(Edited, FName("Missing")); }), UnknownName);
		FStateTreeReference Refused;
		AITEST_EQUAL(TEXT("Text left after a value raises"), CaptureScriptErrors([Subsystem, &Edited, &Refused]() { Refused = Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT("12 apples")); }),
			FString::Printf(TEXT("Cannot set parameter 'Count' of State Tree '%s' to '12 apples': the text is not a valid int32 value."), *StateTree.GetName()));
		AITEST_EQUAL(TEXT("A refused value returns the reference unchanged"), Subsystem->GetStateTreeReferenceOverriddenParameterNames(Refused), TArray<FName>({ FName("Speed"), FName("Target") }));

		// The importer would read these as numbers; they are refused instead.
		for (const TCHAR* Malformed : { TEXT(""), TEXT("-"), TEXT("."), TEXT("1.2.3"), TEXT("--5") })
		{
			AITEST_EQUAL(*FString::Printf(TEXT("'%s' is not a float"), Malformed), CaptureScriptErrors([Subsystem, &Edited, Malformed]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Speed"), Malformed); }),
				FString::Printf(TEXT("Cannot set parameter 'Speed' of State Tree '%s' to '%s': the text is not a valid float value."), *StateTree.GetName(), Malformed));
		}
		AITEST_EQUAL(TEXT("A lone sign is not an int32"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT("+")); }),
			FString::Printf(TEXT("Cannot set parameter 'Count' of State Tree '%s' to '+': the text is not a valid int32 value."), *StateTree.GetName()));
		AITEST_EQUAL(TEXT("A fraction is not an int32"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT("1.5")); }),
			FString::Printf(TEXT("Cannot set parameter 'Count' of State Tree '%s' to '1.5': the text is not a valid int32 value."), *StateTree.GetName()));
		const FStateTreeReference Padded = Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT(" -7 "));
		AITEST_EQUAL(TEXT("A number with surrounding spaces is accepted"), Padded.GetParameters().GetValueInt32(FName("Count")).GetValue(), -7);

		// Integers must fit the parameter's type, and leading zeros are decimal.
		for (const TCHAR* OutOfRange : { TEXT("2147483648"), TEXT("-2147483649"), TEXT("4294967295"), TEXT("18446744073709551615"), TEXT("99999999999999999999999") })
		{
			AITEST_EQUAL(*FString::Printf(TEXT("'%s' does not fit an int32"), OutOfRange), CaptureScriptErrors([Subsystem, &Edited, OutOfRange]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), OutOfRange); }),
				FString::Printf(TEXT("Cannot set parameter 'Count' of State Tree '%s' to '%s': the text is not a valid int32 value."), *StateTree.GetName(), OutOfRange));
		}
		AITEST_EQUAL(TEXT("The largest int32 fits"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT("2147483647")).GetParameters().GetValueInt32(FName("Count")).GetValue(), MAX_int32);
		AITEST_EQUAL(TEXT("The smallest int32 fits"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT("-2147483648")).GetParameters().GetValueInt32(FName("Count")).GetValue(), MIN_int32);
		AITEST_EQUAL(TEXT("Leading zeros are decimal for an int32"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Count"), TEXT("010")).GetParameters().GetValueInt32(FName("Count")).GetValue(), 10);
		AITEST_EQUAL(TEXT("Leading zeros are decimal for a uint64"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Big"), TEXT("010")).GetParameters().GetValueUInt64(FName("Big")).GetValue(), uint64(10));
		AITEST_EQUAL(TEXT("The largest uint64 fits"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Big"), TEXT("18446744073709551615")).GetParameters().GetValueUInt64(FName("Big")).GetValue(), MAX_uint64);
		AITEST_EQUAL(TEXT("A value past the largest uint64 raises"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Big"), TEXT("18446744073709551616")); }),
			FString::Printf(TEXT("Cannot set parameter 'Big' of State Tree '%s' to '18446744073709551616': the text is not a valid uint64 value."), *StateTree.GetName()));
		AITEST_EQUAL(TEXT("A negative value raises for a uint64"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Big"), TEXT("-1")); }),
			FString::Printf(TEXT("Cannot set parameter 'Big' of State Tree '%s' to '-1': the text is not a valid uint64 value."), *StateTree.GetName()));
		AITEST_EQUAL(TEXT("The smallest int64 fits"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Wide"), TEXT("-9223372036854775808")).GetParameters().GetValueInt64(FName("Wide")).GetValue(), MIN_int64);
		AITEST_EQUAL(TEXT("The largest int64 fits"), Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Wide"), TEXT("9223372036854775807")).GetParameters().GetValueInt64(FName("Wide")).GetValue(), MAX_int64);
		AITEST_EQUAL(TEXT("A value past the largest int64 raises"), CaptureScriptErrors([Subsystem, &Edited]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Wide"), TEXT("9223372036854775808")); }),
			FString::Printf(TEXT("Cannot set parameter 'Wide' of State Tree '%s' to '9223372036854775808': the text is not a valid int64 value."), *StateTree.GetName()));

		const FString MissingPath = TEXT("/Game/Missing/NoSuchAsset.NoSuchAsset");
		AITEST_EQUAL(TEXT("An object path that does not resolve raises"), CaptureScriptErrors([Subsystem, &Edited, &MissingPath]() { Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Target"), MissingPath); }),
			FString::Printf(TEXT("Cannot set parameter 'Target' of State Tree '%s' to '%s': no Object is found at that path; pass None to clear it."), *StateTree.GetName(), *MissingPath));
		const FStateTreeReference ClearedTarget = Subsystem->SetStateTreeReferenceParameterValue(Edited, FName("Target"), TEXT("None"));
		AITEST_TRUE(TEXT("None clears an object parameter and overrides it"), ClearedTarget.GetParameters().GetValueObject(FName("Target")).GetValue() == nullptr
			&& Subsystem->GetStateTreeReferenceOverriddenParameterNames(ClearedTarget).Contains(FName("Target")));

		// The tree gains a parameter; syncing adds it and keeps the overridden values.
		RootParameters.AddProperty(FName("Extra"), EPropertyBagPropertyType::Bool);
		AITEST_TRUE(TEXT("The tree recompiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);
		AITEST_TRUE(TEXT("The edited reference is now out of date"), Edited.RequiresParametersSync());
		const FStateTreeReference Synced = Subsystem->SyncStateTreeReferenceParameters(Edited);
		AITEST_FALSE(TEXT("The synced copy matches the tree"), Synced.RequiresParametersSync());
		AITEST_NOT_NULL(TEXT("The synced copy has the new parameter"), Synced.GetParameters().FindPropertyDescByName(FName("Extra")));
		AITEST_EQUAL(TEXT("The synced copy keeps the overridden value"), Synced.GetParameters().GetValueFloat(FName("Speed")).GetValue(), 2.5f);

		const FStateTreeReference Cleared = Subsystem->ClearStateTreeReferenceParameterOverride(Synced, FName("Speed"));
		AITEST_EQUAL(TEXT("Clearing an override leaves the others"), Subsystem->GetStateTreeReferenceOverriddenParameterNames(Cleared), TArray<FName>({ FName("Target") }));
		AITEST_EQUAL(TEXT("A cleared parameter takes the tree's default again"), Cleared.GetParameters().GetValueFloat(FName("Speed")).GetValue(), 1.0f);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_InstanceScripting_ReferenceParameters, "System.StateTree.InstanceScripting.ReferenceParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

} // UE::StateTree::Tests
