// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGComputeModule.h"

#include "GlobalShader.h"
#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FPCGComputeModule"

class FPCGComputeModule final : public IModuleInterface
{
public:
	//~ IModuleInterface implementation
#if WITH_EDITOR
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
#endif
	//~ End IModuleInterface implementation
};

#if WITH_EDITOR
void FPCGComputeModule::StartupModule()
{
	// Maps virtual shader source directory to the plugin's actual shaders directory.
	const FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("PCG"))->GetBaseDir(), TEXT("Shaders/Private"));
	AddShaderSourceDirectoryMapping(TEXT("/PCGComputeShaders"), PluginShaderDir);
}

void FPCGComputeModule::ShutdownModule()
{
}
#endif

IMPLEMENT_MODULE(FPCGComputeModule, PCGCompute);

DEFINE_LOG_CATEGORY(LogPCGCompute);

LLM_DEFINE_TAG(PCGCompute);

#undef LOCTEXT_NAMESPACE
