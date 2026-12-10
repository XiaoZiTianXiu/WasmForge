// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEArcSine.h"

#include "Materials/MaterialExpressionArcsine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEArcSine)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionArcsine"

UDMMaterialStageExpressionArcsine::UDMMaterialStageExpressionArcsine()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Arcsine", "Arcsine"),
		UMaterialExpressionArcsine::StaticClass()
	)
{
	SetupInputs(1);

	bSingleChannelOnly = true;

	InputConnectors[0].Name = LOCTEXT("O/H", "O/H");
	OutputConnectors[0].Name = LOCTEXT("Angle", "Angle");
}

#undef LOCTEXT_NAMESPACE
