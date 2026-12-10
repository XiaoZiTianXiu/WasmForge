// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusDeveloperModule.h"

#include "Modules/ModuleManager.h"

void FOptimusDeveloperModule::StartupModule()
{
}

void FOptimusDeveloperModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FOptimusDeveloperModule, OptimusDeveloper)

DEFINE_LOG_CATEGORY(LogOptimusDeveloper);
