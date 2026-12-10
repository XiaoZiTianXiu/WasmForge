// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "ProceduralVegetationModule.h"

#include "ShaderCore.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogProceduralVegetation);

void FProceduralVegetationModule::StartupModule()
{
	check(IPluginManager::Get().FindPlugin(TEXT("ProceduralVegetationEditor")));
	FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("ProceduralVegetationEditor"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugins/Experimental/ProceduralVegetationEditor"), PluginShaderDir);
}

void FProceduralVegetationModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FProceduralVegetationModule, ProceduralVegetation)