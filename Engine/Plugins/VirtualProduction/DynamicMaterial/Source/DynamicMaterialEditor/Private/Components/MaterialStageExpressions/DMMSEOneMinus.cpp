// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEOneMinus.h"
#include "Materials/MaterialExpressionOneMinus.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEOneMinus)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionOneMinus"

UDMMaterialStageExpressionOneMinus::UDMMaterialStageExpressionOneMinus()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("OneMinus", "One Minus"),
		UMaterialExpressionOneMinus::StaticClass()
	)
{
	SetupInputs(1);
}

#undef LOCTEXT_NAMESPACE
