// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeNodeBase.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTransitionPayload.h"
#include "StateTreeConditionBase.generated.h"

struct FStateTreeExecutionContext;

enum class EStateTreeCompare : uint8
{
	Default,
	Invert,
};

/**
 * Base struct for all conditions.
 */
USTRUCT(meta = (Hidden))
struct FStateTreeConditionBase : public FStateTreeNodeBase
{
	GENERATED_BODY()
	
	/**
	 * @return True if the condition passes.
	 * To hand data to the tasks of the states the transition selects, call FStateTreeExecutionContext::AddTransitionPayload from here.
	 */
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const { return false; }

	/** @return the payloads authored on the transition this condition belongs to; empty for an enter condition, or outside TestCondition. */
	STATETREEMODULE_API TConstArrayView<FInstancedStruct> GetOwningTransitionPayloads(const FStateTreeExecutionContext& Context) const;

	/** @return the payload of type T authored on the transition this condition belongs to, or null. See GetOwningTransitionPayloads. */
	template<typename T>
	const T* FindOwningTransitionPayload(const FStateTreeExecutionContext& Context) const
	{
		return UE::StateTree::TransitionPayload::Find<T>(GetOwningTransitionPayloads(Context));
	}

	/**
	 * Called when a new state is entered and task is part of active states.
	 * Note: The condition instance data is shared between all the uses a State Tree asset.
	 *       You should not modify the instance data in this callback.    
	 * @param Context Reference to current execution context.
	 * @param Transition Describes the states involved in the transition
	 * @return Succeed/Failed will end the state immediately and trigger to select new state, Running will carry on to tick the state.
	 */
	virtual void EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const {}

	/**
	 * Called when a current state is exited and task is part of active states.
	 * Note: The condition instance data is shared between all the uses a State Tree asset.
	 *       You should not modify the instance data in this callback.    
	 * @param Context Reference to current execution context.
	 * @param Transition Describes the states involved in the transition
	 */
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const {}

	/**
	 * Called right after a state has been completed, but before new state has been selected. StateCompleted is called in reverse order to allow to propagate state to other Tasks that
	 * are executed earlier in the tree. Note that StateCompleted is not called if conditional transition changes the state.
	 * Note: The condition instance data is shared between all the uses a State Tree asset.
	 *       You should not modify the instance data in this callback.    
	 * @param Context Reference to current execution context.
	 * @param CompletionStatus Describes the running status of the completed state (Succeeded/Failed).
	 * @param CompletedActiveStates Active states at the time of completion.
	 */
	virtual void StateCompleted(FStateTreeExecutionContext& Context, const EStateTreeRunStatus CompletionStatus, const FStateTreeActiveStates& CompletedActiveStates) const {}

	UPROPERTY()
	EStateTreeExpressionOperand Operand = EStateTreeExpressionOperand::And;

	UPROPERTY()
	int8 DeltaIndent = 0;

	UPROPERTY()
	EStateTreeConditionEvaluationMode EvaluationMode = EStateTreeConditionEvaluationMode::Evaluated;

	/** If set to true, EnterState, ExitState, and StateCompleted are called on the condition. */
	uint8 bHasShouldCallStateChangeEvents : 1 = false;
	
	/**
	 * If set to true, the condition will receive EnterState/ExitState even if the state was previously active.
	 * Default value is true.
	 */
	uint8 bShouldStateChangeOnReselect : 1 = true;
};

/**
 * Base class (namespace) for all common Conditions that are generally applicable.
 * This allows schemas to safely include all conditions child of this struct. 
 */
USTRUCT(meta = (Hidden))
struct FStateTreeConditionCommonBase : public FStateTreeConditionBase
{
	GENERATED_BODY()
};
