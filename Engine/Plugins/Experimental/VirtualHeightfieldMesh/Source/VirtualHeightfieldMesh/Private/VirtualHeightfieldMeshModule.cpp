// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VirtualHeightfieldMeshModule.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "ShaderCore.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FVirtualHeightfieldMeshModule, VirtualHeightfieldMesh);

void FVirtualHeightfieldMeshModule::StartupModule()
{
	FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("VirtualHeightfieldMesh"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/VirtualHeightfieldMesh"), PluginShaderDir);
}

void FVirtualHeightfieldMeshModule::ShutdownModule()
{
}
