// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBExclusion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBExclusion)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendExclusion"

UDMMaterialStageBlendExclusion::UDMMaterialStageBlendExclusion()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendExclusion", "Exclusion"),
		LOCTEXT("BlendExclusionDescription", "Exclusion inverts the base layer colors based on the strength of the blend layer."),
		"DM_Blend_Exclusion",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Exclusion.MF_DM_Blend_Exclusion'")
	)
{
}

#undef LOCTEXT_NAMESPACE
