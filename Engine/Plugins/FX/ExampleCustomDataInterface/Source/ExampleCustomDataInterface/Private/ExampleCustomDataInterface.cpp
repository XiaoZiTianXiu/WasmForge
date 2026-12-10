// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExampleCustomDataInterface.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"
#include "Interfaces/IPluginManager.h"

#define LOCTEXT_NAMESPACE "FExampleCustomDataInterfaceModule"

void FExampleCustomDataInterfaceModule::StartupModule()
{
	// map the shader dir so we can use it in the data interface
	FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("ExampleCustomDataInterface"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/ExampleCustomDataInterface"), PluginShaderDir);
}

void FExampleCustomDataInterfaceModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FExampleCustomDataInterfaceModule, ExampleCustomDataInterface)
