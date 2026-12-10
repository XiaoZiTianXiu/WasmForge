// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSERound.h"
#include "Materials/MaterialExpressionRound.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSERound)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionRound"

UDMMaterialStageExpressionRound::UDMMaterialStageExpressionRound()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Round", "Round"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionRound"))
	)
{
	SetupInputs(1);

	OutputConnectors[0].Name = LOCTEXT("Whole Number", "Whole Number");
}

#undef LOCTEXT_NAMESPACE
