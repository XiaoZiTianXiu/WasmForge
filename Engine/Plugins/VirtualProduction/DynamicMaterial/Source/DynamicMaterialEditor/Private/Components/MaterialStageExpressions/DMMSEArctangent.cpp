// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEArctangent.h"
#include "Materials/MaterialExpressionArctangent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEArctangent)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionArctangent"

UDMMaterialStageExpressionArctangent::UDMMaterialStageExpressionArctangent()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Arctangent", "Arctangent"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionArctangent"))
	)
{
	SetupInputs(1);

	bSingleChannelOnly = true;

	InputConnectors[0].Name = LOCTEXT("O/A", "O/A");
	OutputConnectors[0].Name = LOCTEXT("Angle", "Angle");
}

#undef LOCTEXT_NAMESPACE
