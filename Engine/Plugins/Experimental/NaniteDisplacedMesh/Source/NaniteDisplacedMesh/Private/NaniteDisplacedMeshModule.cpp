// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "NaniteDisplacedMeshCompiler.h"
#endif

#define LOCTEXT_NAMESPACE "NaniteDisplacedMesh"

class FNaniteDisplacedMeshModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if WITH_EDITOR
		FAssetCompilingManager::Get().RegisterManager(&FNaniteDisplacedMeshCompilingManager::Get());
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		FAssetCompilingManager::Get().UnregisterManager(&FNaniteDisplacedMeshCompilingManager::Get());
#endif
	}
};

IMPLEMENT_MODULE(FNaniteDisplacedMeshModule, NaniteDisplacedMesh);

#undef LOCTEXT_NAMESPACE
