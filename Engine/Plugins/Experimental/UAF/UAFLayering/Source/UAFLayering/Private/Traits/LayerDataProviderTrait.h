// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Traits/LayerDataProviderTraitData.h"
#include "TraitCore/Trait.h"
#include "TraitInterfaces/IContinuousBlend.h"
#include "TraitInterfaces/IHierarchy.h"
#include "TraitInterfaces/IUpdate.h"

namespace UE::UAF
{
struct FLayerDataProviderTrait : FAdditiveTrait, IUpdate, IContinuousBlend, IHierarchy
{
	DECLARE_ANIM_TRAIT(FLayerDataProviderTrait, FAdditiveTrait)

	struct FInstanceData : FTrait::FInstanceData
	{
		Layering::FUAFLayerBlendData InstanceBlendData;
		
		// Trait handle to execute cache only parts of the graph
		FTraitPtr CacheOnlyInput;
		
		// Cached owning asset instance, used to resolve bindings
		FAnimNextGraphInstance* OwningAssetInstance = nullptr;
		
		void Construct(const FExecutionContext& Context, const FTraitBinding& Binding);
	};

	using FSharedData = FUAFLayerDataProviderTraitSharedData;
	
	// IUpdate impl
	virtual void PostUpdate(FUpdateTraversalContext& Context, const TTraitBinding<IUpdate>& Binding, const FTraitUpdateState& TraitState) const override;
	
	// IContinuousBlend impl - this allows us to override the weight and blend mask for any lower blend trait 
	virtual float GetBlendWeight(const FExecutionContext& Context, const TTraitBinding<IContinuousBlend>& Binding, int32 ChildIndex) const override;
	virtual const UUAFSkeletonBlendMask* GetBlendMask(const FExecutionContext& Context, const TTraitBinding<IContinuousBlend>& Binding, int32 ChildIndex) const override;
	
	// IHierarchy Impl
	virtual uint32 GetNumChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding) const override;
	virtual void GetChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding, FChildrenArray& Children) const override;

#if WITH_EDITOR
	virtual bool IsHidden() const override { return true; };
#endif
	
private:
#if UAF_TRACE_ENABLED
	// Traces layer information for rewind debugger integration
	void TraceLayer(FExecutionContext& Context, const TTraitBinding<IUpdate>& Binding) const;
#endif
	
};
}
