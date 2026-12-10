// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IStateTreeSchemaProvider.h"
#include "StateTreeNodeBase.h"
#include "StateTreeEditorNode.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeEvents.h"
#include "StateTreeState.generated.h"

#define UE_API STATETREEEDITORMODULE_API

class UStateTreeState;
class UStateTree;

namespace UE::StateTree::Editor
{
	/** Generates Event GUID based on existing guid, used for states / transitions. */
	inline FGuid MakeEventID(const FGuid& InSourceID)
	{
		return FGuid::Combine(InSourceID, FGuid::NewDeterministicGuid(TEXT("Event")));
	}

} // namespace UE::StateTree::Editor

/**
 * Editor representation of an event description.
 */
USTRUCT()
struct FStateTreeEventDesc
{
	GENERATED_BODY()

	FStateTreeEventDesc() = default;

	FStateTreeEventDesc(FGameplayTag InTag)
		: Tag(InTag)
	{}

	/** Event Tag. */
	UPROPERTY(EditDefaultsOnly, Category = "Event")
	FGameplayTag Tag;

	/** Event Payload Struct. */
	UPROPERTY(EditDefaultsOnly, Category = "Event")
	TObjectPtr<const UScriptStruct> PayloadStruct;

	/** If set to true, the event is consumed (later state selection cannot react to it) if state selection can be made. */
	UPROPERTY(EditDefaultsOnly, Category = "Event")
	bool bConsumeEventOnSelect = true;
	
	bool IsValid() const
	{
		return Tag.IsValid() || PayloadStruct;
	}

	FStateTreeEvent& GetTemporaryEvent()
	{
		TemporaryEvent.Tag = Tag;
		TemporaryEvent.Payload = FInstancedStruct(PayloadStruct);

		return TemporaryEvent;
	}

	bool operator==(const FStateTreeEventDesc& Other) const
	{
		return Tag == Other.Tag && PayloadStruct == Other.PayloadStruct;
	}

private:
	/** Temporary event used as a source value in bindings. */
	UPROPERTY(Transient)
	FStateTreeEvent TemporaryEvent;
};

/**
 * StateTree's internal delegate listener used exclusively in transitions.
 */
USTRUCT()
struct FStateTreeTransitionDelegateListener
{
	GENERATED_BODY()
};

/**
 * Editor representation of a transition in StateTree
 */
USTRUCT(BlueprintType)
struct FStateTreeTransition
{
	GENERATED_BODY()

	// Macro needed to avoid deprecation errors with members being copied or created.
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FStateTreeTransition() = default;
	UE_API FStateTreeTransition(const EStateTreeTransitionTrigger InTrigger, const EStateTreeTransitionType InType, const UStateTreeState* InState = nullptr);
	UE_API FStateTreeTransition(const EStateTreeTransitionTrigger InTrigger, const FGameplayTag InEventTag, const EStateTreeTransitionType InType, const UStateTreeState* InState = nullptr);
	FStateTreeTransition(const FStateTreeTransition&) = default;
	FStateTreeTransition(FStateTreeTransition&&) = default;
	FStateTreeTransition& operator=(const FStateTreeTransition&) = default;
	FStateTreeTransition& operator=(FStateTreeTransition&&) = default;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddConditionWithOuter(TNotNull<UStateTreeState*> InState, TArgs&&... InArgs)
	{
		FStateTreeEditorNode& CondNode = Conditions.AddDefaulted_GetRef();
		CondNode.InitializeAs<T>(InState, Forward<TArgs>(InArgs)...);
		return static_cast<TStateTreeEditorNode<T>&>(CondNode);
	}

	template<typename T, typename... TArgs>
	UE_DEPRECATED(5.8, "Use AddConditionWithOuter that takes a TNotNull<UStateTreeState*> Outer.")
	TStateTreeEditorNode<T>& AddCondition(TArgs&&... InArgs)
	{
		FStateTreeEditorNode& CondNode = Conditions.AddDefaulted_GetRef();
		CondNode.ID = FGuid::NewGuid();
		CondNode.Node.InitializeAs<T>(Forward<TArgs>(InArgs)...);
		const FStateTreeNodeBase& Node = CondNode.Node.GetMutable<FStateTreeNodeBase>();
		if (const UScriptStruct* InstanceType = Cast<const UScriptStruct>(Node.GetInstanceDataType()))
		{
			CondNode.Instance.InitializeAs(InstanceType);
		}
		if (const UScriptStruct* InstanceType = Cast<const UScriptStruct>(Node.GetExecutionRuntimeDataType()))
		{
			CondNode.ExecutionRuntimeData.InitializeAs(InstanceType);
		}
		return static_cast<TStateTreeEditorNode<T>&>(CondNode);
	}

