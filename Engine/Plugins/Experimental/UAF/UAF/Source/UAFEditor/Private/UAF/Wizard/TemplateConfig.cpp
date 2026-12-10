// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TemplateConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TemplateConfig)

void UUAFTemplateConfig::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	UObject::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UUAFTemplateConfig, OutputPath))
	{
		OnOutputPathChanged.Broadcast();
	}
	else if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UUAFTemplateConfig, BlueprintToModify))
	{
		OnBlueprintToModifyChanged.Broadcast();
	}
}

void UUAFTemplateConfig::Reset()
{
	OnOutputPathChanged.Clear();
	OnBlueprintToModifyChanged.Clear();
	AssetNaming.Empty();
}