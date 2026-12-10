// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSELightmapUVs.h"
#include "Materials/MaterialExpressionLightmapUVs.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSELightmapUVs)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionLightmapUVs"

UDMMaterialStageExpressionLightmapUVs::UDMMaterialStageExpressionLightmapUVs()
	: UDMMaterialStageExpression(
		LOCTEXT("LightmapUVs", "Lightmap UVs"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionLightmapUVs"))
	)
{
	Menus.Add(EDMExpressionMenu::Texture);

	OutputConnectors.Add({0, LOCTEXT("UV", "UV"), EDMValueType::VT_Float2});
}

#undef LOCTEXT_NAMESPACE
