// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ILidarPointCloudRuntimeModule.h"
#include "LidarPointCloudShared.h"
#include "Misc/Paths.h"
#include "Interfaces/IPluginManager.h"
#include "ShaderCore.h"

DEFINE_LOG_CATEGORY(LogLidarPointCloud);

class FLidarPointCloudRuntimeModule : public ILidarPointCloudRuntimeModule
{
	// Begin IModuleInterface Interface
	virtual void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/Plugin/LidarPointCloud"), FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("LidarPointCloud"))->GetBaseDir(), TEXT("Shaders")));
	}
	virtual void ShutdownModule() override {}
	// End IModuleInterface Interface
};

IMPLEMENT_MODULE(FLidarPointCloudRuntimeModule, LidarPointCloudRuntime)

