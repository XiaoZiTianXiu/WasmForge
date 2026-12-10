// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBLightenColor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBLightenColor)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendLightenColor"

UDMMaterialStageBlendLightenColor::UDMMaterialStageBlendLightenColor()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendLightenColor", "LightenColor"),
		LOCTEXT("BlendLightenColorDescription", "Lighten Color chooses the highest value in each color channel between the base and blend layer."),
		"DM_Blend_LightenColor",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_LightenColor.MF_DM_Blend_LightenColor'")
	)
{
}

#undef LOCTEXT_NAMESPACE
