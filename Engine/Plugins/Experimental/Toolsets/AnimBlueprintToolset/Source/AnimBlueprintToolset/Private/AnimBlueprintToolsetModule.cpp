// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslDomain.h"
#include "AnimBlueprintDslToolset.h"
#include "GraphDsl/GraphDslVocabulary.h"
#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

DEFINE_LOG_CATEGORY_STATIC(LogAnimBlueprintToolset, Log, All);

/** Registers the Animation Blueprint DSL toolset when its vocabulary validates. */
class FAnimBlueprintToolsetModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Load dependencies explicitly because plugin discovery does not guarantee startup order.
		FModuleManager::Get().LoadModuleChecked(TEXT("GraphDsl"));
		FModuleManager::Get().LoadModuleChecked(TEXT("ToolsetRegistry"));
		FModuleManager::Get().LoadModuleChecked(TEXT("BlueprintToolsets"));

		// Graph DSL operations require an editor process.
		if (!GIsEditor)
		{
			return;
		}
		FString Error;
		if (!UE::GraphDsl::ValidateDomainVocabulary(UE::GraphDsl::AnimBlueprintDsl::FAnimBlueprintDslDomain::Get().GetInfo(), Error))
		{
			// Do not publish a toolset whose dialect cannot be parsed unambiguously.
			UE_LOGF(LogAnimBlueprintToolset, Warning, "AnimBlueprintDsl: vocabulary validation failed: %ls", *Error);
			return;
		}
		UToolsetRegistry::RegisterToolsetClass(UAnimBlueprintDslToolset::StaticClass());
		bRegistered = true;
	}

	virtual void ShutdownModule() override
	{
		if (bRegistered)
		{
			UToolsetRegistry::UnregisterToolsetClass(UAnimBlueprintDslToolset::StaticClass());
		}
	}

private:
	bool bRegistered = false;
};

IMPLEMENT_MODULE(FAnimBlueprintToolsetModule, AnimBlueprintToolset)
