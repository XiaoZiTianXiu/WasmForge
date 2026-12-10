// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBDarken.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBDarken)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendDarken"

UDMMaterialStageBlendDarken::UDMMaterialStageBlendDarken()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendDarken", "Darken"),
		LOCTEXT("BlendDarkenDescription", "Darken chooses the color with the lowest luminance between the base and blend layer."),
		"DM_Blend_Darken",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Darken.MF_DM_Blend_Darken'")
	)
{
}

#undef LOCTEXT_NAMESPACE