	FGuid GetEventID() const
	{
		return UE::StateTree::Editor::MakeEventID(ID);
	}

	bool operator==(const FStateTreeTransition& Other) const
	{
		return ID == Other.ID;
	}

	UE_API void PostSerialize(const FArchive& Ar);

public:
	/** When to try trigger the transition. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Transition")
	EStateTreeTransitionTrigger Trigger = EStateTreeTransitionTrigger::OnStateCompleted;

	/** Defines the event required to be present during state selection for the transition to trigger. */
	UPROPERTY(EditDefaultsOnly, Category = "Transition", DisplayName = "Required Event")
	FStateTreeEventDesc RequiredEvent; 

	/** Transition target state. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Transition", meta=(DisplayName="Transition To"))
	FStateTreeStateLink State;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Transition")
	FGuid ID;

	/** Listener to the selected delegate dispatcher. */
	UPROPERTY(EditDefaultsOnly, Category = "Transition", DisplayName = "Delegate")
	FStateTreeTransitionDelegateListener DelegateListener;

	/**
	 * Transition priority when multiple transitions happen at the same time.
	 * During transition handling, the transitions are visited from leaf to root.
	 * The first visited transition, of highest priority, that leads to a state selection, will be activated.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Transition")
	EStateTreeTransitionPriority Priority = EStateTreeTransitionPriority::Normal;

	/** Delay the triggering of the transition. */
	UPROPERTY(EditDefaultsOnly, Category = "Transition")
	bool bDelayTransition = false;

	/** Transition delay duration in seconds. */
	UPROPERTY(EditDefaultsOnly, Category = "Transition", meta = (EditCondition = "bDelayTransition", UIMin = "0", ClampMin = "0", UIMax = "25", ClampMax = "25", ForceUnits="s"))
	float DelayDuration = 0.0f;

	/** Transition delay random variance in seconds. */
	UPROPERTY(EditDefaultsOnly, Category = "Transition", meta = (EditCondition = "bDelayTransition", UIMin = "0", ClampMin = "0", UIMax = "25", ClampMax = "25", ForceUnits="s"))
	float DelayRandomVariance = 0.0f;

	/** Expression of conditions that need to evaluate to true to allow transition to be triggered. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Transition", meta = (BaseStruct = "/Script/StateTreeModule.StateTreeConditionBase", BaseClass = "/Script/StateTreeModule.StateTreeConditionBlueprintBase"))
	TArray<FStateTreeEditorNode> Conditions;

	/** 
	 * The target state and all the following states will be reactivated. Their instance data will be reinstantiated and will receive EnterState. 
	 * Note: Only enabled when target state is within the nested state (Parent or self). As this only changes behavior for nested states.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Transition", meta = (HideEditConditionToggle))
	EStateTreeTransitionChangeTypeRules ReactivateTargetState = EStateTreeTransitionChangeTypeRules::Default;

	/** True if the Transition is Enabled (i.e. not explicitly disabled in the asset). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Debug")
	bool bTransitionEnabled = true;

	/** Data carried by the transition and delivered to the selected states' tasks in EnterState (FStateTreeTransitionResult::Payloads). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Transition", meta = (BaseStruct = "/Script/StateTreeModule.StateTreeTransitionPayloadBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> Payloads;

#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(all, "Use RequiredEvent.Tag instead.")
	UPROPERTY()
	FGameplayTag EventTag_DEPRECATED;
#endif // WITH_EDITORONLY_DATA
};

template<>
struct TStructOpsTypeTraits<FStateTreeTransition> : public TStructOpsTypeTraitsBase2<FStateTreeTransition>
{
	enum 
	{
		WithPostSerialize = true,
	};
};


USTRUCT()
struct FStateTreeStateParameters
{
	GENERATED_BODY()

	void ResetParametersAndOverrides()
	{
		// Reset just the parameters, keep the bFixedLayout intact.
		Parameters.Reset();
		PropertyOverrides.Reset();
	}

	/** Removes overrides that do appear in Parameters. */
	UE_API void RemoveUnusedOverrides();
	
