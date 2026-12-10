// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageBlends/DMMSBContrastBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSBContrastBase)

#define LOCTEXT_NAMESPACE "DMMaterialStageBlendContrastBase"

UDMMaterialStageBlendContrastBase::UDMMaterialStageBlendContrastBase()
	: UDMMaterialStageBlendContrastBase(LOCTEXT("BlendContrastBase", "Contrast Base"), FText::GetEmpty())
{
}

UDMMaterialStageBlendContrastBase::UDMMaterialStageBlendContrastBase(const FText& InName, const FText& InDescription)
	: UDMMaterialStageBlend(InName, InDescription)
{
}

#undef LOCTEXT_NAMESPACE
