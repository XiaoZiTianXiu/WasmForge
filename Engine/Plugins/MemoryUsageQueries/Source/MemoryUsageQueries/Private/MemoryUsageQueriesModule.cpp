// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MemoryUsageQueriesModule.h"
#include "MemoryUsageQueries.h"

#include "Engine/Console.h"
#include "Modules/ModuleManager.h"

void FMemoryUsageQueriesModule::StartupModule()
{
}

void FMemoryUsageQueriesModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FMemoryUsageQueriesModule, MemoryUsageQueries);
