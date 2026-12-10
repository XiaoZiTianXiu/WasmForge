// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm target platform, as Developer/Linux/LinuxTargetPlatform merges its
// settings and controls.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Interfaces/ITargetPlatformModule.h"
#include "Common/TargetPlatformBase.h"
#include "WasmTargetSettings.h"
#include "UObject/UObjectGlobals.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "UObject/UObjectBase.h"
#if WITH_EDITOR
#include "ISettingsModule.h"
#endif

#define LOCTEXT_NAMESPACE "WasmTargetPlatform"

class FWasmTargetPlatformModule : public ITargetPlatformModule
{
public:
	// Project Settings > Platforms > Wasm (UWasmTargetSettings). The editor loads this module through UBT's Wasm
	// platform rules (TargetPlatformModules), so no separate editor module is needed for the page itself.
	// The target platform manager can load this module very early (RenderUtilsInit -> FShaderPlatformConfig::Initialize ->
	// GetTargetPlatformManager), before this module's UObject classes are registered: touching the class default object then
	// crashed the editor at start-up. So the settings page is registered at the end of engine
	// init (EDelayedRegisterRunPhase::EndOfEngineInit), which runs the function at once when the module loads after that
	// phase: no test of GIsRunning, which is set only after OnPostEngineInit's broadcast (a module loaded between
	// the two never registered)
	virtual void StartupModule() override
	{
#if WITH_EDITOR
		TWeakPtr<bool> Alive = AliveToken;
		FDelayedAutoRegisterHelper(EDelayedRegisterRunPhase::EndOfEngineInit, [this, Alive]()
		{
			if (Alive.IsValid())
			{
				RegisterSettingsPage();
			}
		});
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		AliveToken.Reset();   // a pending registration (module unloaded before EndOfEngineInit) then does nothing
		if (bSettingsRegistered)
		{
			if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
			{
				SettingsModule->UnregisterSettings("Project", "Platforms", "Wasm");
			}
		}
#endif
	}

#if WITH_EDITOR
	void RegisterSettingsPage()
	{
		if (bSettingsRegistered || !UObjectInitialized())
		{
			return;
		}
		if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
		{
			SettingsModule->RegisterSettings("Project", "Platforms", "Wasm",
				LOCTEXT("TargetSettingsName", "Wasm (Web)"),
				LOCTEXT("TargetSettingsDescription", "Settings for the Wasm (wasm + WebGPU) target: the page, compatibility, renderer tier, data cache and packaging"),
				GetMutableDefault<UWasmTargetSettings>());
			bSettingsRegistered = true;
		}
	}

	TSharedPtr<bool> AliveToken = MakeShared<bool>(true);
	bool bSettingsRegistered = false;
#endif

	virtual void GetTargetPlatforms(TArray<ITargetPlatform*>& TargetPlatforms) override
	{
	}

	virtual void GetTargetPlatforms(TArray<ITargetPlatform*>& TargetPlatforms, TArray<ITargetPlatformSettings*> TargetPlatformSettings, TArray<ITargetPlatformControls*> TargetPlatformControls) override
	{
		for (ITargetPlatformControls* Controls : TargetPlatformControls)
		{
			TargetPlatforms.Add(new FTargetPlatformMerged(Controls->GetTargetPlatformSettings(), Controls));
		}
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FWasmTargetPlatformModule, WasmTargetPlatform);
