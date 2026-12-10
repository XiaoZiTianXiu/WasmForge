// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundExperimentalRuntimeModule.h"

#include "MetasoundChannelAgnosticDataSchemas.h"
#include "MetasoundFrontendModuleRegistrationMacros.h"
#include "Modules/ModuleManager.h"

void FMetasoundExperimentalRuntimeModule::StartupModule()
{
	FModuleManager::Get().LoadModule("AudioExperimentalRuntime");
	// Idempotent: the schemas may already have been loaded via the lazy default-format path
	// (EnsureDefaultTypesRegistered). The JSON schemas are the single source of truth.
	Metasound::EnsureChannelAgnosticDataSchemasLoaded();
	METASOUND_REGISTER_ITEMS_IN_MODULE
}

void FMetasoundExperimentalRuntimeModule::ShutdownModule()
{
	Metasound::UnloadAllChannelAgnosticDataSchemas();
	METASOUND_UNREGISTER_ITEMS_IN_MODULE
}

METASOUND_IMPLEMENT_MODULE_REGISTRATION_LIST
IMPLEMENT_MODULE(FMetasoundExperimentalRuntimeModule, MetasoundExperimentalRuntime);

