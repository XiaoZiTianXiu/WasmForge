// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEArcCosineFast.h"

#include "Materials/MaterialExpressionArccosineFast.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEArcCosineFast)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionArccosineFast"

UDMMaterialStageExpressionArccosineFast::UDMMaterialStageExpressionArccosineFast()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("ArccosineFast", "Arccosine (Fast)"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionArccosineFast"))
	)
{
	SetupInputs(1);

	bSingleChannelOnly = true;

	InputConnectors[0].Name = LOCTEXT("A/H", "A/H");
	OutputConnectors[0].Name = LOCTEXT("Angle", "Angle");
}

#undef LOCTEXT_NAMESPACE
