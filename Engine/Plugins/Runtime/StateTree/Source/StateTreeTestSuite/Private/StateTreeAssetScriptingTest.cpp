// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTypes.h"

#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "PropertyBindingPath.h"
#include "ScopedTransaction.h"
#include "StateTree.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditorSchema.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeState.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::StateTree::Tests
{

namespace Private
{
	/** Swaps in an empty undo buffer for the test, so the repairs it makes stay out of the editor's undo history. */
	struct FScopedTestTransactions
	{
		FScopedTestTransactions()
			: Original(GEditor->Trans.Get())
			, Test(NewObject<UTransBuffer>())
		{
			Test->Initialize(8 * 1024 * 1024);
			GEditor->Trans = Test.Get();
		}

		~FScopedTestTransactions()
		{
			GEditor->Trans = Original.Get();
		}

		TStrongObjectPtr<UTransactor> Original;
		TStrongObjectPtr<UTransBuffer> Test;
	};
}

struct FStateTreeTest_AssetScripting_ScriptExposure : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FName ScriptFunctions[] = { GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, K2_NeedsRecompile),
			GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, RepairEditorData), GET_FUNCTION_NAME_CHECKED(UStateTreeEditingSubsystem, GetEstimatedMemoryUsage) };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = UStateTreeEditingSubsystem::StaticClass()->FindFunctionByName(FunctionName);
			AITEST_NOT_NULL(*FString::Printf(TEXT("%s is reflected"), *FunctionName.ToString()), Function);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE(*FString::Printf(TEXT("%s is not exposed to Blueprints"), *FunctionName.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_AssetScripting_ScriptExposure, "System.StateTree.AssetScripting.ScriptExposure");

struct FStateTreeTest_AssetScripting_NeedsRecompile : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		// These edits do not mark the tree modified, so only the editor data hash shows them; that check can be turned off.
		IConsoleVariable* UseHash = IConsoleManager::Get().FindConsoleVariable(TEXT("StateTree.Compiler.UseHashToDetermineIfAssetNeedsCompile"));
		AITEST_NOT_NULL(TEXT("The hash check setting exists"), UseHash);
		const bool bPreviousUseHash = UseHash->GetBool();
		UseHash->Set(true, ECVF_SetByCode);
		ON_SCOPE_EXIT
		{
			UseHash->Set(bPreviousUseHash, ECVF_SetByCode);
		};

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		Root.AddTask<FTestTask_PrintValue>(FName("Task"));

		AITEST_TRUE(TEXT("A tree that was never compiled needs compiling"), Subsystem->K2_NeedsRecompile(&StateTree));
		AITEST_TRUE(TEXT("The tree compiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);
		AITEST_FALSE(TEXT("A tree just compiled does not need compiling"), Subsystem->K2_NeedsRecompile(&StateTree));

		Root.AddTask<FTestTask_PrintValue>(FName("Added"));
		AITEST_TRUE(TEXT("An edit since the compile makes the tree need compiling"), Subsystem->K2_NeedsRecompile(&StateTree));

		AITEST_EQUAL(TEXT("A None tree raises"), CaptureScriptErrors([Subsystem]() { Subsystem->K2_NeedsRecompile(nullptr); }), FString(TEXT("Pass the State Tree to check; got None.")));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_AssetScripting_NeedsRecompile, "System.StateTree.AssetScripting.NeedsRecompile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_AssetScripting_RepairEditorData : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		AITEST_NOT_NULL(TEXT("The transaction buffer exists"), GEditor->Trans.Get());
		AITEST_FALSE(TEXT("No user transaction is active"), GEditor->Trans->IsActive() || GIsTransacting);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);
		const Private::FScopedTestTransactions Transactions;

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		EditorData.SetFlags(RF_Transactional);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		UStateTreeState& ChildA = Root.AddChildState(FName("A"));
		UStateTreeState& ChildB = Root.AddChildState(FName("B"));
		const FGuid TaskA = Root.AddTask<FTestTask_PrintValue>(FName("TaskA")).ID;
		Root.AddTask<FTestTask_PrintValue>(FName("TaskB"));
		const FGuid GlobalTask = EditorData.AddGlobalTask<FTestTask_PrintValue>(FName("GlobalTask")).ID;
		EditorData.AddPropertyBinding(FPropertyBindingPath(GlobalTask, FName("OutputValue")), FPropertyBindingPath(TaskA, FName("Value")));
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &ChildB);
		// Undo reloads Root and reallocates its transitions, so the transition is looked up each time.
		auto TransitionLink = [&Root]() -> FStateTreeStateLink& { return Root.Transitions[0].State; };

		// The first pass completes the hand-built editor data: it adds the missing editor schema and the transactional flags.
		AITEST_TRUE(TEXT("Adding the missing editor schema counts as a change"), Subsystem->RepairEditorData(&StateTree).bModified);
		AITEST_NOT_NULL(TEXT("The editor schema is added"), EditorData.EditorSchema.Get());

		const int32 TransactionCount = Transactions.Test->GetQueueLength();
		FStateTreeRepairReport Report = Subsystem->RepairEditorData(&StateTree);
		AITEST_FALSE(TEXT("Repairing a sound tree changes nothing"), Report.bModified);
		AITEST_TRUE(TEXT("Repairing a sound tree reports nothing"), Report.ReparentedStates.IsEmpty() && Report.NewNodeIDToPreviousID.IsEmpty()
			&& Report.RemovedNodes.IsEmpty() && Report.RemovedBindingCount == 0);
		AITEST_EQUAL(TEXT("A repair that changes nothing leaves no transaction"), Transactions.Test->GetQueueLength(), TransactionCount);

		// Scripts batch edits in one transaction; a repair inside it must leave the caller's transaction open and undoable.
		{
			FScopedTransaction Outer(INVTEXT("Rename state"));
			ChildA.Modify();
			ChildA.Name = FName("Renamed");
			Report = Subsystem->RepairEditorData(&StateTree);
			AITEST_FALSE(TEXT("A repair inside the caller's transaction changes nothing in a sound tree"), Report.bModified);
			AITEST_TRUE(TEXT("The caller's transaction is still open after the repair"), GEditor->Trans->IsActive());
		}
		AITEST_EQUAL(TEXT("The caller's transaction is recorded once"), Transactions.Test->GetQueueLength(), TransactionCount + 1);
		AITEST_TRUE(TEXT("The caller's edit can be undone"), GEditor->UndoTransaction());
		AITEST_EQUAL(TEXT("Undo restores the caller's edit"), ChildA.Name, FName("A"));

		AITEST_TRUE(TEXT("The tree compiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);
		AITEST_FALSE(TEXT("A compiled tree is not marked modified"), StateTree.IsEditorDataDirty());
		TransitionLink().Name = FName("Stale");
		Report = Subsystem->RepairEditorData(&StateTree);
		AITEST_TRUE(TEXT("Renaming a stale state link counts as a change"), Report.bModified);
		AITEST_TRUE(TEXT("A link rename is not listed"), Report.ReparentedStates.IsEmpty() && Report.NewNodeIDToPreviousID.IsEmpty()
			&& Report.RemovedNodes.IsEmpty() && Report.RemovedBindingCount == 0);
		AITEST_EQUAL(TEXT("The link takes its state's name"), TransitionLink().Name, FName("B"));
		AITEST_TRUE(TEXT("A repair that changes the tree marks it modified"), StateTree.IsEditorDataDirty());

		ChildA.Parent = nullptr;
		Root.Tasks[1].ID = TaskA;
		const FGuid MissingStruct = FGuid::NewGuid();
		EditorData.AddPropertyBinding(FPropertyBindingPath(GlobalTask, FName("OutputValue")), FPropertyBindingPath(MissingStruct, FName("Value")));
		auto HasBindingInto = [&EditorData](const FGuid& TargetStruct)
			{
				return EditorData.EditorBindings.GetBindings().ContainsByPredicate([&TargetStruct](const FStateTreePropertyPathBinding& Binding)
					{
						return Binding.GetTargetPath().GetStructID() == TargetStruct;
					});
			};
		AITEST_EQUAL(TEXT("The broken tree has two bindings"), EditorData.EditorBindings.GetBindings().Num(), 2);

		Report = Subsystem->RepairEditorData(&StateTree);
		AITEST_TRUE(TEXT("The repair changes the tree"), Report.bModified);
		AITEST_EQUAL(TEXT("One state is reparented"), Report.ReparentedStates.Num(), 1);
		AITEST_TRUE(TEXT("The reparented state is listed"), Report.ReparentedStates.Num() == 1 && Report.ReparentedStates[0] == &ChildA);
		AITEST_TRUE(TEXT("The state has its parent back"), ChildA.Parent == &Root);
		const FGuid NewID = Root.Tasks[1].ID;
		AITEST_TRUE(TEXT("The duplicate task has a new ID"), NewID.IsValid() && NewID != TaskA);
		AITEST_EQUAL(TEXT("One node ID is reassigned"), Report.NewNodeIDToPreviousID.Num(), 1);
		const FGuid* PreviousID = Report.NewNodeIDToPreviousID.Find(NewID);
		AITEST_TRUE(TEXT("The new ID maps to the duplicate ID"), PreviousID && *PreviousID == TaskA);
		AITEST_EQUAL(TEXT("The binding to a missing struct is counted as removed"), Report.RemovedBindingCount, 1);
		AITEST_FALSE(TEXT("The binding to a missing struct is gone"), HasBindingInto(MissingStruct));
		AITEST_TRUE(TEXT("The binding into the task is kept and copied to its duplicate"), HasBindingInto(TaskA) && HasBindingInto(NewID));
		AITEST_TRUE(TEXT("No node is reported removed"), Report.RemovedNodes.IsEmpty());

		AITEST_TRUE(TEXT("The repair can be undone"), GEditor->UndoTransaction());
		AITEST_NULL(TEXT("Undo restores the wrong parent"), ChildA.Parent.Get());
		AITEST_TRUE(TEXT("Undo restores the duplicate ID"), Root.Tasks[1].ID == TaskA);
		AITEST_TRUE(TEXT("Undo restores the removed binding and drops the copy"), HasBindingInto(MissingStruct) && !HasBindingInto(NewID));
		AITEST_TRUE(TEXT("The repair can be redone"), GEditor->RedoTransaction());
		AITEST_TRUE(TEXT("Redo fixes the parent again"), ChildA.Parent == &Root);
		AITEST_TRUE(TEXT("Redo reassigns the ID again"), Root.Tasks[1].ID == NewID);

		// The test schema allows multiple tasks, so the editor schema removes a Single Task, resetting it in place.
		ChildB.SingleTask.InitializeAs<FTestTask_PrintValue>(&ChildB, FName("Single"));
		const FGuid SingleTask = ChildB.SingleTask.ID;
		AITEST_TRUE(TEXT("The Single Task has an ID"), SingleTask.IsValid());
		Report = Subsystem->RepairEditorData(&StateTree);
		AITEST_FALSE(TEXT("The Single Task is removed"), ChildB.SingleTask.GetNode().IsValid());
		AITEST_TRUE(TEXT("The removed Single Task is reported"), Report.bModified && Report.RemovedNodes.Num() == 1 && Report.RemovedNodes.Contains(SingleTask));
		AITEST_TRUE(TEXT("A removed node is not reported as given a new ID"), Report.NewNodeIDToPreviousID.IsEmpty());

		AITEST_EQUAL(TEXT("A None tree raises"), CaptureScriptErrors([Subsystem]() { Subsystem->RepairEditorData(nullptr); }), FString(TEXT("Pass the State Tree to repair; got None.")));
		{
			FScopedScriptExceptionCapture Capture;
			const FStateTreeRepairReport NoneReport = Subsystem->RepairEditorData(nullptr);
			AITEST_TRUE(TEXT("From C++, a None tree reports nothing and raises no error"), !NoneReport.bModified && Capture.GetCapturedMessage().IsEmpty());
		}
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_AssetScripting_RepairEditorData, "System.StateTree.AssetScripting.RepairEditorData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_AssetScripting_EstimatedMemoryUsage : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The State Tree editing subsystem exists"), Subsystem);

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		Root.AddTask<FTestTask_PrintValue>(FName("Task"));
		Root.AddChildState(FName("Child")).AddTask<FTestTask_PrintValue>(FName("ChildTask"));

		AITEST_EQUAL(TEXT("A tree that was never compiled raises"), CaptureScriptErrors([Subsystem, &StateTree]() { Subsystem->GetEstimatedMemoryUsage(&StateTree); }),
			FString::Printf(TEXT("State Tree '%s' has not compiled successfully, so it has no memory estimate; compile it first."), *StateTree.GetName()));
		AITEST_EQUAL(TEXT("A None tree raises"), CaptureScriptErrors([Subsystem]() { Subsystem->GetEstimatedMemoryUsage(nullptr); }), FString(TEXT("Pass the State Tree to measure; got None.")));

		AITEST_TRUE(TEXT("The tree compiles"), Subsystem->CompileStateTreeWithResult(&StateTree).bSuccess);
		const TArray<FStateTreeMemoryUsageInfo> Usages = Subsystem->GetEstimatedMemoryUsage(&StateTree);
		const TArray<FStateTreeMemoryUsage> Expected = StateTree.CalculateEstimatedMemoryUsage();
		AITEST_EQUAL(TEXT("Every part the Statistics panel lists is returned"), Usages.Num(), Expected.Num());
		for (int32 Index = 0; Index < Usages.Num() && Index < Expected.Num(); ++Index)
		{
			AITEST_EQUAL(TEXT("The part keeps its name"), Usages[Index].Name, Expected[Index].Name);
			AITEST_EQUAL(TEXT("The part keeps its node count"), Usages[Index].NodeCount, Expected[Index].NodeCount);
			AITEST_EQUAL(TEXT("The part keeps its memory estimate"), Usages[Index].EstimatedMemoryUsage, Expected[Index].EstimatedMemoryUsage);
			AITEST_EQUAL(TEXT("The part keeps its child node count"), Usages[Index].ChildNodeCount, Expected[Index].ChildNodeCount);
			AITEST_EQUAL(TEXT("The part keeps its child memory estimate"), Usages[Index].EstimatedChildMemoryUsage, Expected[Index].EstimatedChildMemoryUsage);
		}

		AITEST_TRUE(TEXT("The first part is the whole tree's estimate"), Usages.Num() > 0 && Usages[0].State == nullptr && Usages[0].NodeCount > 0 && Usages[0].EstimatedMemoryUsage > 0);
		const FStateTreeMemoryUsageInfo* RootUsage = Usages.FindByPredicate([&Root](const FStateTreeMemoryUsageInfo& Usage) { return Usage.State == &Root; });
		AITEST_NOT_NULL(TEXT("The subtree's part names its root state"), RootUsage);
		AITEST_TRUE(TEXT("The subtree's part counts its tasks"), RootUsage->NodeCount >= 2);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_AssetScripting_EstimatedMemoryUsage, "System.StateTree.AssetScripting.EstimatedMemoryUsage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

} // namespace UE::StateTree::Tests
