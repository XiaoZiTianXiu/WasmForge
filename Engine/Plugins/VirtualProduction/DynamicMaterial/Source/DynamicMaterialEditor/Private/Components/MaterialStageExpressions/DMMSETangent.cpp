// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSETangent.h"
#include "Materials/MaterialExpressionTangent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSETangent)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionTangent"

UDMMaterialStageExpressionTangent::UDMMaterialStageExpressionTangent()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Tangent", "Tangent"),
		UMaterialExpressionTangent::StaticClass()
	)
{
	SetupInputs(1);

	bSingleChannelOnly = true;

	InputConnectors[0].Name = LOCTEXT("Angle", "Angle");
	OutputConnectors[0].Name = LOCTEXT("A/O", "A/O");
}

#undef LOCTEXT_NAMESPACE
