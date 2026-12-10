// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "UObject/Object.h"
#include "Templates/SubclassOf.h"
#include "Templates/UniquePtr.h"
#include "Misc/AutomationEvent.h"
#include "Misc/AutomationTest.h"
#include "ModularTestConfig.h"
#include "ModularTestSuite.h"
#include "MTFReport.h"
#include "MTFTestContext.h"
#include "ModularTest.generated.h"

class IModularTestResolvedPluginHandle;

namespace UE::MTF::E2E { class FMTFE2EWarmPool; }

/**
 * Abstract base for plugin test cases. Subclass in C++, Blueprint, or Python.
 * Phases dispatch in order Setup -> RunTest -> Teardown; each has a polling
 * companion (IsXComplete) returning false to wait for async work. Test passes
 * if zero AddError calls are made.
 */
UCLASS(Abstract, Blueprintable, BlueprintType, MinimalAPI)
class UModularTest : public UObject
{
	GENERATED_BODY()

public:
	/** Return true to skip with OutReason; runs no phases. Default: false. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool ShouldSkip(FString& OutReason) const;

	/** Timeout in seconds for each phase (Setup, RunTest, Teardown). Default: 30s. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API float GetPhaseTimeout() const;

	/** Human-readable name in results. Defaults to class name. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API FText GetDisplayName() const;

	/** Suite class that manages lifecycle for this test's bucket.
	 *  Default: UDefaultModularTestSuite (returns engine's game world). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API TSubclassOf<UModularTestSuite> GetTestSuite() const;

	/** Tags in Epic bracket format (e.g. "[Smoke][MustPass]"). PascalCase, no spaces inside names.
	 *  Mirrored into FAutomation at registration so Tags.ini, Session Frontend, -TagFilter cmdline
	 *  and CI tag filtering all apply. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API FString GetTags() const;

	/** Bitflags this test needs. Default: None (wildcard; runs on any compatible suite).
	 *  Set specific bits to constrain (e.g. Server for dedicated-server-only). Framework
	 *  intersects with the suite's supported contexts at dispatch and skips on no overlap. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API EMTFTestContext GetRequiredContext() const;

	/** False excludes from bare -ModularTest.RunAll; explicit -Run / -Tags still pick it up.
	 *  Default: true. Bare RunAll requires both this and the suite's ShouldRunByDefault. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool ShouldRunByDefault() const;

	/** When false, Error logs in the project's automation ignore-list stop failing this test and follow SuppressedLogEventBehavior instead (other categories and ensures/checks still fail). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool ShouldFailOnIgnoreListedErrors() const;

	/** Names to instantiate one test per. Each yields "DisplayName/ParamName". Default: empty. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API TArray<FName> GetParameterNames() const;

	/** Set by the scheduler when parameterizing. Call GetParameterName() in RunTest. */
	MODULARTESTFRAMEWORK_API void SetParameterName(FName InName);
	MODULARTESTFRAMEWORK_API FName GetParameterName() const;

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API void Setup(UModularTestSuite* Suite);

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool IsSetupComplete();

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API void RunTest(UModularTestSuite* Suite);

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool IsTestComplete();

	/** Cleanup. Unregister FTSTicker handles, async delegates, engine hooks — they live
	 *  on FTSCoreTicker and fire into subsequent tests otherwise. Use CreateWeakLambda. */
	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API void Teardown(UModularTestSuite* Suite);

