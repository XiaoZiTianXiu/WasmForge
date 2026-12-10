// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FLocalizationServiceSettings
{
public:
	FLocalizationServiceSettings()
		: bUseGlobalSettings(false)
	{
	}

	/** Get the provider we want to use */
	const FString& GetProvider() const;

	/** Set the provider we want to use */
	void SetProvider(const FString& InString);

	/** Get whether we should use global or per-project settings */
	bool GetUseGlobalSettings() const;

	/** Set whether we should use global or per-project settings */
	void SetUseGlobalSettings(bool bInUseGlobalSettings);

	/** Load settings from ini file */
	void LoadSettings();

	/** Save settings to ini file */
	void SaveSettings() const;

private:
	/** The preferred Localization service provider */
	FString Provider;

	/** Whether we should use global or per-project settings */
	bool bUseGlobalSettings;
};
