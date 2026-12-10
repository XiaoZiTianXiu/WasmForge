// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSETruncate.h"
#include "Materials/MaterialExpressionTruncate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSETruncate)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionTruncate"

UDMMaterialStageExpressionTruncate::UDMMaterialStageExpressionTruncate()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Truncate", "Truncate"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionTruncate"))
	)
{
	SetupInputs(1);
}

#undef LOCTEXT_NAMESPACE
