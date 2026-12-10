// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBColor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBColor)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendColor"

UDMMaterialStageBlendColor::UDMMaterialStageBlendColor()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendColor", "Color"),
		LOCTEXT("BlendColorDescription", "Color combines the blend layer's hue and saturation with the base layer's luminosity."),
		"DM_Blend_Color", 
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Color.MF_DM_Blend_Color'")
	)
{
}

#undef LOCTEXT_NAMESPACE