	UFUNCTION(BlueprintNativeEvent, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool IsTeardownComplete();

	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool HasErrors() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool HasFatalFailure() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool IsExpectedFailure() const;

	MODULARTESTFRAMEWORK_API const FString& GetExpectedFailureReason() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API bool IsSkipRequested() const;

	MODULARTESTFRAMEWORK_API const FString& GetSkipReason() const;

	/** Records an error. Test fails on any unexpected error. AddExpectedError patterns
	 *  drop matching errors at add-time and tally for HasMetExpectedErrors. */
	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AddError(const FString& Message);

	/** Adds a warning. Warnings never fail the test, but a passed test with any warnings reports the warn outcome. */
	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AddWarning(const FString& Message);

	/** Internal capture sink for suppressed/ambient log records; records without AddWarning's tally mutation. */
	MODULARTESTFRAMEWORK_API void AddCapturedRecord(const FString& MatchText, const FString& RecordText, bool bAsError);

	/** Adds a diagnostic message. Does NOT affect pass/fail. */
	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AddMessage(const FString& Message);

	/** Mark this test as expected to fail. If it fails, reports as [XFAIL] (not a suite failure). */
	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API void MarkExpectedFailure(const FString& Reason);

	/** Ask for this run of the test to report Skipped instead of a result. Errors recorded before or
	 *  after still fail the test - a skip must not mask failures. Ignored from the suite lifecycle
	 *  phases; the suite's SetShouldSkipTests owns skipping a whole bucket. */
	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API void MarkSkipped(const FString& Reason);

	/** Register an expected error pattern. Errors matching are dropped at AddError time
	 *  (not recorded, not counted as failures). Occurrence tallies feed HasMetExpectedErrors.
	 *  @param Pattern       Substring to match against error messages.
	 *  @param Occurrences   >0 = exact count required.
	 *                       0 = must appear at least once.
	 *                       <0 = suppress matching errors, no count requirement. */
	UFUNCTION(BlueprintCallable, Category = "Modular Test")
	MODULARTESTFRAMEWORK_API void AddExpectedError(const FString& Pattern, int32 Occurrences = 0);

	/** True when an AddExpectedError pattern covers this message. Thread-safe: reads MTF's mirror of the patterns. */
	MODULARTESTFRAMEWORK_API bool IsExpectedErrorMessage(const FString& Message) const;

	/** True if any recorded error doesn't match an expected pattern. Run BEFORE HasMetExpectedErrors. */
	MODULARTESTFRAMEWORK_API bool HasUnexpectedErrors();

	/** Verifies all expected patterns hit their required counts; adds a diagnostic error
	 *  per unmet pattern. Run AFTER HasUnexpectedErrors — diagnostics embed the pattern. */
	MODULARTESTFRAMEWORK_API bool HasMetExpectedErrors();

	MODULARTESTFRAMEWORK_API void SetPluginName(const FString& InPluginName);
	MODULARTESTFRAMEWORK_API const FString& GetPluginName() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertTrue(const FString& What, bool Condition);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertFalse(const FString& What, bool Condition);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertIsValid(const FString& What, const UObject* Object);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertEqual_Int(const FString& What, int32 Actual, int32 Expected);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertEqual_Float(const FString& What, float Actual, float Expected, float Tolerance = 1.e-4f);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertEqual_Name(const FString& What, FName Actual, FName Expected);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertEqual_String(const FString& What, const FString& Actual, const FString& Expected);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertNull(const FString& What, const UObject* Object);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertGreaterThan_Int(const FString& What, int32 Actual, int32 Threshold);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertLessThan_Int(const FString& What, int32 Actual, int32 Threshold);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertGreaterThan_Float(const FString& What, float Actual, float Threshold, float Tolerance = 1.e-4f);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void AssertLessThan_Float(const FString& What, float Actual, float Threshold, float Tolerance = 1.e-4f);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireTrue(const FString& What, bool Condition);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireFalse(const FString& What, bool Condition);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireIsValid(const FString& What, const UObject* Object);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireNull(const FString& What, const UObject* Object);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireEqual_Int(const FString& What, int32 Actual, int32 Expected);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireEqual_Float(const FString& What, float Actual, float Expected, float Tolerance = 1.e-4f);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireEqual_Name(const FString& What, FName Actual, FName Expected);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Assertions")
	MODULARTESTFRAMEWORK_API void RequireEqual_String(const FString& What, const FString& Actual, const FString& Expected);

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Telemetry")
	MODULARTESTFRAMEWORK_API void AddTelemetryData(const FString& DataPoint, double Measurement, const FString& Context = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "Modular Test|Telemetry")
	MODULARTESTFRAMEWORK_API void AddAnalyticsItem(const FString& Item);

	MODULARTESTFRAMEWORK_API const FAutomationTestExecutionInfo& GetExecutionInfo() const;

	MODULARTESTFRAMEWORK_API void ClearDiagnostics();

	MODULARTESTFRAMEWORK_API virtual void PostInitProperties() override;

private:
	friend class FModularTestExecutor;

	FString PluginName;
	FName ParameterName;

	// Eagerly constructed in PostInitProperties so background-thread writes (e.g. from
	// FErrorLogCapture) never race with lazy init. Executor swaps in a named shim at dispatch.
	TUniquePtr<class FMTFAutomationShim> Shim;

	bool bFatalFailure = false;
	bool bExpectedFailure = false;
	FString ExpectedFailureReason;
	bool bSkipRequested = false;
	FString SkipReason;
};

// Embeds __FILE__:__LINE__ into the What string for assertion diagnostics.
#define TEST_LOC(What) FString::Printf(TEXT("%ls [%ls:%d]"), What, ANSI_TO_TCHAR(__FILE__), __LINE__)

#define TEST_ASSERT_TRUE(What, Cond)                     do { ::UE::MTF::Report::AssertTrue              (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Cond)); } while(0)
#define TEST_ASSERT_FALSE(What, Cond)                    do { ::UE::MTF::Report::AssertFalse             (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Cond)); } while(0)
#define TEST_ASSERT_VALID(What, Obj)                     do { ::UE::MTF::Report::AssertIsValid           (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Obj));  } while(0)
#define TEST_ASSERT_NULL(What, Obj)                      do { ::UE::MTF::Report::AssertNull              (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Obj));  } while(0)
#define TEST_ASSERT_EQUAL_INT(What, Actual, Expected)    do { ::UE::MTF::Report::AssertEqual_Int         (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected)); } while(0)
#define TEST_ASSERT_EQUAL_FLOAT(What, Actual, Expected)  do { ::UE::MTF::Report::AssertEqual_Float       (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected)); } while(0)
#define TEST_ASSERT_EQUAL_NAME(What, Actual, Expected)   do { ::UE::MTF::Report::AssertEqual_Name        (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected)); } while(0)
#define TEST_ASSERT_EQUAL_STRING(What, Actual, Expected) do { ::UE::MTF::Report::AssertEqual_String      (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected)); } while(0)
#define TEST_ASSERT_GT_INT(What, Actual, Threshold)      do { ::UE::MTF::Report::AssertGreaterThan_Int   (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Threshold)); } while(0)
#define TEST_ASSERT_LT_INT(What, Actual, Threshold)      do { ::UE::MTF::Report::AssertLessThan_Int      (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Threshold)); } while(0)
#define TEST_ASSERT_GT_FLOAT(What, Actual, Threshold)    do { ::UE::MTF::Report::AssertGreaterThan_Float (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Threshold)); } while(0)
#define TEST_ASSERT_LT_FLOAT(What, Actual, Threshold)    do { ::UE::MTF::Report::AssertLessThan_Float    (ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Threshold)); } while(0)

// Capture the condition once: CA_ASSUME re-expands its argument, so a build-once expression in Cond (an MTF_OP RunInline, a unique static) must not be instantiated a second time.
#define TEST_REQUIRE_TRUE(What, Cond) \
	do { const bool bMtfRequireCond = !!(Cond); if (!::UE::MTF::Report::RequireTrue(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), bMtfRequireCond)) { return; } CA_ASSUME(bMtfRequireCond); } while(0)

