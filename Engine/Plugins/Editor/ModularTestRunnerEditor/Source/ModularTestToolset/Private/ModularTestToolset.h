// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AsyncFunctionResult/AsyncFunctionResultBool.h"
#include "ModularTestToolsetTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ModularTestToolset.generated.h"

/**
 * EDA toolset for authoring Modular Test Framework tests.
 *
 * This toolset does not duplicate UAutomationTestToolset (list/run/status/
 * abort) which handles test discovery and execution via FAutomationTestFramework.
 */
UCLASS(MinimalAPI)
class UModularTestToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * List every plugin that declares a TestConfig block in its .uplugin descriptor.
	 *
	 * @param NameFilter Optional case-insensitive substring matched against both
	 *                   OwningPluginName and TestCompanionName. An entry is kept if
	 *                   either contains the substring. Empty string (default) returns all.
	 * @return One entry per test-enabled plugin, with both the owner (declaring) plugin
	 *         and its test companion.
	 */
	// Exported: ModularTestRunnerUITests's automation tests call this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API TArray<FModularTestFrameworkPluginInfo> ListPlugins(const FString& NameFilter = TEXT(""));

	/**
	 * Report whether a plugin can be mounted in this host, without attempting the mount.
	 *
	 * Separate from ListPlugins because probing module availability registers plugin binaries
	 * directories as a side effect, so this costs more than a descriptor read and is not free per plugin.
	 *
	 * @param PluginName Plugin to probe.
	 * @return Tier and, when the tier is not MountNow, the reason. An undiscovered plugin reports
	 *         Unavailable rather than failing.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "ModularTestFramework")
	static FModularTestFrameworkPluginLoadability GetPluginLoadability(const FString& PluginName);

	/**
	 * Resolve the on-disk layout for a test companion plugin.
	 *
	 * @param TestCompanionPluginName Companion plugin name.
	 * @return Layout fields populated only when bFound is true.
	 */
	// Exported: ModularTestRunnerUITests's automation tests call this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API FModularTestFrameworkPluginLayout GetPluginLayout(const FString& TestCompanionPluginName);

	/**
	 * Mount a test companion and refresh the test list. Call after adding new tests.
	 *
	 * Loads modules and can execute Python shipped in the companion, hence Execute.
	 *
	 * @param TestCompanionPluginName Companion plugin name. Refreshes all plugins if empty.
	 * @return True once discovery registers at least one parent. Errored, with a reason, when a run or
	 *         discovery is already in flight or when nothing registers.
	 */
	// Exported: ModularTestRunnerUITests's automation tests call this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API UAsyncFunctionResultBool* RefreshTests(const FString& TestCompanionPluginName);

	/**
	 * Return UModularTestSuite's UClass and the list of UFunctions subclasses are meant to override.
	 *
	 * @return The UClass for UModularTestSuite and its overridable methods.
	 */
	// Exported: ModularTestAIContext (ModularTestRunnerUI module) calls this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API FModularTestFrameworkClassApi GetModularTestSuiteApi();

	/**
	 * Return UModularTest's UClass and the list of UFunctions subclasses are meant to override.
	 *
	 * @return The UClass for UModularTest and its overridable methods.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static FModularTestFrameworkClassApi GetModularTestApi();

	/**
	 * Get UMTFE2ETest's UClass and overridable UFunctions.
	 *
	 * UMTFE2ETest is the base for end-to-end multi-process tests.
	 *
	 * Override the `_E2E` variants (RunTest_E2E, Setup_E2E, etc.), not the base
	 * Setup/RunTest/Teardown.
	 *
	 * Use GetE2ETestApi() for UMTFE2ETest subclasses, GetModularTestApi() otherwise.
	 * 
	 * @return The UClass for UMTFE2ETest and its overridable methods.
	 *         The returned list will include both the `_E2E` variants and the inherited base
	 *         methods.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static FModularTestFrameworkClassApi GetE2ETestApi();

	/**
	 * Resolve any loaded UModularTest/UModularTestSuite-derived class by name and return its
	 * reflected API - Engine, a game project, or any other project, with no compile-time dependency
	 * on the caller's module.
	 *
	 * @param ClassPathOrName Full path (/Script/Module.ClassName) or short name, with or without
	 *                        the U/A type prefix.
	 * @return The resolved class's API. Class is null (with a raised script error) if not found,
	 *         ambiguous, or not a UModularTest/UModularTestSuite subclass.
	 */
	// Exported: ModularTestRunnerUITests's automation tests call this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API FModularTestFrameworkClassApi GetTestClassApi(const FString& ClassPathOrName);

	/**
	 * Scaffold a new Python UModularTest subclass targeting an existing suite. Writes a stub
	 * file only - the caller fills in the test body afterward via normal file edits.
	 *
	 * @param TestCompanionPluginName Companion plugin the new test's file is written into.
	 * @param SuiteClassPathOrName Existing suite class (see GetTestClassApi) the new test targets.
	 * @param NewTestClassName New test's class name. Must be a valid identifier and must not
	 *                          already resolve to any loaded class.
	 * @param DisplayName Optional. Empty means no override is generated (the framework already
	 *                     defaults GetDisplayName() to the class name).
	 * @return The created file's absolute path, or empty on any failure (see RaiseScriptError).
	 */
	// Exported: ModularTestRunnerUITests's automation tests call this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API FString CreateTest(const FString& TestCompanionPluginName, const FString& SuiteClassPathOrName, const FString& NewTestClassName, const FString& DisplayName);

	/**
	 * Scaffold a new Python UModularTestSuite subclass in an existing test-companion plugin. Writes
	 * a stub file only - no test is created alongside it.
	 *
	 * @param TestCompanionPluginName Companion plugin the new suite's file is written into.
	 * @param NewSuiteClassName New suite's class name. Must be a valid identifier and must not
	 *                           already resolve to any loaded class.
	 * @param DisplayName Optional. Empty means no override is generated (the framework already
	 *                     defaults GetDisplayName() to the class name).
	 * @return The created file's absolute path, or empty on any failure (see RaiseScriptError).
	 */
	// Exported: ModularTestRunnerUITests's automation tests call this directly, bypassing MinimalAPI.
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API FString CreateTestSuite(const FString& TestCompanionPluginName, const FString& NewSuiteClassName, const FString& DisplayName);

	/**
	 * Report what this host is doing right now, without reading the log.
	 *
	 * Serviced on the game thread, so it reports a run that is not progressing, not one whose game thread
	 * is blocked. Counting registered entries sweeps every automation test, so read it when a run looks
	 * stuck rather than in a tight loop.
	 *
	 * @return The current run state, mostly empty when nothing is running.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "ModularTestFramework")
	static MODULARTESTTOOLSET_API FModularTestFrameworkRunState GetRunState();

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
};
