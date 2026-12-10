// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeToolset.h"

#include "Modules/ModuleManager.h"

/*virtual*/ void FStateTreeToolsetModule::StartupModule()
{
}

/*virtual*/ void FStateTreeToolsetModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FStateTreeToolsetModule, StateTreeToolset);
DEFINE_LOG_CATEGORY(LogStateTreeToolset);
