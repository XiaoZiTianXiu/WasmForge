// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBPinLight.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBPinLight)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendPinLight"

UDMMaterialStageBlendPinLight::UDMMaterialStageBlendPinLight()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendPinLight", "PinLight"),
		LOCTEXT("BlendPinLightDescription", "Pin Light uses both Darken and Lighten simultaneously."),
		"DM_Blend_PinLight",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_PinLight.MF_DM_Blend_PinLight'")
	)
{
}

#undef LOCTEXT_NAMESPACE
