// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionComputeModule.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h" // IMPLEMENT_MODULE
#include "ShaderCore.h" // AddShaderSourceDirectoryMapping

void FMegaMeshComputeModule::StartupModule()
{
	const FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("MeshPartition"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/MeshPartition"), PluginShaderDir);
}

void FMegaMeshComputeModule::ShutdownModule()
{
}
	
IMPLEMENT_MODULE(FMegaMeshComputeModule, MeshPartitionCompute)
