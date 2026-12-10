// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSESceneDepth.h"
#include "Materials/MaterialExpressionSceneDepth.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSESceneDepth)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionSceneDepth"

UDMMaterialStageExpressionSceneDepth::UDMMaterialStageExpressionSceneDepth()
	: UDMMaterialStageExpression(
		LOCTEXT("SceneDepth", "Scene Depth"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionSceneDepth"))
	)
{
	InputConnectors.Add({0, LOCTEXT("UV", "UV"), EDMValueType::VT_Float2});

	Menus.Add(EDMExpressionMenu::Geometry);
	Menus.Add(EDMExpressionMenu::Other);

	OutputConnectors.Add({0, LOCTEXT("Depth", "Depth"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
