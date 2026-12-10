// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextStateTreeTypes.h"
#include "StateTreeLinker.h"
#include "StructUtils/PropertyBag.h"
#include "UAFStateTreeContext.h"
#include "Variables/AnimNextVariableReference.h"

#include "UAFStateTreeSetVariableTask.generated.h"

struct FStateTreeExecutionContext;
struct FStateTreeTransitionResult;

/** Instance data for FUAFStateTreeSetVariableTask. */
USTRUCT()
struct FUAFStateTreeSetVariableTaskInstanceData
{
	GENERATED_BODY()

	/** Which UAF variable to write. */
	UPROPERTY(EditAnywhere, Category = Variable)
	FAnimNextVariableReference Variable;

	/** Value to write. Automatically reshaped to match Variable's type when Variable changes. */
	UPROPERTY(EditAnywhere, Category = Variable, Meta = (FixedLayout, ShowOnlyInnerProperties))
	FInstancedPropertyBag Value;
};

/**
 * StateTree task that writes a single UAF shared variable.
 * Stack multiple instances of this task in one state to write multiple variables independently.
 */
USTRUCT(MinimalAPI, DisplayName = "UAF Set Variable")
struct FUAFStateTreeSetVariableTask : public FAnimNextStateTreeTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FUAFStateTreeSetVariableTaskInstanceData;

public:

	//~ Begin FStateTreeTaskBase Interface
	virtual bool Link(FStateTreeLinker& Linker) override;
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void StateCompleted(FStateTreeExecutionContext& Context, const EStateTreeRunStatus CompletionStatus, const FStateTreeActiveStates& CompletedActiveStates) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	//~ End FStateTreeTaskBase Interface

	//~ Begin FStateTreeNodeBase Interface
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
#if WITH_EDITOR
	virtual void PostEditInstanceDataChangeChainProperty(const FPropertyChangedChainEvent& PropertyChangedEvent, FStateTreeDataView InstanceDataView) override;
#endif
	//~ End FStateTreeNodeBase Interface

public:

	UPROPERTY(EditAnywhere, Category = "Call Function")
	EStateTreeFunctionCallFrequency CallFunctionFrequency = EStateTreeFunctionCallFrequency::OnEnter;

public:

	TStateTreeExternalDataHandle<FUAFStateTreeContext> ContextHandle;

protected:

	/** Internal impl to call some RigVM function */
	EStateTreeRunStatus SetVariable(FStateTreeExecutionContext& Context) const;
};
