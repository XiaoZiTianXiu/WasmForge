// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTestDiscovery.h"

class IPlugin;

#if WITH_MODULAR_TEST_RUNNER

class FModularTestConfigRegistry
{
public:
	MODULARTESTRUNNER_API static FModularTestConfigRegistry& Get();

	MODULARTESTRUNNER_API void EnsureBuilt();
	MODULARTESTRUNNER_API void Invalidate();

	// Pointers invalidated by the next Invalidate().
	MODULARTESTRUNNER_API const FModularTestConfig* FindByParentPlugin(const FString& ParentName);
	MODULARTESTRUNNER_API const TMap<FString, FModularTestConfig>& AllByParent();

	DECLARE_MULTICAST_DELEGATE(FOnConfigsInvalidated);

	// Fires synchronously on the game thread when Invalidate() drops a built index; an Invalidate that lands mid-build folds into the rebuild without firing. Handlers must defer their rebuild rather than re-entering Invalidate or the accessors from the callback.
	MODULARTESTRUNNER_API FOnConfigsInvalidated& OnConfigsInvalidated();

	~FModularTestConfigRegistry();

private:
	FModularTestConfigRegistry() = default;
	FModularTestConfigRegistry(const FModularTestConfigRegistry&) = delete;
	FModularTestConfigRegistry& operator=(const FModularTestConfigRegistry&) = delete;

	void RebuildIndexes();
	void HookPluginManager();
	void UnhookPluginManager();
	void OnPluginEvent(IPlugin& Plugin);

	FOnConfigsInvalidated OnConfigsInvalidatedEvent;

	bool bBuilt = false;
	bool bBuilding = false;
	bool bInvalidateRequested = false;
	bool bPluginHooksActive = false;

	TMap<FString, FModularTestConfig> ByParent;
};

#endif // WITH_MODULAR_TEST_RUNNER
