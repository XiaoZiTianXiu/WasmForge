// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBVividLight.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBVividLight)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendVividLight"

UDMMaterialStageBlendVividLight::UDMMaterialStageBlendVividLight()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendVividLight", "VividLight"),
		LOCTEXT("BlendVividLightDescription", "Vivid Light darkens colors below 50% gray and lightens colors above 50% gray."),
		"DM_Blend_VividLight",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_VividLight.MF_DM_Blend_VividLight'")
	)
{
}

#undef LOCTEXT_NAMESPACE
