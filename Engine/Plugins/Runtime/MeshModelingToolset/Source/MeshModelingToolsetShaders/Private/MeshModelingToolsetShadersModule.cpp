// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshModelingToolsetShadersModule.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

void FMeshModelingToolsetShadersModule::StartupModule()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MeshModelingToolset"));
	if (!ensure(Plugin.IsValid()))
	{
		return;
	}

	AddShaderSourceDirectoryMapping(
		TEXT("/Plugin/MeshModelingToolset"), FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders")));
}

IMPLEMENT_MODULE(FMeshModelingToolsetShadersModule, MeshModelingToolsetShaders)