#define TEST_REQUIRE_FALSE(What, Cond) \
	do { const bool bMtfRequireCond = !!(Cond); if (!::UE::MTF::Report::RequireFalse(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), bMtfRequireCond)) { return; } CA_ASSUME(!bMtfRequireCond); } while(0)

#define TEST_REQUIRE_VALID(What, Obj) \
	do { const UObject* MtfRequireObj = (Obj); if (!::UE::MTF::Report::RequireIsValid(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), MtfRequireObj)) { return; } CA_ASSUME(MtfRequireObj != nullptr); } while(0)

#define TEST_REQUIRE_NULL(What, Obj) \
	do { const UObject* MtfRequireObj = (Obj); if (!::UE::MTF::Report::RequireNull(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), MtfRequireObj)) { return; } CA_ASSUME(MtfRequireObj == nullptr); } while(0)

#define TEST_REQUIRE_EQUAL_INT(What, Actual, Expected) \
	do { if (!::UE::MTF::Report::RequireEqual_Int(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected))) { return; } } while(0)

#define TEST_REQUIRE_EQUAL_FLOAT(What, Actual, Expected) \
	do { if (!::UE::MTF::Report::RequireEqual_Float(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected))) { return; } } while(0)

#define TEST_REQUIRE_EQUAL_NAME(What, Actual, Expected) \
	do { if (!::UE::MTF::Report::RequireEqual_Name(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected))) { return; } } while(0)

#define TEST_REQUIRE_EQUAL_STRING(What, Actual, Expected) \
	do { if (!::UE::MTF::Report::RequireEqual_String(ANSI_TO_TCHAR(__FILE__), __LINE__, (What), (Actual), (Expected))) { return; } } while(0)

// Variadic so lambda predicates with comma-separated captures (e.g. [A, B, C]{ ... }) are absorbed as one argument.
#define TEST_REQUIRE_TICK_UNTIL(Label, ...) \
	do { if (!Env()->TickUntil((Label), __VA_ARGS__)) { RequireTrue(FString::Printf(TEXT("Timeout: %ls"), *TEST_LOC(Label)), false); return; } } while(0)

// One TEXT name is the op identity AND the wait label (MTF_OP carries it; TickUntilInline derives the label).
#define TEST_REQUIRE_TICK_UNTIL_INLINE(Label, Role, ...) \
	do { if (!Env()->TickUntilInline((Role), MTF_OP(Label), __VA_ARGS__)) { RequireTrue(FString::Printf(TEXT("Timeout: %ls"), *TEST_LOC(Label)), false); return; } } while(0)

