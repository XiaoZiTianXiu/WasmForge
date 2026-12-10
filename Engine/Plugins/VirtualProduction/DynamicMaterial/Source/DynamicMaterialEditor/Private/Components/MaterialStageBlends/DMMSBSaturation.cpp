// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBSaturation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBSaturation)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendSaturation"

UDMMaterialStageBlendSaturation::UDMMaterialStageBlendSaturation()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendSaturation", "Saturation"),
		LOCTEXT("BlendSaturationDescription", "Saturation combines the blend layer's saturation with the base layer's luminosity and hue."),
		"DM_Blend_Saturation", 
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Saturation.MF_DM_Blend_Saturation'")
	)
{
}

#undef LOCTEXT_NAMESPACE
