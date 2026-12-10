// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringUtils.h"

namespace UE::UAF::Layering
{
	void FUAFLayeringUtils::UpdateLayerBlendData(FUAFLayerBlendData& InstanceData, const FUAFLayerProperties& LayerProperties, FUAFAssetInstance* AssetInstance)
	{
		// Update Blend Curve and Blend Option
		UCurveFloat* DesiredBlendCurve = LayerProperties.BlendCurve.GetValue<UCurveFloat>(AssetInstance);
		const UCurveFloat* ActiveBlendCurve = InstanceData.AlphaBlend.GetCustomCurve();
		if (ActiveBlendCurve != DesiredBlendCurve)
		{
			InstanceData.AlphaBlend.SetCustomCurve(DesiredBlendCurve);
		}
		
		if (DesiredBlendCurve)
		{
			InstanceData.AlphaBlend.SetBlendOption(EAlphaBlendOption::Custom);
		}
		else
		{
			const EAlphaBlendOption DesiredBlendOption = LayerProperties.BlendOption.GetValue<EAlphaBlendOption>(AssetInstance);
			InstanceData.AlphaBlend.SetBlendOption(DesiredBlendOption);
		}
		
		// Update Layer Blend In Time 
		const float DesiredBlendInTime = LayerProperties.BlendInTime.GetValue(AssetInstance);
		if (DesiredBlendInTime != InstanceData.LayerBlendInTime)
		{
			InstanceData.LayerBlendInTime = DesiredBlendInTime;
			
			// If we are currently blending in, we also have to update the blend time on the alpha blend.
			// A blend the content timed keeps its time.
			if (!InstanceData.bIsBlendTimedByContent && !InstanceData.AlphaBlend.IsComplete() && InstanceData.AlphaBlend.GetDesiredValue() > 0.0f)
			{
				InstanceData.AlphaBlend.SetBlendTime(InstanceData.LayerBlendInTime);
			}
		}

		// Update Layer Blend Out Time
		const float DesiredBlendOutTime = LayerProperties.BlendOutTime.GetValue(AssetInstance);
		if (DesiredBlendOutTime != InstanceData.LayerBlendOutTime)
		{
			InstanceData.LayerBlendOutTime = DesiredBlendOutTime;
			// If we are currently blending out, we also have to update the blend time on the alpha blend.
			// A blend the content timed keeps its time.
			if (!InstanceData.bIsBlendTimedByContent && !InstanceData.AlphaBlend.IsComplete() && InstanceData.AlphaBlend.GetDesiredValue() <= 0.0f)
			{
				InstanceData.AlphaBlend.SetBlendTime(InstanceData.LayerBlendOutTime);
			}
		}
		
		// Update the layer weight
		const float DesiredLayerWeight = LayerProperties.DesiredLayerWeight.GetValue(AssetInstance);
		if (DesiredLayerWeight != InstanceData.TargetLayerWeight)
		{
			InstanceData.TargetLayerWeight = DesiredLayerWeight;
			
			// Update the layer weight blend to take into account the changed layer weight 
			if (InstanceData.AlphaBlend.IsComplete())
			{
				// If we are fully blended in with no active blend, set the weight directly.
				// A disabled or suspended layer stays at zero, its next blend in picks up the new weight.
				if (InstanceData.bLayerEnabled)
				{
					InstanceData.AlphaBlend.SetDesiredValue(InstanceData.TargetLayerWeight);
					InstanceData.AlphaBlend.SetAlpha(1.0f);
				}
			}
			else
			{
				// If we are currently blending in, we have to adjust the value range 
				if (InstanceData.AlphaBlend.GetDesiredValue() > 0.0f)
				{
					InstanceData.AlphaBlend.SetValueRange(0.0f, InstanceData.TargetLayerWeight);
				}
				else
				{
					InstanceData.AlphaBlend.SetValueRange(InstanceData.TargetLayerWeight, 0.0f);
				}
			}
		}
		
		// Handle layers being enabled/disabled
		const bool bIsEnabledByBinding = LayerProperties.LayerEnabled.GetValue(AssetInstance);
		const bool bWasEnabledByBinding = InstanceData.bLayerEnabled || InstanceData.bLayerSuspended;

		// Content can only suspend a layer that its binding enables
		InstanceData.bLayerSuspended = bIsEnabledByBinding && InstanceData.bContentRequestsSuspension;

		const bool bDesiredLayerActivation = bIsEnabledByBinding && !InstanceData.bLayerSuspended;
		if (bDesiredLayerActivation != InstanceData.bLayerEnabled)
		{
			InstanceData.bLayerEnabled = bDesiredLayerActivation;

			// If the layer is now enabled, we are blending in.
			float BlendTime = bDesiredLayerActivation ? InstanceData.LayerBlendInTime : InstanceData.LayerBlendOutTime;

			// The binding stayed on, so the content caused this change and may time it. The first update snaps to
			// the state the content reports instead of blending to it.
			const bool bIsChangedByContent = bWasEnabledByBinding && bIsEnabledByBinding;
			if (bIsChangedByContent)
			{
				BlendTime = InstanceData.bHasUpdated ? InstanceData.ContentBlendTime.Get(BlendTime) : 0.0f;
			}
			InstanceData.bIsBlendTimedByContent = bIsChangedByContent && (!InstanceData.bHasUpdated || InstanceData.ContentBlendTime.IsSet());

			InstanceData.AlphaBlend.SetBlendTime(BlendTime);
			InstanceData.AlphaBlend.SetValueRange(InstanceData.EffectiveLayerWeight, bDesiredLayerActivation ? InstanceData.TargetLayerWeight : 0.0f);
		}
	}

	void FUAFLayeringUtils::UpdateLayerBlend(FUAFLayerBlendData& InstanceData, float DeltaTime)
	{
		// Update the alpha blend based on the passed delta time 
		InstanceData.AlphaBlend.Update(DeltaTime);
		
		// Update the effective layer weight to use based on the updated alpha blend 
		InstanceData.EffectiveLayerWeight = InstanceData.AlphaBlend.GetBlendedValue();
	}

	
}
