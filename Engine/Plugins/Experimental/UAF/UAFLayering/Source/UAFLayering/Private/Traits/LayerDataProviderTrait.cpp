// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Traits/LayerDataProviderTrait.h"

#include "UAFLayeringUtils.h"
#include "UAFLayerStack.h"
#include "UAFLogging.h"
#include "RewindDebugger/UAFLayeringTrace.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "TraitCore/NodeInstance.h"

namespace UE::UAF
{
	AUTO_REGISTER_ANIM_TRAIT(FLayerDataProviderTrait)

	#define TRAIT_INTERFACE_ENUMERATOR(GeneratorMacro) \
	GeneratorMacro(IContinuousBlend) \
	GeneratorMacro(IUpdate) \
	GeneratorMacro(IHierarchy) \
	
	GENERATE_ANIM_TRAIT_IMPLEMENTATION(FLayerDataProviderTrait, TRAIT_INTERFACE_ENUMERATOR, NULL_ANIM_TRAIT_INTERFACE_ENUMERATOR, NULL_ANIM_TRAIT_EVENT_ENUMERATOR)
	#undef TRAIT_INTERFACE_ENUMERATOR
	
	void FLayerDataProviderTrait::FInstanceData::Construct(const FExecutionContext& Context, const FTraitBinding& Binding)
	{
		const FSharedData* SharedData = Binding.GetSharedData<FSharedData>();
		const FUAFLayerProperties& LayerProperties = SharedData->LayerProperties;
		
		// Cached the asset instance to resolve bindings 
		if (const FNodeInstance* NodeInstance = Binding.GetTraitPtr().GetNodeInstance())
		{
			OwningAssetInstance = &NodeInstance->GetOwner();
		}
		
		// Resolve bindings to be setup with our starting values
		InstanceBlendData.bLayerEnabled = LayerProperties.LayerEnabled.GetValue(OwningAssetInstance);
		InstanceBlendData.TargetLayerWeight = LayerProperties.DesiredLayerWeight.GetValue(OwningAssetInstance);
		InstanceBlendData.EffectiveLayerWeight = LayerProperties.DesiredLayerWeight.GetValue(OwningAssetInstance);
		InstanceBlendData.LayerBlendInTime = LayerProperties.BlendInTime.GetValue(OwningAssetInstance);
		InstanceBlendData.LayerBlendOutTime = LayerProperties.BlendOutTime.GetValue(OwningAssetInstance);
		
		if (UCurveFloat* BoundCurve = LayerProperties.BlendCurve.GetValue<UCurveFloat>(OwningAssetInstance))
		{
			InstanceBlendData.AlphaBlend.SetBlendOption(EAlphaBlendOption::Custom);
			InstanceBlendData.AlphaBlend.SetCustomCurve(BoundCurve);
		}
		else
		{
			InstanceBlendData.AlphaBlend.SetBlendOption(LayerProperties.BlendOption.GetValue<EAlphaBlendOption>(OwningAssetInstance));
		}

		if (InstanceBlendData.bLayerEnabled)
		{
			InstanceBlendData.AlphaBlend.SetBlendTime(InstanceBlendData.LayerBlendInTime); 
			InstanceBlendData.AlphaBlend.SetValueRange(0.0f, InstanceBlendData.TargetLayerWeight);
		}
		else
		{
			InstanceBlendData.AlphaBlend.SetBlendTime(InstanceBlendData.LayerBlendOutTime); 
			InstanceBlendData.AlphaBlend.SetValueRange(InstanceBlendData.TargetLayerWeight, 0.0f);
		}
		
		InstanceBlendData.AlphaBlend.SetAlpha(1.0f);
		
		if (SharedData->bCreateCacheInput)
		{
			FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
			if (!InstanceData->CacheOnlyInput.IsValid())
			{
				InstanceData->CacheOnlyInput = Context.AllocateNodeInstance(Binding, SharedData->CacheOnlyInput);
			}
		}
	}
	
