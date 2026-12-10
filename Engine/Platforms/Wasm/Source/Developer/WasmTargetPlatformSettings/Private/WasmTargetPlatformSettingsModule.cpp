// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// One Wasm target platform (the game; no editor, server or client variants).

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "IWasmTargetPlatformSettingsModule.h"
#include "WasmTargetPlatformSettings.h"

class FWasmTargetPlatformSettingsModule : public IWasmTargetPlatformSettingsModule
{
public:
	virtual void GetTargetPlatformSettings(TArray<ITargetPlatformSettings*>& TargetPlatforms) override
	{
		if (!Settings)
		{
			Settings = new FWasmTargetPlatformSettings();
		}
		TargetPlatforms.Add(Settings);
	}

	virtual ITargetPlatformSettings* GetSettings() const override
	{
		return Settings;
	}

private:
	ITargetPlatformSettings* Settings = nullptr;
};

IMPLEMENT_MODULE(FWasmTargetPlatformSettingsModule, WasmTargetPlatformSettings);
