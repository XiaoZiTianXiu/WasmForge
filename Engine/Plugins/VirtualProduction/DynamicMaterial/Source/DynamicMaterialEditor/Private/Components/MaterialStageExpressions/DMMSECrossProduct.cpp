// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSECrossProduct.h"
#include "Materials/MaterialExpressionCrossProduct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSECrossProduct)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionCrossProduct"

UDMMaterialStageExpressionCrossProduct::UDMMaterialStageExpressionCrossProduct()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("CrossProduct", "Cross Product"),
		UMaterialExpressionCrossProduct::StaticClass()
	)
{
	SetupInputs(2);

	bAllowSingleFloatMatch = false;
}

#undef LOCTEXT_NAMESPACE