	UPROPERTY(EditDefaultsOnly, Category = Parameters)
	FInstancedPropertyBag Parameters;

	/** Overrides for parameters. */
	UPROPERTY()
	TArray<FGuid> PropertyOverrides;

	UPROPERTY(EditDefaultsOnly, Category = Parameters)
	bool bFixedLayout = false;

	UPROPERTY(EditDefaultsOnly, Category = Parameters, meta = (IgnoreForMemberInitializationTest))
	FGuid ID;
};

/**
 * Editor representation of a state in StateTree
 */
UCLASS(MinimalAPI, BlueprintType, EditInlineNew, CollapseCategories, meta = (DisallowLevelActorReference = true))
class UStateTreeState : public UObject, public IStateTreeSchemaProvider
{
	GENERATED_BODY()

public:
	UE_API UStateTreeState(const FObjectInitializer& ObjectInitializer);
	UE_API virtual ~UStateTreeState() override;

	UE_API virtual void PostInitProperties() override;
	UE_API virtual void PreEditChange(FEditPropertyChain& PropertyAboutToChange) override;
	UE_API virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
	UE_API virtual void PostLoad() override;;
	UE_API void UpdateParametersFromLinkedSubtree();
	UE_API void OnTreeCompiled(const UStateTree& StateTree);

	/** @return The top state of this state's subtree: this state, if it has no parent. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable))
	UE_API const UStateTreeState* GetRootState() const;
	UE_API UStateTreeState* GetNextSiblingState() const;
	UE_API UStateTreeState* GetNextSelectableSiblingState() const;

	/** @return The names of the states from the root state down to this one, separated by '/', e.g. "Root/Combat/Attack". For display: names are not escaped and need not be unique. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable))
	UE_API FString GetPath() const;
	
	/** @return true if the property of specified ID is overridden. */
	bool IsParametersPropertyOverridden(const FGuid PropertyID) const
	{
		return Parameters.PropertyOverrides.Contains(PropertyID);
	}

	/** Sets the override status of specified property by ID. */
	UE_API void SetParametersPropertyOverridden(const FGuid PropertyID, const bool bIsOverridden);

	/** @returns Default parameters from linked state or asset). */
	UE_API const FInstancedPropertyBag* GetDefaultParameters() const;
	
	//~ StateTree Builder API
	/** @return state link to this state. */
	UE_API FStateTreeStateLink GetLinkToState() const;

	/** Adds child state with specified name. */
	UE_API UStateTreeState& AddChildState(const FName ChildName, const EStateTreeStateType StateType = EStateTreeStateType::State);

	/**
	 * Adds child state with specified name.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Child State", ScriptName = "AddChildState"))
	UE_API UStateTreeState* K2_AddChildState(FName ChildName, EStateTreeStateType StateType);

	/**
	 * Moves an existing child state to a specific location in the children list.
	 * @return true if moved; false when the child is already at that index.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Move Child State", ScriptName = "MoveChildState"))
	UE_API bool K2_MoveChildState(UStateTreeState* ChildState, int32 Index);

	/**
	 * Removes a child state. The removed state no longer has a parent.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Remove Child State", ScriptName = "RemoveChildState"))
	UE_API bool K2_RemoveChildState(UStateTreeState* ChildState);

	/**
	 * Adds enter condition of specified type.
	 * @return reference to the new condition.
	 */
	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddEnterCondition(TArgs&&... InArgs)
	{
		FStateTreeEditorNode& CondNode = EnterConditions.AddDefaulted_GetRef();
		CondNode.InitializeAs<T>(this, Forward<TArgs>(InArgs)...);
		return static_cast<TStateTreeEditorNode<T>&>(CondNode);
	}

