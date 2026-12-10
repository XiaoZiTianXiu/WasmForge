// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixMidiModule.h"
#include "Modules/ModuleManager.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogHarmonixMidiModule, Log, Log)

void FHarmonixMidiModule::StartupModule()
{
}

void FHarmonixMidiModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FHarmonixMidiModule, HarmonixMidi);
