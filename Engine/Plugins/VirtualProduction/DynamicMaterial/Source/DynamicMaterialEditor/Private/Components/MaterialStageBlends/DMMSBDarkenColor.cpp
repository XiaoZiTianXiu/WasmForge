// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBDarkenColor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBDarkenColor)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendDarkenColor"

UDMMaterialStageBlendDarkenColor::UDMMaterialStageBlendDarkenColor()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendDarkenColor", "DarkenColor"),
		LOCTEXT("BlendDarkenColorDescription", "Darken Color chooses the lowest value in each color channel between the base and blend layer."),
		"DM_Blend_DarkenColor",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_DarkenColor.MF_DM_Blend_DarkenColor'")
	)
{
}

#undef LOCTEXT_NAMESPACE
