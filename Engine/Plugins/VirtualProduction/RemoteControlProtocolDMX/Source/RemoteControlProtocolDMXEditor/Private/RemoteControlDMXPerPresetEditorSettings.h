// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UI/RCPanelExposedEntitiesListSettingsData.h"
#include "UObject/Object.h"

#include "RemoteControlDMXPerPresetEditorSettings.generated.h"

class URemoteControlPreset;

/** UObject to hold entities list settings data */
UCLASS()
class URemoteControlDMXPerPresetEditorSettings
	: public UObject
{
	GENERATED_BODY()

public:
	/** Returns the remote control DMX editor settings for the specified preset */
	static URemoteControlDMXPerPresetEditorSettings* GetOrCreatePerPresetEditorSettings(URemoteControlPreset* Preset);

	UPROPERTY()
	FRCPanelExposedEntitiesListSettingsData ExposedEntitiesListSettings;
};
