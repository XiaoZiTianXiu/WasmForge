// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBDifference.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBDifference)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendDifference"

UDMMaterialStageBlendDifference::UDMMaterialStageBlendDifference()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendDifference", "Difference"),
		LOCTEXT("BlendDifferenceDescription", "Difference outputs the difference in color between the base and blend layers."),
		"DM_Blend_Difference",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Difference.MF_DM_Blend_Difference'")
	)
{
}

#undef LOCTEXT_NAMESPACE
