// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBHue.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBHue)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendHue"

UDMMaterialStageBlendHue::UDMMaterialStageBlendHue()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendHue", "Hue"),
		LOCTEXT("BlendHueDescription", "Hue combines the blend layer's hue with the base layer's luminosity and saturation."),
		"DM_Blend_Hue", 
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Hue.MF_DM_Blend_Hue'")
	)
{
}

#undef LOCTEXT_NAMESPACE
