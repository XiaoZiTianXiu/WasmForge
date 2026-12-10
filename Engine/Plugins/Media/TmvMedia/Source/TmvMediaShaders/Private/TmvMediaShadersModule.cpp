// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaShadersModule.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

void FTmvMediaShadersModule::StartupModule()
{
	const TSharedPtr<IPlugin> TmvMediaPlugin = IPluginManager::Get().FindPlugin(TEXT("TmvMedia"));
	if (ensure(TmvMediaPlugin))
	{
		const FString PluginShaderDir = FPaths::Combine(TmvMediaPlugin->GetBaseDir(), TEXT("Shaders"));
		AddShaderSourceDirectoryMapping(TEXT("/Plugin/TmvMedia"), PluginShaderDir);
	}
}

IMPLEMENT_MODULE(FTmvMediaShadersModule, TmvMediaShaders);
