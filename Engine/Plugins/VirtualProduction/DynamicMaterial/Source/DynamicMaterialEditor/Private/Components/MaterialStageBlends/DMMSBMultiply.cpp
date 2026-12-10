// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBMultiply.h"

#include "Materials/MaterialExpressionMultiply.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBMultiply)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendMultiply"

UDMMaterialStageBlendMultiply::UDMMaterialStageBlendMultiply()
	: UDMMaterialStageBlendFunction(
		LOCTEXT("BlendMultiply", "Multiply"),
		LOCTEXT("BlendMultiplyDescription", "Multiply multiplies the luminosity of the base and blend layers."),
		"DM_Blend_Multiply",
		TEXT("/Script/Engine.MaterialFunction'/DynamicMaterial/MaterialFunctions/Blends/MF_DM_Blend_Multiply.MF_DM_Blend_Multiply'")
	)
{
}

void UDMMaterialStageBlendMultiply::BlendOpacityLayer(const TSharedRef<FDMMaterialBuildState>& InBuildState,
	UMaterialExpression* InBaseLayerOpacityExpression, int32 InBaseOutputIndex, int32 InBaseOutputChannel,
	UMaterialExpression* InMyLayerOpacityExpression, int32 InMyOutputIndex, int32 InMyOutputChannel,
	TArray<UMaterialExpression*>& OutAddedExpressions, int32& OutOutputIndex, int32& OutOutputChannel) const
{
	CreateBlendOpacityLayer<UMaterialExpressionMultiply>(InBuildState, InBaseLayerOpacityExpression, InBaseOutputIndex, InBaseOutputChannel,
		InMyLayerOpacityExpression, InMyOutputIndex, InMyOutputChannel, OutAddedExpressions, OutOutputIndex, OutOutputChannel);
}

#undef LOCTEXT_NAMESPACE
