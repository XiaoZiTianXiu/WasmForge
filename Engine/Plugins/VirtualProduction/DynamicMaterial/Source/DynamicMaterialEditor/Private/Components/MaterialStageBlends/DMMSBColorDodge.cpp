// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBColorDodge.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBColorDodge)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendColorDodge"

UDMMaterialStageBlendColorDodge::UDMMaterialStageBlendColorDodge()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendColorDodge", "ColorDodge"),
		LOCTEXT("BlendColorDodgeDescription", "Color Dodge is similar to Screen, but decreases contrast between the base and blend layer, resulting in saturated mid-tones and blown highlights."),
		"DM_Blend_ColorDodge",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_ColorDodge.MF_DM_Blend_ColorDodge'")
	)
{
}

#undef LOCTEXT_NAMESPACE
