// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSESubtract.h"
#include "Materials/MaterialExpressionSubtract.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSESubtract)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionSubtract"

UDMMaterialStageExpressionSubtract::UDMMaterialStageExpressionSubtract()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Subtract", "Subtract"),
		UMaterialExpressionSubtract::StaticClass()
	)
{
	SetupInputs(2);
}

#undef LOCTEXT_NAMESPACE
