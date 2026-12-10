// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Debugger/StateTreeDebuggerTypes.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeReference.h"
#include "StateTreeViewModel.h"
#include "EditorSubsystem.h"
#include "UObject/ObjectKey.h"

#include "StateTreeEditingSubsystem.generated.h"

#define UE_API STATETREEEDITORMODULE_API

class SWidget;
class FStateTreeViewModel;
class FUICommandList;
struct FStateTreeCompilerLog;
struct FStateTreeEditorResult;

UCLASS(MinimalAPI)
class UStateTreeEditingSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()
public:
	UE_API UStateTreeEditingSubsystem();
	UE_API virtual void BeginDestroy() override;
	
	UE_API TSharedPtr<FStateTreeViewModel> FindViewModel(TNotNull<const UStateTree*> InStateTree) const;
	UE_API TSharedRef<FStateTreeViewModel> FindOrAddViewModel(TNotNull<UStateTree*> InStateTree);

	/** Create a state tree view widget for the viewmodel. */
	static UE_API TSharedRef<SWidget> GetStateTreeView(TSharedRef<FStateTreeViewModel> InViewModel, const TSharedRef<FUICommandList>& TreeViewCommandList);

	/** @return The editor data for a StateTree asset. */
	static UE_API TNotNull<UStateTreeEditorData*> GetEditorData(TNotNull<UStateTree*> StateTree);

	/** @return The editor data for a StateTree asset. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", Meta = (DisplayName = "Get Editor Data", ScriptName = "GetEditorData"))
	UE_API UStateTreeEditorData* K2_GetEditorData(UStateTree* StateTree) const;

	/** @return all states (including the child states of the sub trees). */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Get States", ScriptName = "GetStates"))
	UE_API TArray<UStateTreeState*> K2_GetStates(UStateTree* StateTree) const;

	/**
	 * Compile the state tree asset.
	 * It will compile the public and internal steps.
	 */
	static UE_API bool CompileStateTree(TNotNull<UStateTree*> InStateTree, FStateTreeCompilerLog& InOutLog);

	/** Compile the state tree asset. */
	UE_DEPRECATED(5.9, "Use CompileStateTreeWithResult, which reports the compiler's messages.")
	UFUNCTION(BlueprintCallable, Category = "StateTree", Meta = (DisplayName = "Compile (Deprecated)", ScriptName = "Compile", DeprecatedFunction, DeprecationMessage = "Use Compile With Result, which reports the compiler's messages."))
	UE_API bool K2_CompileStateTree(UStateTree* InStateTree);

	/**
	 * Compile the state tree asset.
	 * @return the compiler's verdict and diagnostics. Failure always includes a message, including for a null asset.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "CompileWithResult"))
	UE_API FStateTreeEditorResult CompileStateTreeWithResult(UStateTree* InStateTree);

	/** Whether the state tree asset is dirty and requires a compilation. */
	static UE_API bool NeedsRecompile(TNotNull<const UStateTree*> InStateTree);

	/** @return whether the State Tree has changed since it was last compiled, and must be compiled again before it can run. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "NeedsRecompile"))
	UE_API bool K2_NeedsRecompile(UStateTree* InStateTree) const;

	/**
	 * Runs the fix-up pass the editor runs on a State Tree when it opens or compiles it: corrects state parents and outers, gives nodes
	 * that share an ID new ones, removes bindings whose target no longer resolves, updates binding paths, renames state links to match
	 * their states, updates the parameters of linked states, removes nodes the schema does not allow, and replaces editor data or an
	 * editor schema of the wrong class. Replaced editor data is reported only as modified, and references to its old states are stale.
	 * The pass can be undone: on its own it is one transaction, left out of the undo history when it changes nothing; inside the
	 * caller's transaction it becomes part of that transaction.
	 * @return what the pass changed.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable))
	UE_API FStateTreeRepairReport RepairEditorData(UStateTree* InStateTree);

	/**
	 * @return the State Tree's estimated runtime memory from its compiled data, which a failed compile clears, part by part as the Statistics panel lists it:
	 * the largest estimate for one running instance, the instance overhead, evaluators, global tasks, shared data, extensions, then each subtree.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable))
	UE_API TArray<FStateTreeMemoryUsageInfo> GetEstimatedMemoryUsage(UStateTree* InStateTree) const;

	/**
	 * Mark the public and the internal steps of the state tree asset as dirty.
	 * It will require the state tree to be compiled before it can be used.
	 * It will affect the other assets that reference the state tree asset.
	 */
	static UE_API void MarkAsPubliclyModified(TNotNull<UStateTree*> InStateTree);

	/**
	 * Mark the internal step of the state tree asset as dirty.
	 * It will require the state tree to be compiled before it can be used.
	 */
	static UE_API void MarkAsModified(TNotNull<UStateTree*> InStateTree);

	/**
	 * Mark the state tree asset as dirty.
	 * It will require the state tree to be compiled before it can be used.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", Meta = (DisplayName = "Mark As Modified", ScriptName = "MarkAsModified"))
	UE_API void K2_MarkAsModified(UStateTree* InStateTree);

	/**
	 * Requests a full refresh of the StateTree editor UI.
	 * Call this after making changes to the StateTree via the K2_ API.
	 * No-op if no editor is open for the given StateTree.
	 */
	UE_API void RequestUIRefresh(TNotNull<UStateTree*> InStateTree);

	/** Requests a full refresh of the StateTree editor UI. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", Meta = (DisplayName = "Request UI Refresh", ScriptName = "RequestUIRefresh"))
	UE_API void K2_RequestUIRefresh(UStateTree* InStateTree);

	/**
	 * Validates and applies the schema restrictions on the StateTree.
	 * Also serves as the "safety net" of fixing up editor data following an editor operation.
	 * Updates state's link, removes the unused node while validating the StateTree asset.
	 */
	static UE_API void ValidateStateTree(TNotNull<UStateTree*> InStateTree);

	/** Calculates editor data hash of the asset. */
	static UE_API uint32 CalculateStateTreeHash(TNotNull<const UStateTree*> InStateTree);