	/**
	 * Adds an enter condition of specified type.
	 * @param EnterCondition The condition's struct. From Python, pass the struct object, found by its path when its type is not
	 * exported: unreal.find_object(None, "/Script/StateTreeModule.StateTreeCompareBoolCondition").
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Enter Condition", ScriptName = "AddEnterCondition", MetaStruct = "/Script/StateTreeModule.StateTreeConditionBase"))
	UE_API FGuid K2_AddEnterCondition(UScriptStruct* EnterCondition);

	/**
	 * Adds a Blueprint enter condition of specified type.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Blueprint Enter Condition", ScriptName = "AddBlueprintEnterCondition"))
	UE_API FGuid K2_AddBlueprintEnterCondition(TSubclassOf<UStateTreeConditionBlueprintBase> EnterCondition);

	/**
	 * Moves an existing enter condition to a specific location in the enter condition list.
	 * @return true if moved; false when the enter condition is already at that index.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Move Enter Condition", ScriptName = "MoveEnterCondition"))
	UE_API bool K2_MoveEnterCondition(FGuid EnterCondition, int32 Index);

	/**
	 * Removes an existing enter condition.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Remove Enter Condition", ScriptName = "RemoveEnterCondition"))
	UE_API bool K2_RemoveEnterCondition(FGuid EnterCondition);

	/**
	 * Adds enter utility consideration of specified type.
	 * @return reference to the new consideration.
	 */
	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddConsideration(TArgs&&... InArgs)
	{
		FStateTreeEditorNode& ConsiderationNode = Considerations.AddDefaulted_GetRef();
		ConsiderationNode.InitializeAs<T>(this, Forward<TArgs>(InArgs)...);
		return static_cast<TStateTreeEditorNode<T>&>(ConsiderationNode);
	}

	/**
	 * Adds a consideration of specified type.
	 * @param Consideration The consideration's struct. From Python, pass the struct object, found by its path when its type is not
	 * exported: unreal.find_object(None, "/Script/StateTreeModule.StateTreeConstantConsideration").
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Consideration", ScriptName = "AddConsideration", MetaStruct = "/Script/StateTreeModule.StateTreeConsiderationBase"))
	UE_API FGuid K2_AddConsideration(UScriptStruct* Consideration);

	/**
	 * Adds a Blueprint consideration of specified type.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Blueprint Consideration", ScriptName = "AddBlueprintConsideration"))
	UE_API FGuid K2_AddBlueprintConsideration(TSubclassOf<UStateTreeConsiderationBlueprintBase> Consideration);

	/**
	 * Moves an existing consideration to a specific location in the consideration list.
	 * @return true if moved; false when the consideration is already at that index.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Move Consideration", ScriptName = "MoveConsideration"))
	UE_API bool K2_MoveConsideration(FGuid Consideration, int32 Index);

	/**
	 * Removes an existing consideration.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Remove Consideration", ScriptName = "RemoveConsideration"))
	UE_API bool K2_RemoveConsideration(FGuid Consideration);

	/**
	 * Adds Task of specified type.
	 * @return reference to the new Task.
	 */
	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddTask(TArgs&&... InArgs)
	{
		FStateTreeEditorNode& TaskItem = Tasks.AddDefaulted_GetRef();
		TaskItem.InitializeAs<T>(this, Forward<TArgs>(InArgs)...);
		return static_cast<TStateTreeEditorNode<T>&>(TaskItem);
	}

	/**
	 * Adds a task of specified type.
	 * @param Task The task's struct. From Python, pass the struct object, found by its path when its type is not exported:
	 * unreal.find_object(None, "/Script/StateTreeModule.StateTreeDelayTask").
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Task", ScriptName = "AddTask", MetaStruct = "/Script/StateTreeModule.StateTreeTaskBase"))
	UE_API FGuid K2_AddTask(UScriptStruct* Task);

	/**
	 * Adds a Blueprint task of specified type.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Add Blueprint Task", ScriptName = "AddBlueprintTask"))
	UE_API FGuid K2_AddBlueprintTask(TSubclassOf<UStateTreeTaskBlueprintBase> Task);

	/**
	 * Moves an existing task to a specific location in the task list.
	 * @return true if moved; false when the task is already at that index.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Move Task", ScriptName = "MoveTask"))
	UE_API bool K2_MoveTask(FGuid Task, int32 Index);

	/**
	 * Removes an existing task.
	 * @note You must call UStateTreeEditingSubsystem::MarkAsModified to notify the system that the tree has been modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "StateTree", meta = (DisplayName = "Remove Task", ScriptName = "RemoveTask"))
	UE_API bool K2_RemoveTask(FGuid Task);

public:
	/** Sets linked state and updates parameters to match the linked state. */
	UE_API void SetLinkedState(FStateTreeStateLink InStateLink);

	/** Sets linked asset and updates parameters to match the linked asset. */
	UE_API void SetLinkedStateAsset(UStateTree* InLinkedAsset);
	
