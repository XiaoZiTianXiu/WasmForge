// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEParticlePositionWS.h"
#include "Materials/MaterialExpressionParticlePositionWS.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEParticlePositionWS)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionParticlePositionWS"

UDMMaterialStageExpressionParticlePositionWS::UDMMaterialStageExpressionParticlePositionWS()
	: UDMMaterialStageExpression(
		LOCTEXT("ParticlePositionWS", "Particle Position (WS)"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionParticlePositionWS"))
	)
{
	Menus.Add(EDMExpressionMenu::Particle);
	Menus.Add(EDMExpressionMenu::WorldSpace);

	OutputConnectors.Add({0, LOCTEXT("Position", "Position"), EDMValueType::VT_Float3_XYZ});
}

#undef LOCTEXT_NAMESPACE
