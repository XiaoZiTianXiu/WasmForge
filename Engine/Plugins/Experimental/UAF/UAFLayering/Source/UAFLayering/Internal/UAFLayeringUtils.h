// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFLayeringCommonTypes.h"

namespace UE::UAF::Layering
{
	struct FUAFLayeringUtils
	{
		// Evaluates all bindable layer properties against the asset instance and updates the blend state accordingly.
		// Handles blend curve/option changes, blend in/out time changes, target weight changes, and layer activation/deactivation.
		// InstanceData.bContentRequestsSuspension optionally suspends the layer on top of its LayerEnabled binding.
		static void UpdateLayerBlendData(FUAFLayerBlendData& InstanceData, const FUAFLayerProperties& LayerProperties, FUAFAssetInstance* AssetInstance);
		
		// Advances the alpha blend by delta time and caches the resulting effective layer weight.
		static void UpdateLayerBlend(FUAFLayerBlendData& InstanceData, float DeltaTime);
	};
}
