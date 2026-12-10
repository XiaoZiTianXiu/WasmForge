// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOpenCVLensDistortionModule.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Interfaces/IPluginManager.h"
#include "ShaderCore.h"


DEFINE_LOG_CATEGORY(LogOpenCVLensDistortion)

//////////////////////////////////////////////////////////////////////////
// FOpenCVLensDistortionModule
class FOpenCVLensDistortionModule : public IOpenCVLensDistortionModule
{
public:
	virtual void StartupModule() override
	{
		// Maps virtual shader source directory /Plugin/OpenCVLensDistortion to the plugin's actual Shaders directory.
		FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("OpenCVLensDistortion"))->GetBaseDir(), TEXT("Shaders"));
		AddShaderSourceDirectoryMapping(TEXT("/Plugin/OpenCVLensDistortion"), PluginShaderDir);
	}
};

//////////////////////////////////////////////////////////////////////////

IMPLEMENT_MODULE(FOpenCVLensDistortionModule, OpenCVLensDistortion);


void IOpenCVLensDistortionModule::StartupModule()
{
	FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("OpenCVLensDistortion"))->GetBaseDir(), TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/OpenCVLensDistortion"), PluginShaderDir);
}
