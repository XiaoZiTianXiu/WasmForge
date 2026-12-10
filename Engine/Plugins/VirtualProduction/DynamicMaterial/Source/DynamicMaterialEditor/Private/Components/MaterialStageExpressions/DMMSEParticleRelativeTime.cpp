// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEParticleRelativeTime.h"
#include "Materials/MaterialExpressionParticleRelativeTime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEParticleRelativeTime)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionParticleRelativeTime"

UDMMaterialStageExpressionParticleRelativeTime::UDMMaterialStageExpressionParticleRelativeTime()
	: UDMMaterialStageExpression(
		LOCTEXT("ParticleRelativeTime", "Particle Relative Time"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionParticleRelativeTime"))
	)
{
	Menus.Add(EDMExpressionMenu::Particle);
	Menus.Add(EDMExpressionMenu::Time);

	OutputConnectors.Add({0, LOCTEXT("RelativeTime", "Relative Time"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
