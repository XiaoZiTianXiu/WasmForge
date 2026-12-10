// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolPresetSettings.h"

#include "UObject/ObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToolPresetSettings)

TObjectPtr<UToolPresetUserSettings> UToolPresetUserSettings::Instance = nullptr;

void UToolPresetUserSettings::Initialize()
{
	if (Instance == nullptr)
	{
		Instance = NewObject<UToolPresetUserSettings>();
		Instance->AddToRoot();
	}
}

UToolPresetUserSettings* UToolPresetUserSettings::Get()
{
	return Instance;
}
