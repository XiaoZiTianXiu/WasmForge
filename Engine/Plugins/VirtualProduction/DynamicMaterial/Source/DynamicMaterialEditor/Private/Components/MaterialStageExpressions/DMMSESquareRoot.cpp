// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSESquareRoot.h"
#include "Materials/MaterialExpressionSquareRoot.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSESquareRoot)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionSquareRoot"

UDMMaterialStageExpressionSquareRoot::UDMMaterialStageExpressionSquareRoot()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("SquareRoot", "Square Root"),
		UMaterialExpressionSquareRoot::StaticClass()
	)
{
	SetupInputs(1);
}

#undef LOCTEXT_NAMESPACE
