// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSECosine.h"
#include "Materials/MaterialExpressionCosine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSECosine)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionCosine"

UDMMaterialStageExpressionCosine::UDMMaterialStageExpressionCosine()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Cosine", "Cosine"),
		UMaterialExpressionCosine::StaticClass()
	)
{
	SetupInputs(1);

	InputConnectors[0].Name = LOCTEXT("Angle", "Angle");
	OutputConnectors[0].Name = LOCTEXT("A/H", "A/H");
}

#undef LOCTEXT_NAMESPACE