	/**
	 * Adds Transition.
	 * @return reference to the new Transition.
	 */
	UE_API FStateTreeTransition& AddTransition(const EStateTreeTransitionTrigger InTrigger, const EStateTreeTransitionType InType, const UStateTreeState* InState = nullptr);
	/**
	 * Adds Transition.
	 * @return reference to the new Transition.
	 */
	UE_API FStateTreeTransition& AddTransition(const EStateTreeTransitionTrigger InTrigger, const FGameplayTag InEventTag, const EStateTreeTransitionType InType, const UStateTreeState* InState = nullptr);

	/**
	 * Adds a transition to this state.
	 * @param TargetState The state a Go To State transition goes to, in the same State Tree. Pass None for the other types.
	 * @param EventTag The event an On Event transition waits for. Pass an empty tag for the other triggers.
	 * @return The ID of the new transition.
	 * @note This and the transition functions below edit as the editor does: in their own transaction, marking the tree modified.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "AddTransition"))
	UE_API FGuid K2_AddTransition(EStateTreeTransitionTrigger Trigger, EStateTreeTransitionType TransitionType, UStateTreeState* TargetState, FGameplayTag EventTag);

	/**
	 * Moves an existing transition to a specific location in the transition list. Of the transitions that trigger together, the first of the highest priority is taken.
	 * @return true if moved; false when the transition is already at that index.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "MoveTransition"))
	UE_API bool K2_MoveTransition(FGuid Transition, int32 Index);

	/** Removes an existing transition with its conditions. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "RemoveTransition"))
	UE_API bool K2_RemoveTransition(FGuid Transition);

	/**
	 * @return a copy of the transition of this state with the given ID. The instance objects of its Blueprint conditions are not
	 * copied: they are the state's own, so change them through the state, not through the copy.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "GetTransition"))
	UE_API FStateTreeTransition K2_GetTransition(FGuid Transition) const;

	/**
	 * Sets what triggers a transition of this state.
	 * @param EventTag The tag of the event an On Event transition waits for. Pass an empty tag for the other triggers.
	 * @param PayloadStruct The payload struct of the event an On Event transition waits for, instead of or with the tag. Pass None for the other triggers.
	 * @note The other triggers keep the event of an On Event transition, hidden, as when the trigger is changed in the details panel.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionTrigger"))
	UE_API void K2_SetTransitionTrigger(FGuid Transition, EStateTreeTransitionTrigger Trigger, FGameplayTag EventTag, const UScriptStruct* PayloadStruct);

	/**
	 * Sets where a transition of this state goes.
	 * @param TargetState The state a Go To State transition goes to, in the same State Tree. Pass None for the other types.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionTarget"))
	UE_API void K2_SetTransitionTarget(FGuid Transition, EStateTreeTransitionType TransitionType, UStateTreeState* TargetState);

	/** Sets which of the transitions that trigger together is taken: the first of the highest priority. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionPriority"))
	UE_API void K2_SetTransitionPriority(FGuid Transition, EStateTreeTransitionPriority Priority);

	/**
	 * Sets whether a transition of this state waits before it is taken.
	 * @param Duration Seconds to wait.
	 * @param RandomVariance Seconds added to or subtracted from Duration at random.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionDelay"))
	UE_API void K2_SetTransitionDelay(FGuid Transition, bool bDelayTransition, float Duration, float RandomVariance);

	/**
	 * Sets the event an On Event transition of this state waits for: its tag, its payload struct, or both.
	 * @param bConsumeEventOnSelect Whether a selection the event leads to consumes it, so that later selections cannot react to it.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionRequiredEvent"))
	UE_API void K2_SetTransitionRequiredEvent(FGuid Transition, FGameplayTag EventTag, const UScriptStruct* PayloadStruct, bool bConsumeEventOnSelect);

	/**
	 * Sets whether a transition of this state to an already active state enters it and the states after it again, with new instance data:
	 * ForceChanged always does, ForceSustained never does, and Default leaves it to the schema's state selection rules.
	 * As in the details panel, it is set only on a transition to a state this state is nested in: itself, one of its parents, or a state
	 * that links to the subtree it is in, and that state's parents.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionReactivateTargetState"))
	UE_API void K2_SetTransitionReactivateTargetState(FGuid Transition, EStateTreeTransitionChangeTypeRules ReactivateTargetState);

	/** Enables or disables a transition of this state, as the transition's debug option does. A disabled transition is never taken. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "SetTransitionEnabled"))
	UE_API void K2_SetTransitionEnabled(FGuid Transition, bool bTransitionEnabled);

	/**
	 * Adds a condition of specified type to a transition of this state.
	 * @param Condition The condition's struct. From Python, pass the struct object, found by its path when its type is not exported:
	 * unreal.find_object(None, "/Script/StateTreeModule.StateTreeCompareBoolCondition").
	 * @return The ID of the new condition.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "AddTransitionCondition"))
	UE_API FGuid K2_AddTransitionCondition(FGuid Transition, UScriptStruct* Condition);

	/**
	 * Adds a Blueprint condition of specified type to a transition of this state.
	 * @return The ID of the new condition.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "AddBlueprintTransitionCondition"))
	UE_API FGuid K2_AddBlueprintTransitionCondition(FGuid Transition, TSubclassOf<UStateTreeConditionBlueprintBase> Condition);

	/**
	 * Moves an existing condition to a specific location in a transition's condition list.
	 * @return true if moved; false when the condition is already at that index.
	 */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "MoveTransitionCondition"))
	UE_API bool K2_MoveTransitionCondition(FGuid Transition, FGuid Condition, int32 Index);

	/** Removes an existing condition from a transition of this state. */
	UFUNCTION(Category = "StateTree", meta = (PythonCallable, ScriptName = "RemoveTransitionCondition"))
	UE_API bool K2_RemoveTransitionCondition(FGuid Transition, FGuid Condition);

