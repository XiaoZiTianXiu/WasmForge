// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundExperimentalEngineRuntimeModule.h"

#include "MetasoundFrontendModuleRegistrationMacros.h"
#include "Modules/ModuleManager.h"

void FMetasoundExperimentalEngineRuntimeModule::StartupModule()
{
	FModuleManager::Get().LoadModule("AudioExperimentalRuntime");
	METASOUND_REGISTER_ITEMS_IN_MODULE
}

void FMetasoundExperimentalEngineRuntimeModule::ShutdownModule()
{
	METASOUND_UNREGISTER_ITEMS_IN_MODULE
}

METASOUND_IMPLEMENT_MODULE_REGISTRATION_LIST
IMPLEMENT_MODULE(FMetasoundExperimentalEngineRuntimeModule, MetasoundExperimentalEngineRuntime);

