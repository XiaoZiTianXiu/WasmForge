// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSETime.h"
#include "Materials/MaterialExpressionTime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSETime)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionTime"

UDMMaterialStageExpressionTime::UDMMaterialStageExpressionTime()
	: UDMMaterialStageExpression(
		LOCTEXT("Time", "Time"),
		UMaterialExpressionTime::StaticClass()
	)
{
	Menus.Add(EDMExpressionMenu::Time);

	OutputConnectors.Add({0, LOCTEXT("Time", "Time"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
