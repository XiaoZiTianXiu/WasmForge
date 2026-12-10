// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslDomain.h"
#include "BlueprintDslToolset.h"
#include "BlueprintToolset.h"
#include "GraphDsl/GraphDslVocabulary.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

/** Registers the Blueprint toolset, and the Blueprint DSL toolset when its vocabulary
 *  validates. Releases domain delegates during shutdown. The domain and Kismet operations provider
 *  are function-statics. */
class FBlueprintToolsetsModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Load dependencies explicitly because plugin discovery does not guarantee startup order.
		FModuleManager::Get().LoadModuleChecked(TEXT("GraphDsl"));
		FModuleManager::Get().LoadModuleChecked(TEXT("ToolsetRegistry"));

		UToolsetRegistry::RegisterToolsetClass(UBlueprintToolset::StaticClass());

		// Graph DSL operations require an editor process.
		if (!GIsEditor)
		{
			return;
		}
		FString Error;
		if (!UE::GraphDsl::ValidateDomainVocabulary(
				UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get().GetInfo(), Error))
		{
			// Do not publish a toolset whose dialect cannot be parsed unambiguously.
			UE_LOGF(LogTemp, Warning, "BlueprintDsl: vocabulary validation failed: %ls", *Error);
			return;
		}
		UToolsetRegistry::RegisterToolsetClass(UBlueprintDslToolset::StaticClass());
	}

	virtual void ShutdownModule() override
	{
		UToolsetRegistry::UnregisterToolsetClass(UBlueprintDslToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UBlueprintToolset::StaticClass());

		// Engine delegates must not retain callbacks into an unloaded module.
		UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get().UnsubscribeAll();
	}
};

IMPLEMENT_MODULE(FBlueprintToolsetsModule, BlueprintToolsets)
