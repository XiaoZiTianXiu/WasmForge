// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrashReportCoreModule.h"
#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FCrashReportCoreModule, CrashReportCore);
DEFINE_LOG_CATEGORY(CrashReportCoreLog);

void FCrashReportCoreModule::StartupModule()
{
}

void FCrashReportCoreModule::ShutdownModule()
{
}
