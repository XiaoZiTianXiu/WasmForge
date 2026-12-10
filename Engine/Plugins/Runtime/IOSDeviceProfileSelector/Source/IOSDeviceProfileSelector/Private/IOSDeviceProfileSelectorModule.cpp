// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOSDeviceProfileSelectorModule.h"
#include "HAL/PlatformMisc.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FIOSDeviceProfileSelectorModule, IOSDeviceProfileSelector);


void FIOSDeviceProfileSelectorModule::StartupModule()
{
}


void FIOSDeviceProfileSelectorModule::ShutdownModule()
{
}


FString const FIOSDeviceProfileSelectorModule::GetRuntimeDeviceProfileName()
{
	FString ProfileName = FPlatformMisc::GetDefaultDeviceProfileName();
	if( ProfileName.IsEmpty() )
	{
		ProfileName = FPlatformProperties::PlatformName();
	}
	UE_LOGF(LogIOS, Log, "Selected Device Profile: [%ls]", *ProfileName);

	// If no type was obtained, just select IOS as default
	return ProfileName;
}
