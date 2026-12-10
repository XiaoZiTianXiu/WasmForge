// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Misc/AutomationEvent.h"
#include "Misc/AutomationTest.h"
#include "MTFTestContext.h"
#include "ModularTestSuite.generated.h"

/**
 * Abstract base for test suite lifecycle. Override Setup/TeardownTestSuite for world
 * management; their IsXComplete companions return false to wait for async work.
 */
UCLASS(Abstract, Blueprintable, BlueprintType, MinimalAPI)
class UModularTestSuite : public UObject
{
	GENERATED_BODY()

public:
	MODULARTESTFRAMEWORK_API void SetTestConfigOwner(const FString& Owner);

	UFUNCTION(BlueprintPure, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FString GetTestConfigOwner() const;

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API void SetupTestSuite();

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool IsSetupTestSuiteComplete();

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API void TeardownTestSuite();

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool IsTeardownTestSuiteComplete();

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FText GetDisplayName() const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API UWorld* GetTestWorld() const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API float GetPhaseTimeout() const;

	/** When false, tests in this suite are skipped by unselected sweeps (-ModularTest.Run=<plugin> and -ModularTest.RunAll).
	 *  A matching -ModularTest.Filter=<name> or a positively-matching -TagFilter= expression still runs them. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool ShouldRunByDefault() const;

	/** Suite-level default read by UModularTest::ShouldFailOnIgnoreListedErrors. When false, Error logs in the
	 *  project's automation ignore-list stop failing a test and follow SuppressedLogEventBehavior instead
	 *  (other categories and ensures/checks still fail). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool ShouldFailOnIgnoreListedErrors() const;

	/** Bitflags this suite is designed for. Default: UE::MTF::All (process-agnostic).
	 *  Override with a specific subset to restrict. Framework intersects with the running
	 *  process's contexts at dispatch; empty intersection skips with context-mismatch. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API EMTFTestContext GetSupportedContexts() const;

	/** When true, the runner rebuilds the env between every It instead of sharing it across the suite. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool ShouldRecycleEnvBetweenTests() const;

	/** Extra cmdline args appended to the server worker spawn. Default empty.
	 *  Override to inject role-specific flags. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FString GetExtraServerCmdlineArgs() const;

	/** Extra cmdline args appended to client worker spawn. Default empty. ClientIndex
	 *  lets multi-client topologies vary per-client. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FString GetExtraClientCmdlineArgs(int32 ClientIndex) const;

	/** Identifies the worker configuration this suite needs. Pool slots are tagged with
	 *  this guid; TryClaim rejects mismatches. Default null guid hits the default pool. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FGuid GetWorkerConfigurationGuid() const;

	/** One-line live diagnostic for the phase currently in flight; empty means nothing to report. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FString GetLiveStatusText() const;

	MODULARTESTFRAMEWORK_API virtual bool AreWorkerCompanionsPending() const;

	/** Called by the runner before each test's Setup phase. Override to take
	 *  per-test snapshots or start per-test capture (e.g. leak detection). */
	MODULARTESTFRAMEWORK_API virtual void OnBeforeTest(class UModularTest* Test);

	/** Called by the runner after each test's Teardown phase but before result
	 *  collection. Override to drain captures and attribute errors to the test. */
	MODULARTESTFRAMEWORK_API virtual void OnAfterTest(class UModularTest* Test);

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API void AddError(const FString& Message);

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API void AddWarning(const FString& Message);

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API void AddMessage(const FString& Message);

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool HasErrors() const;

	MODULARTESTFRAMEWORK_API const FAutomationTestExecutionInfo& GetExecutionInfo() const;
	MODULARTESTFRAMEWORK_API void ClearDiagnostics();

	// bFromFailure separates a broken prerequisite (setup failed - dependents must surface loudly) from a by-design skip (backend capability, opt-out - permanently quiet).
	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API void SetShouldSkipTests(bool bSkip, const FString& Reason, bool bFromFailure = false);

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool ShouldSkipTests() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API bool IsSkipFromFailure() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Test Suite")
	MODULARTESTFRAMEWORK_API FString GetSkipReason() const;

	//~ Begin UObject interface
	MODULARTESTFRAMEWORK_API virtual void PostInitProperties() override;
	//~ End UObject interface

private:
	// Eagerly constructed in PostInitProperties so delegating AddError/AddWarning calls
	// never race with lazy init.
	TUniquePtr<class FMTFAutomationShim> Shim;

	bool bShouldSkip = false;
	bool bSkipFromFailure = false;
	FString SkipReason;
	FString TestConfigOwner;
};

/**
 * Creates a fully initialized transient game world (InitializeActorsForPlay + BeginPlay).
 * Tests that need an isolated world with no pre-existing state use this suite.
 */
UCLASS(MinimalAPI)
class UTransientWorldTestSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	MODULARTESTFRAMEWORK_API virtual void SetupTestSuite_Implementation() override;
	MODULARTESTFRAMEWORK_API virtual void TeardownTestSuite_Implementation() override;
	MODULARTESTFRAMEWORK_API virtual UWorld* GetTestWorld_Implementation() const override;

private:
	UPROPERTY()
	TObjectPtr<UWorld> TransientWorld;
};

/** Suite for tests that need the editor world. Supports Editor only; non-editor processes
 *  are rejected by the framework filter, so tests use GEditor without further gating. */
UCLASS(MinimalAPI)
class UEditorTestSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	MODULARTESTFRAMEWORK_API virtual EMTFTestContext GetSupportedContexts_Implementation() const override;
};

/**
 * No-op suite. Inherits GetTestWorld which returns the engine's current play world.
 * Default suite for all tests that don't override GetTestSuite().
 */
UCLASS(MinimalAPI)
class UDefaultModularTestSuite : public UModularTestSuite
{
	GENERATED_BODY()
};
