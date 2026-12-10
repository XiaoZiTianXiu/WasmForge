// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Variables/AnimNextSharedVariables.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "StateTreeConditionBase.h"
#include "StateTreeReference.h"
#include "Traits/CallFunction.h"

#include "AnimNextStateTreeRigVMConditionBase.generated.h"

class UUAFSharedVariables;
class UUAFSharedVariables_EditorData;
class URigVMGraph;
class UStateTreeState;

struct FAnimNextStateTreeProgrammaticFunctionHeaderParams;
struct FStateTreeBindableStructDesc;
struct FStateTreeExecutionContext;
struct FUAFStateTreeContext;
struct FRigVMClient;

#define UE_API UAFSTATETREE_API

USTRUCT()
struct FAnimNextStateTreeRigVMConditionInstanceData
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
 * Wrapper for RigVM based Conditions. 
 */
USTRUCT(MinimalAPI)
struct FAnimNextStateTreeRigVMConditionBase : public FStateTreeConditionBase
{
	GENERATED_BODY()

	using FInstanceDataType = FAnimNextStateTreeRigVMConditionInstanceData;

public:

	//~ Begin FStateTreeConditionBase Interface
	virtual bool Link(FStateTreeLinker& Linker) override;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
	//~ End FStateTreeConditionBase Interface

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

	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "ConditionFunctionName is deprecated, use CallFunctionInfo.Function"))
	FName ConditionFunctionName = NAME_None;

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

	UPROPERTY()
	int32 ResultIndex = INDEX_NONE;

#if WITH_EDITORONLY_DATA
	UE_API bool Serialize(FArchive& Ar);
	UE_API void PostSerialize(const FArchive& Ar);
#endif // WITH_EDITORONLY_DATA

public:
	TStateTreeExternalDataHandle<FUAFStateTreeContext> TraitContextHandle;
};

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<FAnimNextStateTreeRigVMConditionBase> : public TStructOpsTypeTraitsBase2<FAnimNextStateTreeRigVMConditionBase>
{
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
};
#endif // WITH_EDITORONLY_DATA

#undef UE_API
