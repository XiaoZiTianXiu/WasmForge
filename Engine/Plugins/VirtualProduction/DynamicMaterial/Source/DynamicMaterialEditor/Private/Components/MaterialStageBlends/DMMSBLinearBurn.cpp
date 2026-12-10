// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBLinearBurn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBLinearBurn)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendLinearBurn"

UDMMaterialStageBlendLinearBurn::UDMMaterialStageBlendLinearBurn()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendLinearBurn", "LinearBurn"),
		LOCTEXT("BlendLinearBurnDescription", "Linear Burn decreases the brightness of the base layer based on the value of the blend layer."),
		"DM_Blend_LinearBurn",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_LinearBurn.MF_DM_Blend_LinearBurn'")
	)
{
}

#undef LOCTEXT_NAMESPACE
