// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSECeil.h"
#include "Materials/MaterialExpressionCeil.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSECeil)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionCeil"

UDMMaterialStageExpressionCeil::UDMMaterialStageExpressionCeil()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Ceil", "Ceil"),
		UMaterialExpressionCeil::StaticClass()
	)
{
	SetupInputs(1);
}

#undef LOCTEXT_NAMESPACE
