// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEObjectOrientation.h"
#include "Materials/MaterialExpressionObjectOrientation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEObjectOrientation)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionObjectOrientation"

UDMMaterialStageExpressionObjectOrientation::UDMMaterialStageExpressionObjectOrientation()
	: UDMMaterialStageExpression(
		LOCTEXT("ObjectOrientation", "Object Orientation"),
		UMaterialExpressionObjectOrientation::StaticClass()
	)
{
	Menus.Add(EDMExpressionMenu::Object);

	OutputConnectors.Add({0, LOCTEXT("Orientation", "Orientation"), EDMValueType::VT_Float3_RPY});
}

#undef LOCTEXT_NAMESPACE
