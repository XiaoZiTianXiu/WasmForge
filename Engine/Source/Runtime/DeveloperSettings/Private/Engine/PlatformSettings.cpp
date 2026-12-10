// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/PlatformSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PlatformSettings)

void FPerPlatformSettings::Initialize(TSubclassOf<UPlatformSettings> SettingsClass)
{
#if WITH_EDITOR
	Settings = UPlatformSettingsManager::Get().GetAllPlatformSettings(SettingsClass);
#endif
}

UPlatformSettings::UPlatformSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

