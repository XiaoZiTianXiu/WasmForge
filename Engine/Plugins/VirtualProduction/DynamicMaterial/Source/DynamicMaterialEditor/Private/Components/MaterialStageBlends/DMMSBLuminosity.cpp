// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBLuminosity.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBLuminosity)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendLuminosity"

UDMMaterialStageBlendLuminosity::UDMMaterialStageBlendLuminosity()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendLuminosity", "Luminosity"),
		LOCTEXT("BlendLuminosityDescription", "Luminosity combines the blend layer's luminosity with the base layer's hue and saturation."),
		"DM_Blend_Luminosity", 
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Luminosity.MF_DM_Blend_Luminosity'")
	)
{
}

#undef LOCTEXT_NAMESPACE
