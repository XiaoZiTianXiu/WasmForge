// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IUAFAnimNodeDescHasAsset.h"
#include "IUAFAnimNodeDescHasParameterBindings.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"

#include "UAFAnimTreeNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class UUAFAnimTree;
	
	// Anim Node which references an AnimTree asset and creates the Anim Node from that asset
	USTRUCT(DisplayName = "Anim Tree")
	struct FUAFAnimTreeNodeDesc : public FUAFAnimNodeDesc
#if CPP
, public IUAFAnimNodeDescHasAsset
, public IAnimNodeDescHasParameterBindings
#endif
	{
		GENERATED_BODY()

		UE_API FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;

		// Edited via the FUAFAnimNodeDescEx asset selector, which hides this property in-place
		// (see GetAssetPropertyName).
		UPROPERTY(EditAnywhere, Category = Properties)
		TObjectPtr<UUAFAnimTree> AnimTree;

		/** Values for the anim tree's Parameter-scope variables, applied to each instance of the tree. */
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FUAFAssetParameterBindings Parameters;

		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IAnimNodeDataHasAsset impl
		UE_API virtual UObject* GetAsset() const override;
		UE_API virtual FName GetAssetPropertyName() const override;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		/** Rejects an anim tree that only a Modifier Tree node can play, or that no node can play. */
		UE_API virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const override;
#endif

		// IAnimNodeDescHasParameterBindings impl
		[[nodiscard]] virtual const FUAFAssetParameterBindings& GetParameterBindings() const override
		{
			return Parameters;
		}

#if WITH_EDITOR
		UE_API virtual bool RefreshParameterBindings(TArray<FName>* OutDroppedBindings = nullptr) override;
#endif
	};

	class FUAFAnimTreeNode : public FUAFAnimNode
	{
	public:
		/**
		 * Lets only the Modifier Tree node build an Anim Tree node for its modifier tree.
		 * The Modifier Input node of a modifier tree reads the input of the nearest host.
		 * So a modifier tree must play only for its host.
		 */
		class FHostedModifierTreeKey
		{
			FHostedModifierTreeKey() = default;

			friend class FUAFModifierTreeNode;
		};

		/**
		 * Plays only a tree that an Anim Tree node can play (see GetAnimTreePlayer), and outputs the empty pose for any other tree.
		 * @param	InParameterBindings		Values for the tree's Parameter variables, or null. Must outlive the node.
		 */
		UE_API FUAFAnimTreeNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimTree* InAsset, const FUAFAssetParameterBindings* InParameterBindings = nullptr);

		/**
		 * Plays the modifier tree of a Modifier Tree node.
		 * The Modifier Tree node checks that it can play the tree before it builds this node.
		 */
		FUAFAnimTreeNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimTree* InAsset, FHostedModifierTreeKey Key);

		static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

		// Pushes AssetInstance as the variables owner for our subtree; PostUpdate pops it
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		virtual FString GetDebugName() const override;
		virtual UStruct* GetDebugStruct() const override;
#endif
	
	protected:
		TObjectPtr<const UUAFAnimTree> Asset;
			
#if WITH_EDITOR
		int32 CompileCounter = 0;
#endif

		// Holds the anim tree asset's own variables, so its Local-scope variables resolve against it
		// rather than against the enclosing module or graph
		FUAFAssetInstance AssetInstance;

		// The desc's parameter bindings, or null when the node has none.
		const FUAFAssetParameterBindings* ParameterBindings = nullptr;

		// Applies ParameterBindings to AssetInstance.
		FAssetParameterBindingsInstance ParameterBindingsInstance;

	private:
		FUAFAnimTreeNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimTree* InAsset, bool bInIsHostedModifierTree, const FUAFAssetParameterBindings* InParameterBindings);

		// Adds the only child of this node, after applying the parameter bindings.
		// The child is the root of the tree, or the null pose node when this node cannot build the tree.
		void BuildChild(FUAFAnimGraphUpdateContext& Context);

		// True when a Modifier Tree node plays this node.
		// This node then plays the modifier tree, and the scope of the Modifier Tree node reaches the Modifier Input node of the tree.
		// Only the key constructor sets it to true.
		// A recompile reads it again, so a derived class must not change it.
		const bool bIsHostedModifierTree;
	};
}

#undef UE_API