	void FLayerDataProviderTrait::PostUpdate(FUpdateTraversalContext& Context, const TTraitBinding<IUpdate>& Binding, const FTraitUpdateState& TraitState) const
	{
		const FSharedData* SharedData = Binding.GetSharedData<FSharedData>();
		FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
		
		Layering::FUAFLayeringUtils::UpdateLayerBlendData(InstanceData->InstanceBlendData, SharedData->LayerProperties, InstanceData->OwningAssetInstance);
		Layering::FUAFLayeringUtils::UpdateLayerBlend(InstanceData->InstanceBlendData, TraitState.GetDeltaTime());

#if UAF_TRACE_ENABLED
		// Traces layer information to display in the rewind debugger 
		TraceLayer(Context, Binding);
#endif
		
		IUpdate::PostUpdate(Context, Binding, TraitState);
	}
	
	
	float FLayerDataProviderTrait::GetBlendWeight(const FExecutionContext& Context, const TTraitBinding<IContinuousBlend>& Binding, int32 ChildIndex) const
	{		
		const FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
		if (ChildIndex == 0)
		{
			return 1.0f - InstanceData->InstanceBlendData.EffectiveLayerWeight;
		}
		
		if (ChildIndex == 1)
		{
			return InstanceData->InstanceBlendData.EffectiveLayerWeight;
		}
		
		UAF_TRAIT_LOG(Warning, TEXT("Requested blend weight for invalid child index %d."), ChildIndex);
		return -1.0f; // Invalid Child Index 
	}

	const UUAFSkeletonBlendMask* FLayerDataProviderTrait::GetBlendMask(const FExecutionContext& Context, const TTraitBinding<IContinuousBlend>& Binding, int32 ChildIndex) const
	{
		const FSharedData* SharedData = Binding.GetSharedData<FSharedData>();
		const FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
		
		return SharedData->LayerProperties.BlendMask.GetValue<UUAFSkeletonBlendMask>(InstanceData->OwningAssetInstance);
	}
	
	uint32 FLayerDataProviderTrait::GetNumChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding) const
	{
		const FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
		return InstanceData->CacheOnlyInput.IsValid() ? 1 : 0;
	}
	
	void FLayerDataProviderTrait::GetChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding, FChildrenArray& Children) const
	{
		// Only do this if cache only mode 
		const FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
		if (InstanceData->CacheOnlyInput.IsValid())
		{
			Children.Add(InstanceData->CacheOnlyInput);
		}
	}
	
#if UAF_TRACE_ENABLED
	void FLayerDataProviderTrait::TraceLayer(FExecutionContext& Context, const TTraitBinding<IUpdate>& Binding) const
	{

		const FSharedData* SharedData = Binding.GetSharedData<FSharedData>();
		const FInstanceData* InstanceData = Binding.GetInstanceData<FInstanceData>();
		
		FAnimNextGraphInstance* OwningAssetInstance = &Binding.GetTraitPtr().GetNodeInstance()->GetOwner();
		Layering::FLayerStateEntry NewLayerStateEntry;
		NewLayerStateEntry.EffectiveWeight = InstanceData->InstanceBlendData.EffectiveLayerWeight;
		NewLayerStateEntry.DesiredWeight = InstanceData->InstanceBlendData.TargetLayerWeight;
		NewLayerStateEntry.LayerName = SharedData->LayerName;
		NewLayerStateEntry.BlendInTime = InstanceData->InstanceBlendData.LayerBlendInTime;
		NewLayerStateEntry.BlendOutTime = InstanceData->InstanceBlendData.LayerBlendOutTime;
		NewLayerStateEntry.LayerIndex = SharedData->LayerIndex;
		NewLayerStateEntry.bEnabled = InstanceData->InstanceBlendData.bLayerEnabled;
		NewLayerStateEntry.BlendAlpha = InstanceData->InstanceBlendData.AlphaBlend.GetAlpha();
		NewLayerStateEntry.BlendTimeRemaining = InstanceData->InstanceBlendData.AlphaBlend.GetBlendTimeRemaining();
		NewLayerStateEntry.BlendOption = static_cast<uint8>(InstanceData->InstanceBlendData.AlphaBlend.GetBlendOption());
		NewLayerStateEntry.LayerStackAssetPath = SharedData->LayerStackPath;
		
		if (const UCurveFloat* CustomCurve = InstanceData->InstanceBlendData.AlphaBlend.GetCustomCurve())
		{
			NewLayerStateEntry.CustomCurvePath = CustomCurve->GetPathName();
		}
		else
		{
			NewLayerStateEntry.CustomCurvePath = FString();
		}
		
		if (const UUAFBlendMask* BlendMask = SharedData->LayerProperties.BlendMask.GetValue<UUAFBlendMask>(OwningAssetInstance))
		{
			NewLayerStateEntry.BlendMaskPath = BlendMask->GetPathName();
		}
		else
		{
			NewLayerStateEntry.BlendMaskPath = FString();
		}

		TRACE_UAF_LAYER(OwningAssetInstance->GetUniqueId(), NewLayerStateEntry, Context.GetHostObject());
	}
#endif
}
