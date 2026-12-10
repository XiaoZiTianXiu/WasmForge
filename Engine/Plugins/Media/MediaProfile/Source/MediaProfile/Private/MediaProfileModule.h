// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaProfileModule.h"
#include "Modules/ModuleManager.h"
#include "Profile/MediaProfileManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogMediaProfile, Log, All);

class FMediaProfileModule : public IMediaProfileModule
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	
	virtual IMediaProfileManager& GetProfileManager() override { return MediaProfileManager;}
	virtual bool CanCaptureWithLevelEditorViewportClients() override { return bIsLevelEditorInitialized;}
	
private:
	void RegisterSettings();
	void UnregisterSettings();
	
	void ApplyStartupMediaProfile();
	void RemoveStartupMediaProfile();
	
	/** Fixes up all saved config properties for UMediaProfileSettings and UMediaProfileUserSettings which may still be saved under the old MFU package name */
	void FixupRedirectedConfigs();
	
private:
	/** Keeps track of whether the level editor module has been initialized and can be used for media capture */
	bool bIsLevelEditorInitialized = false;
	
	FMediaProfileManager MediaProfileManager;
	FDelegateHandle InitHandle;
	FDelegateHandle OnLevelEditorCreatedHandle;
};
