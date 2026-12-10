// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEActorPositionWS.h"
#include "Materials/MaterialExpressionActorPositionWS.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEActorPositionWS)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionActorPositionWS"

UDMMaterialStageExpressionActorPositionWS::UDMMaterialStageExpressionActorPositionWS()
	: UDMMaterialStageExpression(
		LOCTEXT("ActorPositionWS", "Actor Position (WS)"),
		UDMMaterialStageExpression::FindClass(TEXT("MaterialExpressionActorPositionWS"))
	)
{
	Menus.Add(EDMExpressionMenu::Object);
	Menus.Add(EDMExpressionMenu::WorldSpace);

	OutputConnectors.Add({0, LOCTEXT("Position", "Position"), EDMValueType::VT_Float3_XYZ});
}

#undef LOCTEXT_NAMESPACE
