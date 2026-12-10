// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimationAssistantToolset.h"

#include "ToolsetRegistry/UToolsetRegistry.h"

#include "SequencerDirectorToolset.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "IPythonScriptPlugin.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FAnimationAssistantToolsetModule"

void FAnimationAssistantToolsetModule::StartupModule()
{
	// Register the module's C++ toolset definitions. The Python toolsets in
	// this plugin register themselves via toolset_registry.Registration in
	// init_unreal.py; C++ UToolsetDefinition subclasses must be registered
	// here so ToolsetRegistry picks them up at runtime.
	UToolsetRegistry::RegisterToolsetClass(USequencerDirectorToolset::StaticClass());

	IPythonScriptPlugin& Python = FModuleManager::LoadModuleChecked<IPythonScriptPlugin>("PythonScriptPlugin");
	// Admit the imported dependency before a grant can synchronously run init_unreal.py in restrictive mode.
	const TArray<FString> StartupScriptPaths =
	{
		TEXT("/ToolsetRegistry/Python/"),
		TEXT("/AnimationAssistantToolset/Python/"),
	};

	Python.AddStartupScriptAllowPaths("AnimationAssistantToolset", StartupScriptPaths);
}

void FAnimationAssistantToolsetModule::ShutdownModule()
{
	if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get())
	{
		Python->RemoveStartupScriptAllowPath("AnimationAssistantToolset");
	}

	UToolsetRegistry::UnregisterToolsetClass(USequencerDirectorToolset::StaticClass());
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FAnimationAssistantToolsetModule, AnimationAssistantToolset)