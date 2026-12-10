// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBLinearLight.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBLinearLight)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendLinearLight"

UDMMaterialStageBlendLinearLight::UDMMaterialStageBlendLinearLight()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendLinearLight", "LinearLight"),
		LOCTEXT("BlendLinearLightDescription", "Linear Light applies Linear Burn below 50% gray and Linear Dodge above 50% gray."),
		"DM_Blend_LinearLight",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_LinearLight.MF_DM_Blend_LinearLight'")
	)
{
}

#undef LOCTEXT_NAMESPACE
