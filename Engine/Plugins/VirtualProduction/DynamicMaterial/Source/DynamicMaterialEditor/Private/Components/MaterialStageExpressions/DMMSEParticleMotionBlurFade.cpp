// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEParticleMotionBlurFade.h"
#include "Materials/MaterialExpressionParticleMotionBlurFade.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEParticleMotionBlurFade)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionParticleMotionBlurFade"

UDMMaterialStageExpressionParticleMotionBlurFade::UDMMaterialStageExpressionParticleMotionBlurFade()
	: UDMMaterialStageExpression(
		LOCTEXT("ParticleMotionBlurFade", "Particle Motion Blur Fade"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionParticleMotionBlurFade"))
	)
{
	Menus.Add(EDMExpressionMenu::Particle);

	OutputConnectors.Add({0, LOCTEXT("Motion Blur Fade", "Motion Blur Fade"), EDMValueType::VT_Float1});
}

#undef LOCTEXT_NAMESPACE
