// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEArcCosine.h"

#include "Materials/MaterialExpressionArccosine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEArcCosine)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionArccosine"

UDMMaterialStageExpressionArccosine::UDMMaterialStageExpressionArccosine()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Arccosine", "Arccosine"),
		UMaterialExpressionArccosine::StaticClass()
	)
{
	SetupInputs(1);

	bSingleChannelOnly = true;

	InputConnectors[0].Name = LOCTEXT("A/H", "A/H");
	OutputConnectors[0].Name = LOCTEXT("Angle", "Angle");
}

#undef LOCTEXT_NAMESPACE