private:
	void AddTransitionImpl(FStateTreeTransition& Transition);

public:

	const FStateTreeTransition* GetTransitionByID(const FGuid TransitionID) const
	{
		return Transitions.FindByPredicate([TransitionID](const FStateTreeTransition& Other)
			{
				return Other.ID == TransitionID;
			});
	}
	
	const FStateTreeEditorNode* GetNodeByID(const FGuid NodeID) const
	{
		for (const FStateTreeEditorNode& EnterCondition : EnterConditions)
		{
			if (EnterCondition.ID == NodeID)
			{
				return &EnterCondition;
			}
		}
		for (const FStateTreeEditorNode& Task : Tasks)
		{
			if (Task.ID == NodeID)
			{
				return &Task;
			}
		}
		for (const FStateTreeEditorNode& Consideration : Considerations)
		{
			if (Consideration.ID == NodeID)
			{
				return &Consideration;
			}
		}
		
		if (SingleTask.ID == NodeID)
		{
			return &SingleTask;
		}
		
		return nullptr;
	}

	FGuid GetEventID() const
	{
		return UE::StateTree::Editor::MakeEventID(ID);
	}

	//~ IStateTreeSchemaProvider API
	/**  @return Class of schema used by the state tree containing this state. */
	UE_API virtual TSubclassOf<UStateTreeSchema> GetSchema() const override;

	//~IStateTreeSchemaProvider API

	//~ Note: these properties are customized out in FStateTreeStateDetails, adding a new property might require to adjust the customization.
	
	/** Display name of the State */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "State")
	FName Name;

	/** Description of the State */
	UPROPERTY(EditDefaultsOnly, Category = "State", meta=(MultiLine))
	FString Description;

	/** GameplayTag describing the State */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "State")
	FGameplayTag Tag;

	/** Display color of the State */
	UPROPERTY(EditDefaultsOnly, Category = "State", DisplayName = "Color")
	FStateTreeEditorColorRef ColorRef;

	/** Type the State, allows e.g. states to be linked to other States. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "State")
	EStateTreeStateType Type = EStateTreeStateType::State;

	/** How to treat child states when this State is selected.  */
	UPROPERTY(EditDefaultsOnly, Category = "State")
	EStateTreeStateSelectionBehavior SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	
	/** How tasks will complete the state. Only tasks that are considered for completion can complete the state. */
	UPROPERTY(EditDefaultsOnly, Category = "State")
	EStateTreeTaskCompletionType TasksCompletion = EStateTreeTaskCompletionType::Any;

	/** Subtree to run as extension of this State. */
	UPROPERTY(EditDefaultsOnly, Category = "State", Meta=(DirectStatesOnly, SubtreesOnly))
	FStateTreeStateLink LinkedSubtree;

	/** Another State Tree asset to run as extension of this State. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "State")
	TObjectPtr<UStateTree> LinkedAsset = nullptr;

	/** 
	 * Tick rate in seconds the state tasks and transitions should tick.
	 * If set the state cannot sleep.
	 * If set all the other states (children or parents) will also tick at that rate.
	 * If more than one active states has a custom tick rate then the smallest custom tick rate wins.
	 * If not set, the state will tick every frame unless the state tree is allowed to sleep.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "State", meta = (EditCondition = "bHasCustomTickRate", ClampMin = 0.0f))
	float CustomTickRate = 0.0f;

	/** Activate the CustomTickRate. */
	UPROPERTY(EditDefaultsOnly, Category = "State", meta=(InlineEditConditionToggle))
	bool bHasCustomTickRate = false;

	/**
	 * If true, state parameter bindings are copied each task tick, not only when the state is entered or exited.
	 * Has no effect on ScheduledTick.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "State")
	bool bCopyParameterBindingsOnTick = false;

	/** Parameters of this state. If the state is linked to another state or asset, the parameters are for the linked state. */
	UPROPERTY(EditDefaultsOnly, Category = "State")
	FStateTreeStateParameters Parameters;

	/** Should state's required event and enter conditions be evaluated when transition leads directly to it's child. */
	UPROPERTY(EditDefaultsOnly, Category = "Enter Conditions")
	bool bCheckPrerequisitesWhenActivatingChildDirectly = true;

	UPROPERTY(EditDefaultsOnly, Category = "Enter Conditions", meta=(InlineEditConditionToggle))
	bool bHasRequiredEventToEnter = false;

	/** Defines the event required to be present during state selection for the state to be selected. */
	UPROPERTY(EditDefaultsOnly, Category = "Enter Conditions", meta = (EditCondition = "bHasRequiredEventToEnter"))
	FStateTreeEventDesc RequiredEventToEnter;
	
	/** Weight used to scale the normalized final utility score for this state */
	UPROPERTY(EditDefaultsOnly, Category = "Utility", meta=(ClampMin=0))
	float Weight = 1.f;

	/** Expression of enter conditions that needs to evaluate true to allow the state to be selected. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enter Conditions", meta = (BaseStruct = "/Script/StateTreeModule.StateTreeConditionBase", BaseClass = "/Script/StateTreeModule.StateTreeConditionBlueprintBase"))
	TArray<FStateTreeEditorNode> EnterConditions;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tasks", meta = (BaseStruct = "/Script/StateTreeModule.StateTreeTaskBase", BaseClass = "/Script/StateTreeModule.StateTreeTaskBlueprintBase"))
	TArray<FStateTreeEditorNode> Tasks;

	/** Expression used to calculate a selection utility score for state weighing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utility", meta = (BaseStruct = "/Script/StateTreeModule.StateTreeConsiderationBase", BaseClass = "/Script/StateTreeModule.StateTreeConsiderationBlueprintBase"))
	TArray<FStateTreeEditorNode> Considerations;

	// Single item used when schema calls for single task per state.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Task", meta = (BaseStruct = "/Script/StateTreeModule.StateTreeTaskBase", BaseClass = "/Script/StateTreeModule.StateTreeTaskBlueprintBase"))
	FStateTreeEditorNode SingleTask;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Transitions")
	TArray<FStateTreeTransition> Transitions;

	UPROPERTY(Instanced, BlueprintReadOnly, Category = "State")
	TArray<TObjectPtr<UStateTreeState>> Children;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "State", meta = (IgnoreForMemberInitializationTest))
	FGuid ID;

	UPROPERTY(meta = (ExcludeFromHash))
	bool bExpanded = true;

	UPROPERTY(EditDefaultsOnly, Category = "State")
	bool bEnabled = true;

	/** The state this state is a child of. None for a subtree's root state. */
	UPROPERTY(meta = (ExcludeFromHash, PythonReadOnly))
	TObjectPtr<UStateTreeState> Parent = nullptr;

private:

	/** Transaction temporary. Transitions we captured in PreEdit for remove / move comparision */
	TArray<FStateTreeTransition> PreEditTransitions;
	/** Handle for the UE::StateTree::Delegates::OnPostCompile delegate */
	FDelegateHandle PostCompileHandle;
};

#undef UE_API
