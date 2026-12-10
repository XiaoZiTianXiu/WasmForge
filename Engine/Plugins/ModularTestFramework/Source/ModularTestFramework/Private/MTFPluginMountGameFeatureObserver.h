// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFeatureStateChangeObserver.h"
#include "UObject/ObjectMacros.h"

#include "MTFPluginMountGameFeatureObserver.generated.h"

// A test companion's declared dependencies are plain engine plugins, not GameFeaturePlugins, so the
// GFP dependency graph can't wait on them - mount them here, before the plugin's own content is exposed.
UCLASS()
class UMTFPluginMountGameFeatureObserver : public UObject, public IGameFeatureStateChangeObserver
{
	GENERATED_BODY()
public:
	virtual void OnGameFeaturePreMounting(const FString& PluginName, const FGameFeaturePluginIdentifier& PluginIdentifier, FGameFeaturePreMountingContext& Context) override;
	virtual void OnGameFeatureUnloading(const UGameFeatureData* GameFeatureData, const FString& PluginURL) override;

	// Idempotent; constructs and registers the singleton on first call. Nothing before the first call pays any observer cost at all - not even a callback dispatch.
	static void EnsureRegistered();

	// Idempotent, safe even if EnsureRegistered was never called. Call from both ShutdownModule and OnEnginePreExit.
	static void Shutdown();
};
