// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimatorKitSettingsModule.h"

#include "AnimatorKitSettings.h"
#include "Modules/ModuleManager.h"

void FAnimatorKitSettingsModule::StartupModule()
{
	UAnimatorKitSettings::OnSettingsChange.AddRaw(this, &FAnimatorKitSettingsModule::UpdateSettings);
	UpdateSettings(GetDefault<UAnimatorKitSettings>());
}

void FAnimatorKitSettingsModule::ShutdownModule()
{
	UAnimatorKitSettings::OnSettingsChange.RemoveAll(this);
}

void FAnimatorKitSettingsModule::UpdateSettings(const UAnimatorKitSettings* InSettings)
{
	// tbd
}


IMPLEMENT_MODULE(FAnimatorKitSettingsModule, AnimatorKitSettings)
