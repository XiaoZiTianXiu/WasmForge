// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonSerializationModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogJsonSerialization);

void FJsonSerializationModule::StartupModule()
{
}

void FJsonSerializationModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FJsonSerializationModule, JsonSerialization)