#define TEST_REQUIRE_TICK_UNTIL_INLINE_OPTS(Label, Opts, Role, ...) \
	do { if (!Env()->TickUntilInline((Opts), (Role), MTF_OP(Label), __VA_ARGS__)) { RequireTrue(FString::Printf(TEXT("Timeout: %ls"), *TEST_LOC(Label)), false); return; } } while(0)

// Same shape as TEST_REQUIRE_* but for free helpers: takes TestPtr explicitly, returns false on failure.
#define MTF_REQUIRE_TRUE(TestPtr, What, Cond) \
	do { const bool bMtfRequireCond = !!(Cond); (TestPtr)->RequireTrue(TEST_LOC(What), bMtfRequireCond); if ((TestPtr)->HasFatalFailure()) { return false; } CA_ASSUME(bMtfRequireCond); } while(0)

#define MTF_REQUIRE_FALSE(TestPtr, What, Cond) \
	do { const bool bMtfRequireCond = !!(Cond); (TestPtr)->RequireFalse(TEST_LOC(What), bMtfRequireCond); if ((TestPtr)->HasFatalFailure()) { return false; } CA_ASSUME(!bMtfRequireCond); } while(0)

#define MTF_REQUIRE_VALID(TestPtr, What, Obj) \
	do { const UObject* MtfRequireObj = (Obj); (TestPtr)->RequireIsValid(TEST_LOC(What), MtfRequireObj); if ((TestPtr)->HasFatalFailure()) { return false; } CA_ASSUME(MtfRequireObj != nullptr); } while(0)

#define MTF_REQUIRE_EQUAL_INT(TestPtr, What, Actual, Expected) \
	do { (TestPtr)->RequireEqual_Int(TEST_LOC(What), Actual, Expected); if ((TestPtr)->HasFatalFailure()) { return false; } } while(0)

#define MTF_REQUIRE_TICK_UNTIL(EnvPtr, TestPtr, Label, ...) \
	do { if (!(EnvPtr)->TickUntil((Label), __VA_ARGS__)) { (TestPtr)->RequireTrue(FString::Printf(TEXT("Timeout: %ls"), *TEST_LOC(Label)), false); return false; } } while(0)

#define MTF_REQUIRE_TICK_UNTIL_INLINE(EnvPtr, TestPtr, Label, Role, ...) \
	do { if (!(EnvPtr)->TickUntilInline((Role), MTF_OP(Label), __VA_ARGS__)) { (TestPtr)->RequireTrue(FString::Printf(TEXT("Timeout: %ls"), *TEST_LOC(Label)), false); return false; } } while(0)

namespace UE::MTF
{
	// Set by FModularTestRunner::LoadTestCompanions after MountExplicitlyLoadedPlugin succeeds.
	// Read by MTFWorkerLaunchStrategy + the warm pool to mirror the same set into workers.
	MODULARTESTFRAMEWORK_API void SetActiveTestCompanionPlugins(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> Plugins);
	MODULARTESTFRAMEWORK_API void AddActiveTestCompanionPlugins(const TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Plugins);

	MODULARTESTFRAMEWORK_API void ClearActiveTestCompanionPlugins();

	MODULARTESTFRAMEWORK_API TArray<FModularTestUnresolvedPluginRef> GetActiveTestCompanionPlugins();

	MODULARTESTFRAMEWORK_API TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> GetActiveTestCompanionPluginHandles();

	MODULARTESTFRAMEWORK_API TArray<FModularTestUnresolvedPluginRef> GetUnresolvedPluginNames(const TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Plugins);
	MODULARTESTFRAMEWORK_API TArray<FString> GetResolvedPluginNames(const TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Plugins);
}

namespace UE::MTF::Private
{
	MODULARTESTFRAMEWORK_API UModularTest* GetActiveMTFTest();

	class FMTFCurrentTestScope
	{
	public:
		MODULARTESTFRAMEWORK_API explicit FMTFCurrentTestScope(UModularTest* InTest);
		MODULARTESTFRAMEWORK_API ~FMTFCurrentTestScope();

		FMTFCurrentTestScope(const FMTFCurrentTestScope&) = delete;
		FMTFCurrentTestScope& operator=(const FMTFCurrentTestScope&) = delete;

	private:
		UModularTest* Test = nullptr;
		UModularTest* Prev = nullptr;
	};
}

class FModularTestFrameworkModule : public IModuleInterface
{
public:
	FModularTestFrameworkModule();
	virtual ~FModularTestFrameworkModule() override;

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// Pool lives for the module's lifetime. nullptr until EnsurePool runs.
	static MODULARTESTFRAMEWORK_API UE::MTF::E2E::FMTFE2EWarmPool* GetPool();

	static MODULARTESTFRAMEWORK_API UE::MTF::E2E::FMTFE2EWarmPool* EnsurePool();

private:
	static TUniquePtr<UE::MTF::E2E::FMTFE2EWarmPool> Pool;
};

