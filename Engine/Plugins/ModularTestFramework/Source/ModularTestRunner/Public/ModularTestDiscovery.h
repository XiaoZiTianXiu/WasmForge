// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Misc/Optional.h"
#include "ModularTestConfig.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/TopLevelAssetPath.h"

class UModularTest;

#if WITH_MODULAR_TEST_RUNNER

/** One discovery wave's shared asset scan and UModularTest-derived class query, reused across every companion in the wave. */
struct FModularTestContentDiscoveryBatch
{
	TSet<FTopLevelAssetPath> DerivedClassPaths;
	TSet<FString> ScannedContentPaths;
	uint64 ClassesVersionAtQuery = 0;
	bool bHasQueriedDerivedClasses = false;
};

struct FModularTestDiscovery
{
	MODULARTESTRUNNER_API static TMap<FString, FModularTestConfig> FindAllTestConfigs();
	MODULARTESTRUNNER_API static TOptional<FModularTestConfig> FindTestConfigFor(const FString& TargetName);
	MODULARTESTRUNNER_API static TOptional<FModularTestConfig> LoadTestConfigFromFile(const FString& AbsPath);

	MODULARTESTRUNNER_API static bool ParseEntriesArrayForTest(const TArray<TSharedPtr<FJsonValue>>& Values, const FString& SourceLabel, FModularTestConfig& OutConfig);
	MODULARTESTRUNNER_API static bool ParseTestConfigValueForTest(const TSharedPtr<FJsonValue>& Value, const FString& SourceLabel, FModularTestConfig& OutConfig);

	static void DiscoverBlueprintTests(const FString& TestCompanionPluginName, const FString& PluginUnderTestName, FModularTestContentDiscoveryBatch& InOutBatch);
	static void DiscoverCppTests(const FString& TestCompanionPluginName, const FString& PluginUnderTestName, const TArray<UClass*>& AllTestClasses);
	static void DiscoverPythonTests(const FString& TestCompanionPluginName, const FString& PluginUnderTestName);
	static TArray<FString> FindPythonTestFiles(const FString& TestCompanionPluginName);

	MODULARTESTRUNNER_API static void BuildContentDiscoveryBatch(const TArray<FString>& TestCompanionPluginNames, FModularTestContentDiscoveryBatch& OutBatch);

	/** Runs the query only when the batch has never been filled or a class registration invalidated it; Python and Verse register classes mid-wave. */
	MODULARTESTRUNNER_API static void RefreshDerivedClassQueryIfStale(FModularTestContentDiscoveryBatch& InOutBatch, uint64 CurrentClassesVersion, TFunctionRef<void(TSet<FTopLevelAssetPath>&)> QueryDerivedClasses);

	/** Selects the batch's class paths that live under ContentPath, skipping script packages and rejecting partial-segment prefix matches. */
	MODULARTESTRUNNER_API static void FilterClassPathsForContentPath(const TSet<FTopLevelAssetPath>& AllDerived, FStringView ContentPath, TArray<FTopLevelAssetPath>& OutMatches);

private:
	static TMap<FString, FDateTime>& GetPythonExecutionTimestamps();
};

#endif // WITH_MODULAR_TEST_RUNNER
