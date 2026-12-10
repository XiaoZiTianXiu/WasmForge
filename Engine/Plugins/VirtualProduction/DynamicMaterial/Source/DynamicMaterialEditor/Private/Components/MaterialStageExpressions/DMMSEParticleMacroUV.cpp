// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEParticleMacroUV.h"
#include "Materials/MaterialExpressionParticleMacroUV.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEParticleMacroUV)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionParticleMacroUV"

UDMMaterialStageExpressionParticleMacroUV::UDMMaterialStageExpressionParticleMacroUV()
	: UDMMaterialStageExpression(
		LOCTEXT("ParticleMacroUV", "Particle Macro UV"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionParticleMacroUV"))
	)
{
	Menus.Add(EDMExpressionMenu::Particle);
	Menus.Add(EDMExpressionMenu::Texture);

	OutputConnectors.Add({0, LOCTEXT("Macro UV", "Macro UV"), EDMValueType::VT_Float2});
}

#undef LOCTEXT_NAMESPACE
