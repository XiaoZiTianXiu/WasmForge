// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestRegistry.h"
#include "UObject/StrongObjectPtr.h"

class UModularTest;
class UModularTestSuite;
struct FModularTestConfig;

/** One bucket: a suite instance + all tests that share it. */
struct FModularTestBucket
{
	FString PluginName;
	FString TestCompanion;
	TStrongObjectPtr<UModularTestSuite> Suite;
	TArray<TStrongObjectPtr<UModularTest>> Tests;

	// Canonical executor + scheduler bucket key: "<parent>|<companion>|<suite-class-name>".
	MODULARTESTRUNNER_API FString MakeKey() const;
	MODULARTESTRUNNER_API static FString MakeKey(const FString& PluginName, const FString& TestCompanion, const FString& SuiteClassName);
};

/**
 * Groups test instances from the registry into suite-class buckets.
 * All tests returning the same suite class are batched together.
 */
struct FModularTestScheduler
{
	/**
	 * Builds buckets from all registrations in FModularTestRegistry.
	 * @param FilterPlugins  If non-empty, only registrations for these plugin names are included.
	 */
	MODULARTESTRUNNER_API static TArray<FModularTestBucket> BuildBuckets(const TArray<FString>& FilterPlugins = {});
	MODULARTESTRUNNER_API static TArray<FModularTestBucket> BuildBuckets(const TArray<FString>& FilterPlugins, const TMap<FString, FModularTestConfig>& Configs);

	/**
	 * Replaces Suite + every Test inside Bucket with fresh NewObject instances of the same classes,
	 * preserving slot order, plugin name, parameter name, and TestConfig owner.
	 * @param Bucket  In-place rebuild target. Old UObjects become GC-eligible when their strong refs drop.
	 */
	MODULARTESTRUNNER_API static void RebuildBucket(FModularTestBucket& Bucket);
};

#endif // WITH_MODULAR_TEST_RUNNER
