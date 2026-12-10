// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBScreen.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBScreen)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendScreen"

UDMMaterialStageBlendScreen::UDMMaterialStageBlendScreen()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendScreen", "Screen"),
		LOCTEXT("BlendScreenDescription", "Screen increases the brightness of the base layer based on the blend layer."),
		"DM_Blend_Screen",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Screen.MF_DM_Blend_Screen'")
	)
{
}

#undef LOCTEXT_NAMESPACE
