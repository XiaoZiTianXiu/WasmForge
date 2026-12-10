// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSELightVector.h"
#include "Materials/MaterialExpressionLightVector.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSELightVector)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionLightVector"

UDMMaterialStageExpressionLightVector::UDMMaterialStageExpressionLightVector()
	: UDMMaterialStageExpression(
		LOCTEXT("LightVector", "Light Vector"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionLightVector"))
	)
{
	Menus.Add(EDMExpressionMenu::WorldSpace);

	OutputConnectors.Add({0, LOCTEXT("Vector", "Vector"), EDMValueType::VT_Float3_XYZ});
}

#undef LOCTEXT_NAMESPACE
