// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNextStateTree.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

#include "UAFAssetInstance.h"
#include "UAF/UAFAssetData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"

#include "UAFStateTreeNode.generated.h"

namespace UE::UAF::StateTree
{
	
struct FUAFStateTreeNodeDesc;

// Anim Node for playing a State tree
class FUAFStateTreeNode : public FUAFBlendStackNode
{
public:
	/**
	 * Plays InAsset's state tree.
	 * @param	InParameterBindings		Values for the state tree's Parameter variables, or null. Must outlive the node.
	 */
	FUAFStateTreeNode(FUAFAnimGraphUpdateContext& Context, const UAnimNextStateTree* InAsset, const FUAFAssetParameterBindings* InParameterBindings = nullptr);

	UAFSTATETREE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
	UAFSTATETREE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
	UAFSTATETREE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
	UAFSTATETREE_API void BlendTo(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodeDesc* NodeDesc,
						 const FUAFTransitionDesc* TransitionBlend);

	UAFSTATETREE_API void BlendTo(FUAFAnimGraphUpdateContext& Context, TConstStructView<FUAFGraphFactoryAsset> AssetData, FUAFTransitionDesc* TransitionBlend = nullptr);

#if UAF_TRACE_ENABLED
		virtual FString GetDebugName() const override;
		virtual UStruct* GetDebugStruct() const override;
#endif

private:

	TObjectPtr<const UAnimNextStateTree> Asset = nullptr;
	TObjectPtr<const UStateTree> StateTree = nullptr;
	FStateTreeInstanceData InstanceData;
	FStateTreeExecutionContext::FExternalGlobalParameters StateTreeExternalParameters;

	// Holds the state tree asset's Local/Internal variables
	FUAFAssetInstance AssetInstance;

	// Applies the desc's parameter bindings to AssetInstance.
	FAssetParameterBindingsInstance ParameterBindingsInstance;
};

USTRUCT(DisplayName = "State Tree")
struct FUAFStateTreeNodeDesc : public FUAFAnimNodeDesc
#if CPP
, public IUAFAnimNodeDescHasAsset
, public IAnimNodeDescHasParameterBindings
#endif
{
	GENERATED_BODY()
	
	UAFSTATETREE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	UAFSTATETREE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

	// HasAsset interface
	virtual UObject* GetAsset() const override
	{
		return StateTree;
	}

	virtual FName GetAssetPropertyName() const override
	{
		return GET_MEMBER_NAME_CHECKED(FUAFStateTreeNodeDesc, StateTree);
	}

	const UStateTree* GetStateTree() const
	{
		return StateTree ? StateTree->StateTree : nullptr;
	}

	void SetStateTree(UAnimNextStateTree* InStateTree)
	{
		StateTree = InStateTree;
	}

	// IAnimNodeDescHasParameterBindings impl
	[[nodiscard]] virtual const FUAFAssetParameterBindings& GetParameterBindings() const override
	{
		return Parameters;
	}

#if WITH_EDITOR
	UAFSTATETREE_API virtual bool RefreshParameterBindings(TArray<FName>* OutDroppedBindings = nullptr) override;
#endif

private:

	// State tree to play. Edited via the FUAFAnimNodeDescEx asset selector, which hides this property in-place
	// (see GetAssetPropertyName).
	UPROPERTY(EditAnywhere, Category = Properties)
	TObjectPtr<UAnimNextStateTree> StateTree;

	/** Values for the state tree's Parameter-scope variables, applied to each instance of the state tree. */
	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	FUAFAssetParameterBindings Parameters;
};
	
}