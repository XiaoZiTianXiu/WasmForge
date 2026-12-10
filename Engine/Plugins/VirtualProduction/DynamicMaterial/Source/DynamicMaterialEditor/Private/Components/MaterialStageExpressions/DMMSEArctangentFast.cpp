// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEArctangentFast.h"
#include "Materials/MaterialExpressionArctangentFast.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEArctangentFast)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionArctangentFast"

UDMMaterialStageExpressionArctangentFast::UDMMaterialStageExpressionArctangentFast()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("ArctangentFast", "Arctangent (Fast)"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionArctangentFast"))
	)
{
	SetupInputs(1);

	bSingleChannelOnly = true;

	InputConnectors[0].Name = LOCTEXT("O/A", "O/A");
	OutputConnectors[0].Name = LOCTEXT("Angle", "Angle");
}

#undef LOCTEXT_NAMESPACE
