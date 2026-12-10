// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEAdd.h"
#include "Materials/MaterialExpressionAdd.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEAdd)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionAdd"

UDMMaterialStageExpressionAdd::UDMMaterialStageExpressionAdd()
	: UDMMaterialStageExpressionMathBase(
		LOCTEXT("Add", "Add"),
		UMaterialExpressionAdd::StaticClass()
	)
{
	SetupInputs(2);
}

#undef LOCTEXT_NAMESPACE