public:
	//~ Tasks, conditions, evaluators, property functions, and consideration utilities are nodes.
	//~ In the editor, they use the FStateTreeEditorNode to save the data. There is 3 type of data:
	//~   Template: The actual type of the node (task, condition...).
	//~             Its data is shared with all instances and can't be modified.
	//~   Instance: The data that changed for each state tree instance.
	//~             The Template dictates its type. It can be data-bound to another property.
	//~   Execution runtime: The data that exists once for each instance of the state tree.
	//~             The Template dictates its type.
	//~ The Instance and Execution runtime can be a UObject or a Struct (FInstancedStruct). The Template dictates it.
	//~ When it's an UObject, you can modify its value directly.
	//~ When it's a FInstancedStruct, you need to set it after a modification.

	/** Gets the node template (struct) for the given node ID. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Get Node Template Data", ScriptName = "GetNodeTemplateData"))
	UE_API FInstancedStruct K2_GetNodeTemplateData(UStateTree* StateTree, FGuid ID) const;

	/** Gets the instance data for the given node ID. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Get Node Instance Data", ScriptName = "GetNodeInstanceData"))
	UE_API FInstancedStruct K2_GetNodeInstanceData(UStateTree* StateTree, FGuid ID) const;

	/** Gets the instance object for the given node ID. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Get Node Instance Object", ScriptName = "GetNodeInstanceObject"))
	UE_API UObject* K2_GetNodeInstanceObject(UStateTree* StateTree, FGuid ID) const;

	/** Gets the execution runtime data for the given node ID. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Get Node Execution Runtime Data", ScriptName = "GetNodeExecutionRuntimeData"))
	UE_API FInstancedStruct K2_GetNodeExecutionRuntimeData(UStateTree* StateTree, FGuid ID) const;

	/** Gets the execution runtime object for the given node ID. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Get Node Execution Runtime Object", ScriptName = "GetNodeExecutionRuntimeObject"))
	UE_API UObject* K2_GetNodeExecutionRuntimeObject(UStateTree* StateTree, FGuid ID) const;

	/** Sets the template data for the given node ID. The types must match. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Set Node Template Data", ScriptName = "SetNodeTemplateData"))
	UE_API bool K2_SetNodeTemplateData(UStateTree* StateTree, FGuid ID, UPARAM(Ref) const FInstancedStruct& NodeData);

	/** Sets the instance data for the given node ID. The types must match. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Set Node Instance Data", ScriptName = "SetNodeInstanceData"))
	UE_API bool K2_SetNodeInstanceData(UStateTree* StateTree, FGuid ID, UPARAM(Ref) const FInstancedStruct& InstanceData);

	/** Sets the execution runtime data for the given node ID. The types must match. */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Set Node Execution Runtime Data", ScriptName = "SetNodeExecutionRuntimeData"))
	UE_API bool K2_SetNodeExecutionRuntimeData(UStateTree* StateTree, FGuid ID, UPARAM(Ref) const FInstancedStruct& ExecutionRuntimeData);

	/**
	 * @return whether the task counts toward its state's completion. For a Blueprint task this is its instance object's setting.
	 * Raises a script error if TaskID is not a task in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsTaskConsideredForCompletion(UStateTree* StateTree, FGuid TaskID) const;

	/**
	 * @return whether the task's completion setting can be changed now: false for tasks that lock it (e.g. Debug Text)
	 * and for disabled tasks, matching when the task row shows the completion toggle.
	 * Raises a script error if TaskID is not a task in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool CanEditTaskConsideredForCompletion(UStateTree* StateTree, FGuid TaskID) const;

	/**
	 * Sets whether the task counts toward its state's completion, as the completion toggle on the task row does.
	 * Raises a script error if TaskID is not a task in StateTree, if the task is disabled, or if the task does not let this setting be changed.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetTaskConsideredForCompletion(UStateTree* StateTree, FGuid TaskID, bool bConsideredForCompletion);

	/**
	 * @return whether the task is enabled. A disabled task is skipped when the State Tree is compiled.
	 * Raises a script error if TaskID is not a task in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsTaskEnabled(UStateTree* StateTree, FGuid TaskID) const;

	/**
	 * Enables or disables the task, as the Task Enabled debug option on the task row does. Takes effect when the State Tree is compiled.
	 * Raises a script error if TaskID is not a task in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetTaskEnabled(UStateTree* StateTree, FGuid TaskID, bool bEnabled);

	/**
	 * @return how the condition's result is decided: evaluated normally, or forced to true or false.
	 * Raises a script error if ConditionID is not a condition in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API EStateTreeConditionEvaluationMode GetConditionEvaluationMode(UStateTree* StateTree, FGuid ConditionID) const;

	/**
	 * Sets how the condition's result is decided, as the condition debug options on the condition row do. Takes effect when the State Tree is compiled.
	 * Raises a script error if ConditionID is not a condition in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetConditionEvaluationMode(UStateTree* StateTree, FGuid ConditionID, EStateTreeConditionEvaluationMode EvaluationMode);

	/**
	 * Starts recording State Tree debugger traces, as the statetree.startdebuggertraces console command does. An open debugger
	 * that is not analysing another trace shows the recording. Does nothing if they are already being recorded.
	 * A trace connection closes a frame or two after a stop; a start in that window reports recording but records nothing,
	 * so let a frame pass between a stop and the next start.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StartDebuggerTraces();

	/**
	 * Stops recording State Tree debugger traces, as the debugger's stop button does. If recording started while another trace
	 * was running, that trace keeps running with its earlier channels; otherwise the whole trace session ends, including one
	 * the Rewind Debugger or a -trace command line started. Let a frame pass after a start before stopping, or the connection
	 * stays open. Does nothing if they are not being recorded.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StopDebuggerTraces();

	/**
	 * @return whether State Tree debugger traces are being recorded: a trace is running with the State Tree channel enabled,
	 * whether the debugger, the Rewind Debugger, a console command or a script started it.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool AreDebuggerTracesEnabled() const;

	/**
	 * Adds a breakpoint, as Break on Enter and Break on Exit on a state or task and the breakpoint toggle on a transition do.
	 * A state or a task takes OnEnter and OnExit, a transition takes OnTransition. Breakpoints stop the tree while the State Tree
	 * debugger is open; one on an element added since the last compile takes effect when the tree is next compiled. They are
	 * lost when the asset is reloaded or the debugger window is closed. Does nothing if the breakpoint already exists.
	 * @param ElementID The ID of a state, a task (including a global task) or a transition in StateTree.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API void AddBreakpoint(UStateTree* StateTree, FGuid ElementID, EStateTreeBreakpointType BreakpointType);

	/** Removes a breakpoint, including one left behind on a deleted element. Does nothing if there is no such breakpoint. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RemoveBreakpoint(UStateTree* StateTree, FGuid ElementID, EStateTreeBreakpointType BreakpointType);

	/** Removes all of the State Tree's breakpoints, as the debugger's Remove All Breakpoints button does. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RemoveAllBreakpoints(UStateTree* StateTree);

	/** @return whether the element has the breakpoint. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool HasBreakpoint(UStateTree* StateTree, FGuid ElementID, EStateTreeBreakpointType BreakpointType) const;

	/** @return the State Tree's breakpoints, including any left behind on elements deleted since. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FStateTreeEditorBreakpoint> GetBreakpoints(UStateTree* StateTree) const;

	/**
	 * Duplicates states with their children, tasks, conditions, transitions and the bindings into them, as Duplicate in the State
	 * Tree view does. The copies get new IDs. All of them go right after the first listed state that is not inside another listed
	 * state, under that state's parent. A state listed twice, or contained in another of the states, is duplicated once. Undoable.
	 * @return the top-level copies, in order.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<UStateTreeState*> DuplicateStates(UStateTree* StateTree, const TArray<UStateTreeState*>& States);

	/**
	 * @return the states with their children and the bindings into them, as the text Copy in the State Tree view puts on the
	 * clipboard. Paste it with PasteStates, into this or another State Tree, or in the State Tree view.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API FString CopyStates(UStateTree* StateTree, const TArray<UStateTreeState*>& States);

	/**
	 * Pastes states from text copied with CopyStates or Copy in the State Tree view, as Paste does. The pasted states get new IDs.
	 * A transition or binding that points at a state or node that was not copied with them keeps pointing at it; in another
	 * State Tree that target does not exist, and the tree does not compile until it is retargeted. Undoable.
	 * @param ParentState The state to paste into, or None to paste the states as subtrees.
	 * @param Index Where among ParentState's children, or the subtrees, to insert the states; -1 appends them.
	 * @return the top-level pasted states, in order.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<UStateTreeState*> PasteStates(UStateTree* StateTree, const FString& Text, UStateTreeState* ParentState, int32 Index = -1);

	/**
	 * Searches the State Tree, matching Text (ignoring case) against property values and display names, as the Find window does,
	 * and also inside nodes' data and against node types (a node's struct or Blueprint class). Any State Tree the tree refers to,
	 * such as a linked asset, is searched too; check each result's StateTree before using its IDs. Maps, sets and optional values are
	 * not searched.
	 * To find nodes by type, FindNodesOfType is exact.
	 * @return one entry per match.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FStateTreeFindResult> FindInStateTree(UStateTree* StateTree, const FString& Text) const;

	/**
	 * @return the IDs of the State Tree's own nodes (tasks, conditions, evaluators, considerations and property functions) of NodeType
	 * or a type derived from it. Linked assets are not searched.
	 * @param NodeType A node struct or a Blueprint node class, passed as the struct or class object rather than a Python type: for
	 * example unreal.find_object(None, "/Script/StateTreeModule.StateTreeDelayTask"), blueprint.generated_class() or
	 * unreal.StateTreeTaskBlueprintBase.static_class().
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FGuid> FindNodesOfType(UStateTree* StateTree, const UStruct* NodeType) const;

	/**
	 * @return the active states of a running State Tree, outermost first, with each state's completion status and its tasks' status.
	 * A tree's global tasks come as their own entry. Empty when the tree is not running.
	 * @param StateTreeOwner The object that runs the tree and holds its State Tree reference and instance data, such as a State Tree component.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FStateTreeActiveStateInfo> GetActiveStates(UObject* StateTreeOwner) const;

	/**
	 * @return a copy of the reference whose parameters match its State Tree's, keeping overridden values, as the Details panel does when it shows the reference.
	 * Apply the copy with a State Tree component's SetStateTreeReference while its tree is not running; a running component keeps its reference.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API FStateTreeReference SyncStateTreeReferenceParameters(const FStateTreeReference& Reference) const;

	/** @return the parameter's value in the reference as text: its overridden value, or else the State Tree's default. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FString GetStateTreeReferenceParameterValue(const FStateTreeReference& Reference, FName ParameterName) const;

	/**
	 * Sets a parameter's value from text, in the format the Details panel copies and pastes, and marks it overridden, as ticking the
	 * parameter's override checkbox and editing its value does. The reference passed in is not changed and no change notifications are
	 * sent, so a component in Play In Editor is not rebuilt. Apply the copy with a State Tree component's SetStateTreeReference while its
	 * tree is not running; the tree uses the parameters from its next start.
	 * @return the edited copy of the reference.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API FStateTreeReference SetStateTreeReferenceParameterValue(const FStateTreeReference& Reference, FName ParameterName, const FString& Value) const;

	/**
	 * Stops overriding a parameter, as unticking its override checkbox does, so it takes the State Tree's default value again.
	 * The reference passed in is not changed; apply the copy as for SetStateTreeReferenceParameterValue.
	 * @return the edited copy of the reference.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API FStateTreeReference ClearStateTreeReferenceParameterOverride(const FStateTreeReference& Reference, FName ParameterName) const;

	/** @return the names of the reference's overridden parameters, in the State Tree's parameter order. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FName> GetStateTreeReferenceOverriddenParameterNames(const FStateTreeReference& Reference) const;

private:
	void HandlePostGarbageCollect();
	void HandlePostCompile(const UStateTree& InStateTree);

protected:
	TMap<FObjectKey, TSharedPtr<FStateTreeViewModel>> StateTreeViewModels;
	FDelegateHandle PostGarbageCollectHandle;
	FDelegateHandle PostCompileHandle;
};

#undef UE_API
