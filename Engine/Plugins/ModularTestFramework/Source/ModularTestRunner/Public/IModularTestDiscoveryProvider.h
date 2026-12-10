// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM/Defines.h"
#include "CoreMinimal.h"
#include "Features/IModularFeatures.h"

#if WITH_MODULAR_TEST_RUNNER

/**
 * Extension point for external discovery providers (e.g., Verse test discovery).
 *
 * Register via IModularFeatures::Get().RegisterModularFeature() in StartupModule.
 * The runner queries registered providers at two points:
 *
 *   1. OnTestCompanionsMounted - after test companion plugins are mounted.
 *      Providers can prepare content (e.g., compile Verse) before discovery runs.
 *
 *   2. DiscoverTests - per-companion, after built-in C++/BP/Python discovery.
 *      Providers register discovered tests via FModularTestRegistry::Get().AddDiscoveredTest(PluginUnderTestName, TestCompanionName, TestClass).
 */
class AUTORTFM_OVERRIDE_MAY_DISABLE IModularTestDiscoveryProvider : public IModularFeature
{
public:
	static MODULARTESTRUNNER_API const FName FeatureName;

	/**
	 * Called after test companion plugins have been mounted
	 * May be called multiple times if dependency expansion loads additional companions
	 * Must call OnComplete exactly once, on the game thread, even on early-return/error paths - synchronously if nothing to wait on, or later (e.g. from a ticker) otherwise.
	 */
	virtual void OnTestCompanionsMounted(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnComplete) = 0;

	/**
	 * Called per-companion during deferred discovery, after built-in C++/BP/Python discovery.
	 * Register discovered tests via FModularTestRegistry::Get().AddDiscoveredTest(PluginUnderTestName, TestCompanionName, TestClass).
	 */
	virtual void DiscoverTests(const FString& TestCompanionName, const FString& PluginUnderTestName) = 0;

	virtual ~IModularTestDiscoveryProvider() = default;
};

#endif // WITH_MODULAR_TEST_RUNNER
