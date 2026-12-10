// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBLinearDodge.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBLinearDodge)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendLinearDodge"

UDMMaterialStageBlendLinearDodge::UDMMaterialStageBlendLinearDodge()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendLinearDodge", "LinearDodge"),
		LOCTEXT("BlendLinearDodgeDescription", "Linear Dodge increases the brightness of the base layer based on the blend layer on a per channel basis."),
		"DM_Blend_LinearDodge",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_LinearDodge.MF_DM_Blend_LinearDodge'")
	)
{
}

#undef LOCTEXT_NAMESPACE
