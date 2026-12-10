// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSELogarithm10.h"
#include "Materials/MaterialExpressionLogarithm10.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSELogarithm10)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionLogarithm10"

UDMMaterialStageExpressionLogarithm10::UDMMaterialStageExpressionLogarithm10()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Logarithm10", "Log (Base 10)"),
		UMaterialExpressionLogarithm10::StaticClass()
	)
{
	SetupInputs(1);
}

#undef LOCTEXT_NAMESPACE
