// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEDotProduct.h"
#include "Materials/MaterialExpressionDotProduct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEDotProduct)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionDotProduct"

UDMMaterialStageExpressionDotProduct::UDMMaterialStageExpressionDotProduct()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("DotProduct", "Dot Product"),
		UMaterialExpressionDotProduct::StaticClass()
	)
{
	SetupInputs(2);
}

#undef LOCTEXT_NAMESPACE
