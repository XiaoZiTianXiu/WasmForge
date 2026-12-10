// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextStateTreeTypes.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "StateTreeTaskBase.h"
#include "Traits/CallFunction.h"

#include "AnimNextStateTreeRigVMTaskBase.generated.h"

class UAnimNextDataInterface;
class UAnimNextDataInterface_EditorData;
class URigVMGraph;
class UStateTreeState;

struct FAnimNextStateTreeProgrammaticFunctionHeaderParams;
struct FStateTreeBindableStructDesc;
struct FStateTreeExecutionContext;
struct FRigVMClient;
struct FUAFStateTreeContext;

#define UE_API UAFSTATETREE_API

USTRUCT()
struct UE_API FAnimNextStateTreeRigVMTaskInstanceData
{
	GENERATED_BODY()

	/** Parameters to use to call the function */
	UPROPERTY(EditAnywhere, Category = "Parameters", Meta = (FixedLayout, ShowOnlyInnerProperties))
	FInstancedPropertyBag Parameters;
	
	/** Cached function call parameter data */
	TArray<UE::UAF::FFunctionArg, TInlineAllocator<8>> Inputs;
	TArray<UE::UAF::FFunctionArg, TInlineAllocator<8>> Outputs;
};

/**
 * Wrapper for RigVM based Tasks. 
 */
USTRUCT(MinimalAPI)
struct FAnimNextStateTreeRigVMTaskBase : public FAnimNextStateTreeTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FAnimNextStateTreeRigVMTaskInstanceData;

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
	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
	virtual void PostEditNodeChangeChainProperty(const FPropertyChangedChainEvent& PropertyChangedEvent, FStateTreeDataView InstanceDataView) override;
#endif
	//~ End FStateTreeNodeBase Interface
	
#if WITH_EDITOR
	/** Regenerates the instance data property bag if the cached schema has drifted from the resolved function signature. Invoked from UAnimNextStateTree_EditorData::OnPreCompileAsset. */
	UE_API void OnPreCompileAsset(FStateTreeDataView InstanceDataView);
#endif

public:
#if WITH_EDITORONLY_DATA
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "RigVMFunctionHeader is deprecated, use CallFunctionInfo.FunctionHeader"))
	FRigVMGraphFunctionHeader RigVMFunctionHeader = FRigVMGraphFunctionHeader();

	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "TaskFunctionName is deprecated, use CallFunctionInfo.Function"))
	FName TaskFunctionName = NAME_None;

	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "InternalEventName is deprecated, use CallFunctionInfo.FunctionEvent"))
	FName InternalEventName = NAME_None;

	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "CallFunctionInfo is deprecated, Use FunctionReference"))
	FUAFCallFunctionInfo CallFunctionInfo;

	/** Bag to hold defaults for function signature. Used to perform manual delta serialization for defaults as InstancedPropertyBag doesn't support that */
	UPROPERTY()
	FInstancedPropertyBag DefaultValues;
#endif

	/** Rename-robust function reference (GUID + owning asset). Runtime dispatch + display reads this. */
	UPROPERTY(EditAnywhere, Category = "Call Function", meta = (DisplayName="Function"))
	FAnimNextFunctionReference FunctionReference;

	UPROPERTY(EditAnywhere, Category = "Call Function")
	EStateTreeFunctionCallFrequency CallFunctionFrequency = EStateTreeFunctionCallFrequency::OnEnter;

	UPROPERTY()
	int32 ResultIndex = INDEX_NONE;

public:
#if WITH_EDITORONLY_DATA
	UE_API bool Serialize(FArchive& Ar);
	UE_API void PostSerialize(const FArchive& Ar);
#endif

public:

	TStateTreeExternalDataHandle<FUAFStateTreeContext> TraitContextHandle;

protected:

	/** Internal impl to call some RigVM function */
	EStateTreeRunStatus CallFunction(FStateTreeExecutionContext& Context) const;
};

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<FAnimNextStateTreeRigVMTaskBase> : public TStructOpsTypeTraitsBase2<FAnimNextStateTreeRigVMTaskBase>
{
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
};
#endif

#undef UE_API
