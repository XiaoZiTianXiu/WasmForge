// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RazerChromaDevicesDeveloperSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RazerChromaDevicesDeveloperSettings)


const bool URazerChromaDevicesDeveloperSettings::ShouldUseChromaAppInfoForInit() const
{
	return bUseChromaAppInfoForInit;
}

const FRazerChromaAppInfo& URazerChromaDevicesDeveloperSettings::GetRazerAppInfo() const
{
	return AppInfo;
}

const bool URazerChromaDevicesDeveloperSettings::IsRazerChromaEnabled() const
{
	return bIsRazerChromaEnabled;
}

const bool URazerChromaDevicesDeveloperSettings::ShouldCreateRazerInputDevice() const
{
	return bIsRazerChromaEnabled && bCreateRazerChromaInputDevice;
}

const URazerChromaAnimationAsset* URazerChromaDevicesDeveloperSettings::GetIdleAnimation() const
{
	return IdleAnimationAsset;
}

FName URazerChromaDevicesDeveloperSettings::GetCategoryName() const
{ 
	// This will make the developer settings show up in the "plugins" section under "project settings"
	static const FName SettingsCategory = TEXT("Plugins");

	return SettingsCategory;
}
