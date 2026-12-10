// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixDspModule.h"
#include "Modules/ModuleManager.h"
#include "Logging/LogMacros.h"

#include "HarmonixDsp/GainMatrix.h"
#include "HarmonixDsp/GainTable.h"

DEFINE_LOG_CATEGORY_STATIC(LogHarmonixDspModule, Log, Log)

void FHarmonixDspModule::StartupModule()
{
	FGainMatrix::Init();
	FGainTable::Init();
}

void FHarmonixDspModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FHarmonixDspModule, HarmonixDsp);
