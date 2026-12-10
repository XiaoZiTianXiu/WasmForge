// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEParticleSpeed.h"
#include "Materials/MaterialExpressionParticleSpeed.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEParticleSpeed)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionParticleSpeed"

UDMMaterialStageExpressionParticleSpeed::UDMMaterialStageExpressionParticleSpeed()
	: UDMMaterialStageExpression(
		LOCTEXT("ParticleSpeed", "Particle Speed"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionParticleSpeed"))
	)
{
	Menus.Add(EDMExpressionMenu::Particle);
	Menus.Add(EDMExpressionMenu::Object);

	OutputConnectors.Add({0, LOCTEXT("Speed", "Speed"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
