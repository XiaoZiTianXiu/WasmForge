// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEParticleRadius.h"
#include "Materials/MaterialExpressionParticleRadius.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEParticleRadius)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionParticleRadius"

UDMMaterialStageExpressionParticleRadius::UDMMaterialStageExpressionParticleRadius()
	: UDMMaterialStageExpression(
		LOCTEXT("ParticleRadius", "Particle Radius"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionParticleRadius"))
	)
{
	Menus.Add(EDMExpressionMenu::Geometry);
	Menus.Add(EDMExpressionMenu::Particle);

	OutputConnectors.Add({0, LOCTEXT("Radius", "Radius"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
