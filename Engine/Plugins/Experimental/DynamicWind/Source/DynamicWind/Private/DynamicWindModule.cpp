// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include <Interfaces/IPluginManager.h>
#include "Misc/Paths.h"
#include "ShaderCore.h"
#include "DynamicWindDebugView.h"
#include "DynamicWindTracksHUD.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "DynamicWindMeshBoneDataCompiler.h"
#endif

#define LOCTEXT_NAMESPACE "DynamicWind"

class FDynamicWindModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FDynamicWindModule::OnPostEngineInit);
		FCoreDelegates::OnEnginePreExit.AddRaw(this, &FDynamicWindModule::OnEnginePreExit);

		const FString PluginShaderDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("DynamicWind"))->GetBaseDir(), TEXT("Shaders"));
		AddShaderSourceDirectoryMapping(TEXT("/Plugin/DynamicWind"), PluginShaderDir);
		AddShaderSourceSharedVirtualDirectory(TEXT("/Plugin/DynamicWind/Shared/"));
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::OnEnginePreExit.RemoveAll(this);
		FCoreDelegates::GetOnPostEngineInit().RemoveAll(this);
		Teardown();
	}

private:
	void OnPostEngineInit()
	{
#if WITH_EDITOR
		FAssetCompilingManager::Get().RegisterManager(&FDynamicWindMeshBoneDataCompilingManager::Get());
#endif
#if UE_ENABLE_DEBUG_DRAWING
		FDynamicWindDebugViewExtension::Init();
		// Registered here rather than in StartupModule: UDebugDrawService needs the engine to exist.
		DynamicWindTracksHUD::Register();
#endif
		bEngineRegistrationsLive = true;
	}

	void OnEnginePreExit()
	{
		Teardown();
	}

	void Teardown()
	{
		if (!bEngineRegistrationsLive)
		{
			return;
		}
		bEngineRegistrationsLive = false;

#if WITH_EDITOR
		FAssetCompilingManager::Get().UnregisterManager(&FDynamicWindMeshBoneDataCompilingManager::Get());
#endif
#if UE_ENABLE_DEBUG_DRAWING
		DynamicWindTracksHUD::Unregister();
		FDynamicWindDebugViewExtension::Shutdown();
#endif
	}

	bool bEngineRegistrationsLive = false;
};

IMPLEMENT_MODULE(FDynamicWindModule, DynamicWind);

#undef LOCTEXT_NAMESPACE