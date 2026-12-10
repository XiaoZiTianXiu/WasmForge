// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OXRVisionOSSettingsModule.h"
#include "OXRVisionOSRuntimeSettings.h"
#include "Modules/ModuleManager.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/Class.h"

// Settings
#include "ISettingsModule.h"

#define LOCTEXT_NAMESPACE "OXRVisionOSSettings"

//////////////////////////////////////////////////////////////////////////
// FOXRVisionOSSettings

class FOXRVisionOSSettings : public IOXRVisionOSSettingsModule
{
};

//////////////////////////////////////////////////////////////////////////

IMPLEMENT_MODULE(FOXRVisionOSSettings, OXRVisionOSSettings);

//Note: this one is required to get the setting to show up in Editor->Project Settings->Plugins
FName UOXRVisionOSRuntimeSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

#if WITH_EDITOR
FText UOXRVisionOSRuntimeSettings::GetSectionText() const
{
	return NSLOCTEXT("OXRVisionOSSettings", "OpenXRVisionOSRuntimeSettingsSection", "OpenXR visionOS");
}

FText UOXRVisionOSRuntimeSettings::GetSectionDescription() const
{
	return NSLOCTEXT("OXRVisionOSSettings", "OpenXRVisionOSRuntimeSettingsSectionDescription", "OpenXR visionOS Settings");
}

#endif
//////////////////////////////////////////////////////////////////////////

#undef LOCTEXT_NAMESPACE
