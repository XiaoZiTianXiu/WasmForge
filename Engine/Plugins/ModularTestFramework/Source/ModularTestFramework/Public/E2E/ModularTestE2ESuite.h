// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTestSuite.h"
#include "MTFTestContext.h"

#include "E2E/MTFEnv.h"

#include "ModularTestE2ESuite.generated.h"

class FMTFEnvBuilder;

UCLASS(MinimalAPI)
class UE2EModularTestSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	// Author-facing: resolves the env for this suite. Saves every test cpp from writing its
	// own Cast + null-check helper. Returns null if Suite is not an E2E suite or Env isn't
	// initialized yet.
	static MODULARTESTFRAMEWORK_API UMTFEnv* GetEnv(UModularTestSuite* Suite);

	UMTFEnv* GetEnv() const { return Env; }

	// Override to declare topology (RequireServer / RequireClient on the builder).
	// Must be pure builder calls: the runner also invokes this during scheduling, before Env exists.
	// ComputeBackendRequirement calls it on whatever suite instance is at hand, live or default, so what it declares must follow from the class alone and never from instance state SetupTestSuite would have set.
	// FMTFEnvBuilder is a plain C++ class (not USTRUCT), so this is a non-reflected virtual;
	// BP topology extension would need a USTRUCT adapter and is deferred.
	MODULARTESTFRAMEWORK_API virtual void DeclareTopology(FMTFEnvBuilder& Builder);

	// Every reader of this suite's topology must use this, env-rank scheduling included: the rendering skip has to match the spawned command line, and a script-declared map has to rank with the map-pinning suites or its pool travel is never batched.
	MODULARTESTFRAMEWORK_API void BuildEffectiveTopology(FMTFEnvBuilder& Builder) const;

	MODULARTESTFRAMEWORK_API virtual void SetupTestSuite_Implementation() override;
	MODULARTESTFRAMEWORK_API virtual bool IsSetupTestSuiteComplete_Implementation() override;
	MODULARTESTFRAMEWORK_API virtual void TeardownTestSuite_Implementation() override;
	MODULARTESTFRAMEWORK_API virtual bool IsTeardownTestSuiteComplete_Implementation() override;
	MODULARTESTFRAMEWORK_API virtual UWorld* GetTestWorld_Implementation() const override;
	MODULARTESTFRAMEWORK_API virtual EMTFTestContext GetSupportedContexts_Implementation() const override;
	MODULARTESTFRAMEWORK_API virtual bool ShouldFailOnIgnoreListedErrors_Implementation() const override;
	MODULARTESTFRAMEWORK_API virtual FString GetLiveStatusText_Implementation() const override;

	MODULARTESTFRAMEWORK_API virtual bool AreWorkerCompanionsPending() const override;

	MODULARTESTFRAMEWORK_API virtual void OnBeforeTest(UModularTest* Test) override;

	MODULARTESTFRAMEWORK_API virtual float GetPhaseTimeout_Implementation() const override;

	// Fires after each TickAllStagedWorlds in the InProcess backend's TickUntil loop. Override in subclasses to drive per-tick suite-side work; the framework binds this to UMTFEnv::OnPostWorldsTicked during SetupTestSuite. Default is empty.
	MODULARTESTFRAMEWORK_API virtual void OnPostWorldsTicked();

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API bool ShouldFrameworkConnectClient() const;

	// Join-In-Progress suites return how many additional clients to pre-spawn at suite init, so the first claim reuses a warm slot instead of blocking on a cold worker boot.
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API int32 GetAdditionalClientPrewarmCount() const;

	// Under MTF.SharedEnvBoundaries, adjacent suites whose resolved environment is identical skip the Reset/travel cycle between them and inherit the live world. Return false when the suite's contract depends on a fresh boundary.
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API bool AllowSharedEnvBoundary() const;

	// Script-facing topology hooks; each only adds to what DeclareTopology declared. Like DeclareTopology these must follow from the class alone: they are called on CDOs and from the Runner UI, never from instance state SetupTestSuite would have set.
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API int32 GetDeclaredClientCount() const;

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API bool RequiresClientRendering(int32 ClientIndex) const;

	// Unknown leaves the backend unpinned.
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API EMTFBackend GetDeclaredBackend() const;

	// Empty takes the map from the cmdline, content, project-settings and framework layers in turn. A declared map ranks the suite with the other map-pinning suites, so pool travel still batches.
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API FString GetDeclaredMap() const;

	// Server-authority in UE, so this reaches the server role only. Null falls through to the same layers as the map.
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test|E2E")
	MODULARTESTFRAMEWORK_API TSubclassOf<AGameModeBase> GetDeclaredGameMode() const;

protected:
	// Shared by the setup-ceiling error and the live status line so both name the roles identically.
	MODULARTESTFRAMEWORK_API FString BuildRoleStatusText() const;

	// Framework populates this during SetupTestSuite. Kept private to authors; read via GetEnv().
	// Setting it from test code would race with the backend's async init state machine.
	UPROPERTY()
	TObjectPtr<UMTFEnv> Env;

	FDelegateHandle PostWorldsTickedHandle;

	bool bSetupComplete = false;
	bool bTeardownComplete = false;

	// Used by IsSetupTestSuiteComplete to log once when backend init completes
	// (separate from full readiness, which also waits for client connection).
	bool bLoggedBackendInitComplete = false;
	double SetupStartTimeSeconds = 0.0;
	double ReadyWaitStartTimeSeconds = 0.0;
};
