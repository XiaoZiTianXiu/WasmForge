// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IUAFLayerNode.h"
#include "UAFLayeringCommonTypes.h"
#include "UAFLayerNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFBlendOutModifierNode.h"
#include "UAF/AnimNodes/IUAFNodeContentState.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFPopPoseAnimOp.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"

#include "UAFLayerAnimNode.generated.h"

#define UE_API UAFLAYERING_API

namespace UE::UAF::Layering
{
	USTRUCT(DisplayName = "Default Layer", meta = (Hidden))
	struct FUAFDefaultLayerNodeDesc : public FUAFLayerNodeDesc
	{
		GENERATED_BODY()
		
		// The name of this layer 
		UPROPERTY(EditAnywhere, Category = Properties)
		FName LayerName = NAME_None;
		
		// Which blend type this layer is performing between its own content and the previous layers output 
		UPROPERTY(EditAnywhere, Category = Properties)
		EUAFLayerBlendMode BlendMode = EUAFLayerBlendMode::Blend;

		// Properties that drive this layers behavior 
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFLayerProperties LayerProperties; 
		
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx Content;
		
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Base class for layer nodes within a layer stack. Each layer node wraps a single content child node.
	// It is expected to consume the previous layers output and blend it together with the output of its own child node.
	// Lifecycle is managed by the owning FUAFLayerStackNode, and it is not advised to use this node standalone.
	// A layer fades away when it gets disabled, so it marks its content as blending out while that happens.
	// Content that exposes IUAFNodeContentState also suspends the layer while it has nothing to play.
	class FUAFLayerNode : public FUAFBlendOutModifierNode, public IUAFLayerNode
	{
	public:
		// Deliberately no clone factory. Without an id of its own, a layer would clone as a plain blend out modifier.
		UAF_DECLARE_ANIMNODE(FUAFLayerNode)

		UE_API FUAFLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFDefaultLayerNodeDesc& InLayerDesc);
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		
		UE_API virtual void ResetBlendState() override;
		UE_API virtual bool CanBePruned() const override;
		UE_API virtual bool IsFullyBlendedOut() const override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		
	protected:
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if DO_CHECK
		UE_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs) override;
#endif

	protected:
		// Returns the content state, or null if the content does not expose one.
		// Also gives the content state the fade out duration binding of the layer.
		// A modifier in the content can replace the node that exposes the content state.
		// For example, a Modifier Tree node swaps its tree, and the update context then destroys the old node.
		// So the layer queries the content state in each update and never keeps the pointer.
		UE_API IUAFNodeContentState* FindContentState();

		// Layer description for this layer
		const FUAFDefaultLayerNodeDesc& LayerDesc;

		// Instance data for this layers blend (discrete blend when a layer gets enabled/disabled)
		// Keeps track of things like the effective layer weight to use, the active alpha blend, blend times etc
		FUAFLayerBlendData LayerBlendInstanceData;
	};

	// A layer node for cache only layers.
	// Applies no blend, but tracks its activation like any other layer so it can be pruned and driven by its content.
	// Once a disabled layer is pruned it stops writing its cache. Unless something else writes a cache under the
	// same name, readers of that cache then get the reference pose.
	class FUAFCacheOnlyLayerNode : public FUAFLayerNode
	{
	public:
		UE_API FUAFCacheOnlyLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFDefaultLayerNodeDesc& InLayerDesc);

	protected:
#if DO_CHECK
		UE_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs) override;
#endif
	};

	// A layer node that performs a simple two-way blend between its child nodes output and the topmost entry on the eval stack
	class FUAFBlendLayerNode : public FUAFLayerNode
	{
	public:
		UE_API FUAFBlendLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFDefaultLayerNodeDesc& InLayerDesc);
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
	protected:
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
	
	private:
		FUAFBlendTwoAnimOp BlendOp;
	};
	
	// A layer node that performs a per value blend between its child nodes output and the topmost entry on the eval stack
	class FUAFBlendPerValueLayerNode : public FUAFLayerNode
	{
	public:
		UE_API FUAFBlendPerValueLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFDefaultLayerNodeDesc& InLayerDesc);
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
	protected:
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
		
	private:
		FUAFBlendTwoPerValueAnimOp BlendOp;
	};
	
	// A layer node that applies the output of its child node as an additive to the topmost entry on the eval stack  
	class FUAFAdditiveLayerNode : public FUAFLayerNode
	{
	public:
		UE_API FUAFAdditiveLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFDefaultLayerNodeDesc& InLayerDesc);
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
	protected:
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
		
	private:
		FUAFApplyAdditiveAnimOp AdditiveOp;
	};
}

#undef UE_API
