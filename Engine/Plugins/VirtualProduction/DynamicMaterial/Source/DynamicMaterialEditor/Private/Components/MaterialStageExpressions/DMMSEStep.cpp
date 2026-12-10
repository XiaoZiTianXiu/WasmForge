// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEStep.h"
#include "Materials/MaterialExpressionStep.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEStep)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionStep"

UDMMaterialStageExpressionStep::UDMMaterialStageExpressionStep()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Step", "Step"),
		UMaterialExpressionStep::StaticClass()
	)
{
	SetupInputs(2);

	bAllowSingleFloatMatch = false;

	InputConnectors[0].Name = LOCTEXT("Y", "Y");
	InputConnectors[1].Name = LOCTEXT("X", "X");
}

#undef LOCTEXT_NAMESPACE
