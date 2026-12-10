// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBLighten.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBLighten)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendLighten"

UDMMaterialStageBlendLighten::UDMMaterialStageBlendLighten()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendLighten", "Lighten"),
		LOCTEXT("BlendLightenDescription", "Lighten chooses the color with the highest luminance between the base and blend layer."),
		"DM_Blend_Lighten",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Lighten.MF_DM_Blend_Lighten'")
	)
{
}

#undef LOCTEXT_NAMESPACE
