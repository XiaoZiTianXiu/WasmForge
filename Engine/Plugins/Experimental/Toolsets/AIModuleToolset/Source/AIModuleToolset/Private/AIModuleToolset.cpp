// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIModuleToolset.h"

#include "BehaviorTreeToolset.h"
#include "EnvironmentQueryToolset.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

/*virtual*/ void FAIModuleToolsetModule::StartupModule()
{
	UToolsetRegistry::RegisterToolsetClass(UBehaviorTreeToolset::StaticClass());
	UToolsetRegistry::RegisterToolsetClass(UEnvironmentQueryToolset::StaticClass());
}

/*virtual*/ void FAIModuleToolsetModule::ShutdownModule()
{
	UToolsetRegistry::UnregisterToolsetClass(UBehaviorTreeToolset::StaticClass());
	UToolsetRegistry::UnregisterToolsetClass(UEnvironmentQueryToolset::StaticClass());
}

IMPLEMENT_MODULE(FAIModuleToolsetModule, AIModuleToolset);
DEFINE_LOG_CATEGORY(LogAIModuleToolset);
