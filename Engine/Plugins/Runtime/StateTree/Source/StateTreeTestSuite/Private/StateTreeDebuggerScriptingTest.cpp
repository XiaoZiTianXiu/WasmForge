// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTypes.h"

#include "Conditions/StateTreeCommonConditions.h"
#include "Debugger/StateTreeDebuggerTypes.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "StateTree.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeModule.h"
#include "StateTreeState.h"

namespace UE::StateTree::Tests
{

struct FStateTreeTest_DebuggerScripting_ScriptExposure : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FName ScriptFunctions[] = { GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, StartDebuggerTraces),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, StopDebuggerTraces),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, AreDebuggerTracesEnabled),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, AddBreakpoint),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, RemoveBreakpoint),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, RemoveAllBreakpoints),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, HasBreakpoint),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, GetBreakpoints) };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = UStateTreeEditingSubsystem::StaticClass()->FindFunctionByName(FunctionName);
			AITEST_NOT_NULL(*FString::Printf(TEXT("%s is reflected"), *FunctionName.ToString()), Function);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE(*FString::Printf(TEXT("%s is not exposed to Blueprints"), *FunctionName.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}

		AITEST_TRUE(TEXT("The breakpoint type is exported to Python"), StaticEnum<EStateTreeBreakpointType>()->UField::HasMetaData(TEXT("PythonType")));
		AITEST_TRUE(TEXT("The breakpoint struct is exported to Python"), FStateTreeEditorBreakpoint::StaticStruct()->HasMetaData(TEXT("PythonType")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_DebuggerScripting_ScriptExposure, "System.StateTree.DebuggerScripting.ScriptExposure");

struct FStateTreeTest_DebuggerScripting_Breakpoints : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		const FGuid GlobalTaskID = EditorData.AddGlobalTask<FTestTask_Stand>(FName("GlobalTask")).ID;
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		UStateTreeState& State1 = Root.AddChildState(FName("State1"));
		UStateTreeState& State2 = Root.AddChildState(FName("State2"));
		const FGuid TaskID = State1.AddTask<FTestTask_Stand>(FName("Task")).ID;
		const FGuid ConditionID = State1.AddEnterCondition<FStateTreeCompareIntCondition>().ID;
		const FGuid TransitionID = State1.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &State2).ID;

#if WITH_STATETREE_TRACE_DEBUGGER
		AITEST_TRUE(TEXT("A new tree has no breakpoints"), Subsystem->GetBreakpoints(&StateTree).IsEmpty());

		Subsystem->AddBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter);
		Subsystem->AddBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnExit);
		Subsystem->AddBreakpoint(&StateTree, TaskID, EStateTreeBreakpointType::OnEnter);
		Subsystem->AddBreakpoint(&StateTree, GlobalTaskID, EStateTreeBreakpointType::OnExit);
		Subsystem->AddBreakpoint(&StateTree, TransitionID, EStateTreeBreakpointType::OnTransition);
		Subsystem->AddBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter);

		const TArray<FStateTreeEditorBreakpoint> Breakpoints = Subsystem->GetBreakpoints(&StateTree);
		AITEST_EQUAL(TEXT("Five breakpoints are listed; adding one twice keeps one"), Breakpoints.Num(), 5);
		AITEST_TRUE(TEXT("The transition's breakpoint is listed"), Breakpoints.ContainsByPredicate([TransitionID](const FStateTreeEditorBreakpoint& Breakpoint)
			{
				return Breakpoint.ID == TransitionID && Breakpoint.BreakpointType == EStateTreeBreakpointType::OnTransition;
			}));
		AITEST_TRUE(TEXT("The breakpoints are the editor's own"), EditorData.HasBreakpoint(GlobalTaskID, EStateTreeBreakpointType::OnExit));
		AITEST_TRUE(TEXT("The state has its enter breakpoint"), Subsystem->HasBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter));
		AITEST_FALSE(TEXT("The task has no exit breakpoint"), Subsystem->HasBreakpoint(&StateTree, TaskID, EStateTreeBreakpointType::OnExit));

		// Editor data saved in an asset is transactional, so undo records it.
		EditorData.SetFlags(RF_Transactional);
		AITEST_FALSE(TEXT("No user transaction is active"), GEditor->Trans->IsActive() || GIsTransacting);
		Subsystem->RemoveBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter);
		Subsystem->RemoveBreakpoint(&StateTree, TaskID, EStateTreeBreakpointType::OnExit);
		AITEST_FALSE(TEXT("The removed breakpoint is gone"), Subsystem->HasBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter));
		AITEST_EQUAL(TEXT("Removing a breakpoint the element does not have changes nothing"), Subsystem->GetBreakpoints(&StateTree).Num(), 4);
		AITEST_TRUE(TEXT("The removal can be undone"), GEditor->UndoTransaction());
		AITEST_TRUE(TEXT("Undo restores the breakpoint"), Subsystem->HasBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter));
		AITEST_TRUE(TEXT("The removal can be redone"), GEditor->RedoTransaction());
		AITEST_FALSE(TEXT("Redo removes it again"), Subsystem->HasBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter));

		// Deleting an element leaves its breakpoints behind; they can still be checked and removed one at a time.
		Subsystem->AddBreakpoint(&StateTree, State2.ID, EStateTreeBreakpointType::OnEnter);
		Root.Children.Remove(&State2);
		AITEST_NULL(TEXT("State2 is deleted"), EditorData.GetStateByID(State2.ID));
		AITEST_TRUE(TEXT("A deleted state's breakpoint is still reported"), Subsystem->HasBreakpoint(&StateTree, State2.ID, EStateTreeBreakpointType::OnEnter));
		AITEST_EQUAL(TEXT("A deleted state's breakpoint can be removed without raising"), CaptureScriptErrors([Subsystem, &StateTree, &State2]() { Subsystem->RemoveBreakpoint(&StateTree, State2.ID, EStateTreeBreakpointType::OnEnter); }), FString());
		AITEST_EQUAL(TEXT("Removing it leaves the other four"), Subsystem->GetBreakpoints(&StateTree).Num(), 4);

		const FString TreeName = StateTree.GetName();
		AITEST_EQUAL(TEXT("A condition takes no breakpoint"), CaptureScriptErrors([Subsystem, &StateTree, ConditionID]() { Subsystem->AddBreakpoint(&StateTree, ConditionID, EStateTreeBreakpointType::OnEnter); }),
			FString::Printf(TEXT("'%s' is not a state, task or transition in State Tree '%s'."), *ConditionID.ToString(), *TreeName));
		const FGuid UnknownID = FGuid::NewGuid();
		AITEST_EQUAL(TEXT("An unknown ID raises when checking"), CaptureScriptErrors([Subsystem, &StateTree, UnknownID]() { Subsystem->HasBreakpoint(&StateTree, UnknownID, EStateTreeBreakpointType::OnEnter); }),
			FString::Printf(TEXT("'%s' is not a state, task or transition in State Tree '%s'."), *UnknownID.ToString(), *TreeName));
		AITEST_EQUAL(TEXT("An unknown ID raises when removing"), CaptureScriptErrors([Subsystem, &StateTree, UnknownID]() { Subsystem->RemoveBreakpoint(&StateTree, UnknownID, EStateTreeBreakpointType::OnEnter); }),
			FString::Printf(TEXT("'%s' is not a state, task or transition in State Tree '%s'."), *UnknownID.ToString(), *TreeName));
		AITEST_EQUAL(TEXT("A transition takes only OnTransition"), CaptureScriptErrors([Subsystem, &StateTree, TransitionID]() { Subsystem->AddBreakpoint(&StateTree, TransitionID, EStateTreeBreakpointType::OnEnter); }),
			FString::Printf(TEXT("Transition '%s' in State Tree '%s' takes only OnTransition breakpoints; got OnEnter."), *TransitionID.ToString(), *TreeName));
		AITEST_EQUAL(TEXT("A state does not take OnTransition"), CaptureScriptErrors([Subsystem, &StateTree, &State1]() { Subsystem->AddBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnTransition); }),
			FString::Printf(TEXT("State '%s' in State Tree '%s' takes only OnEnter and OnExit breakpoints; got OnTransition."), *State1.ID.ToString(), *TreeName));
		AITEST_EQUAL(TEXT("A task does not take Unset"), CaptureScriptErrors([Subsystem, &StateTree, TaskID]() { Subsystem->AddBreakpoint(&StateTree, TaskID, EStateTreeBreakpointType::Unset); }),
			FString::Printf(TEXT("Task '%s' in State Tree '%s' takes only OnEnter and OnExit breakpoints; got Unset."), *TaskID.ToString(), *TreeName));
		const FString NoTree = TEXT("Pass a State Tree; got None.");
		AITEST_EQUAL(TEXT("Adding to None raises"), CaptureScriptErrors([Subsystem, &State1]() { Subsystem->AddBreakpoint(nullptr, State1.ID, EStateTreeBreakpointType::OnEnter); }), NoTree);
		AITEST_EQUAL(TEXT("Listing None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->GetBreakpoints(nullptr); }), NoTree);
		AITEST_EQUAL(TEXT("Clearing None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->RemoveAllBreakpoints(nullptr); }), NoTree);
		AITEST_EQUAL(TEXT("A refused breakpoint adds nothing"), Subsystem->GetBreakpoints(&StateTree).Num(), 4);

		Subsystem->RemoveAllBreakpoints(&StateTree);
		AITEST_TRUE(TEXT("Removing all leaves none"), Subsystem->GetBreakpoints(&StateTree).IsEmpty());
#else
		AITEST_EQUAL(TEXT("Breakpoints raise without the debugger"), CaptureScriptErrors([Subsystem, &StateTree, &State1]() { Subsystem->AddBreakpoint(&StateTree, State1.ID, EStateTreeBreakpointType::OnEnter); }),
			FString(TEXT("Breakpoints need the State Tree debugger, which this build does not include.")));
#endif // WITH_STATETREE_TRACE_DEBUGGER
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_DebuggerScripting_Breakpoints, "System.StateTree.DebuggerScripting.Breakpoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_DebuggerScripting_Traces : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		// Starting a recording opens a real trace connection, and a stop only closes it on a later frame, so this instant test leaves
		// the trace state as it found it. Starting and stopping a recording is verified in the editor.
		const bool bWasTracing = IStateTreeModule::Get().IsTracing();
		AITEST_EQUAL(TEXT("The script reports the module's tracing state"), Subsystem->AreDebuggerTracesEnabled(), bWasTracing);
		if (bWasTracing)
		{
			Subsystem->StartDebuggerTraces();
			AITEST_TRUE(TEXT("Starting while recording keeps recording"), Subsystem->AreDebuggerTracesEnabled());
		}
		else
		{
			Subsystem->StopDebuggerTraces();
			AITEST_FALSE(TEXT("Stopping when not recording does nothing"), Subsystem->AreDebuggerTracesEnabled());
		}
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_DebuggerScripting_Traces, "System.StateTree.DebuggerScripting.Traces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

} // UE::StateTree::Tests
