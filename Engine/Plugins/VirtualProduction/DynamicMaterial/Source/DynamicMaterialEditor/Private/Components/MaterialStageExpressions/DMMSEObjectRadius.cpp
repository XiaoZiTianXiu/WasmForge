// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEObjectRadius.h"
#include "Materials/MaterialExpressionObjectRadius.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEObjectRadius)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionObjectRadius"

UDMMaterialStageExpressionObjectRadius::UDMMaterialStageExpressionObjectRadius()
	: UDMMaterialStageExpression(
		LOCTEXT("ObjectRadius", "Object Radius"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionObjectRadius"))
	)
{
	Menus.Add(EDMExpressionMenu::Object);

	OutputConnectors.Add({0, LOCTEXT("Radius", "Radius"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
