// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEPixelDepth.h"
#include "Materials/MaterialExpressionPixelDepth.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEPixelDepth)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionPixelDepth"

UDMMaterialStageExpressionPixelDepth::UDMMaterialStageExpressionPixelDepth()
	: UDMMaterialStageExpression(
		LOCTEXT("PixelDepth", "PixelDepth"),
		UMaterialExpressionPixelDepth::StaticClass()
	)
{
	Menus.Add(EDMExpressionMenu::Other);

	OutputConnectors.Add({0, LOCTEXT("Depth", "Depth"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
