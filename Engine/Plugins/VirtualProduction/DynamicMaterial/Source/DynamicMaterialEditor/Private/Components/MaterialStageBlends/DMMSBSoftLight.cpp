// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBSoftLight.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBSoftLight)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendSoftLight"

UDMMaterialStageBlendSoftLight::UDMMaterialStageBlendSoftLight()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendSoftLight", "SoftLight"),
		LOCTEXT("BlendSoftLightDescription", "Soft Light is similar to Overlay, but much more subtle."),
		"DM_Blend_SoftLight",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_SoftLight.MF_DM_Blend_SoftLight'")
	)
{
}

#undef LOCTEXT_NAMESPACE
