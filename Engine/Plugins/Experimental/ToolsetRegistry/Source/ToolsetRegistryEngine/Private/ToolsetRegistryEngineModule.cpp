// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "ToolsetCore/WorldContextResolver.h"

namespace UE::ToolsetRegistry::Private
{
	UObject* ResolveWorldContextFromEngine()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
		{
			if (WorldContext.WorldType == EWorldType::Game ||
				WorldContext.WorldType == EWorldType::PIE)
			{
				return WorldContext.World();
			}
		}
		return nullptr;
	}
}

class FToolsetRegistryEngineModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE::Toolset::SetWorldContextResolver(
			&UE::ToolsetRegistry::Private::ResolveWorldContextFromEngine);
	}

	virtual void ShutdownModule() override
	{
		UE::Toolset::SetWorldContextResolver({});
	}
};

IMPLEMENT_MODULE(FToolsetRegistryEngineModule, ToolsetRegistryEngine);
