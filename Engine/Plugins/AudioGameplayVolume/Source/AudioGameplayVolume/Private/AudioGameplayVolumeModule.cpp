// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioGameplayVolumeModule.h"
#include "AudioGameplayVolumeLogs.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FAudioGameplayVolume"

DEFINE_LOG_CATEGORY(AudioGameplayVolumeLog);

void FAudioGameplayVolumeModule::StartupModule()
{
}

void FAudioGameplayVolumeModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FAudioGameplayVolumeModule, AudioGameplayVolume)
