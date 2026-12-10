// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTest.h"
#include "ModularTestLog.h"
#include "MTFScopedSuspendErrorCapture.h"
#include "Logging/LogVerbosity.h"
#include "Misc/TransactionallySafeCriticalSection.h"
#include <atomic>

/** Rollout ratchet for capture-originated records: Drop attaches nothing to tests (ensures still surface
 *  as unattributed log markers), Warn reports the warn outcome, Error fails the test. */
enum class EMTFSuppressedRecordBehavior : uint8
{
	Drop,
	Warn,
	Error,
};

/** One error captured while no test owned the capture; a None category is an ensure and carries pre-formatted text. */
struct FMTFDeferredLogRecord
{
	FName Category;
	FString Message;
};

/**
 * Output device that captures error-level (and, behind config, warning-level) log messages and routes
 * them to the currently-executing UModularTest. Thread-safe via atomics.
 *
 * Usage: create one instance, add to GLog, swap the test pointer via
 * SetCurrentTest() between tests. The same instance is shared across
 * all tests in a run. Suppressed-record escalation reads
 * [/Script/Engine.AutomationTestSettings] SuppressedLogEventBehavior (Drop default / Warn / Error).
 */
class FErrorLogCapture : public FOutputDevice
{
public:
	MODULARTESTFRAMEWORK_API FErrorLogCapture();
	MODULARTESTFRAMEWORK_API virtual ~FErrorLogCapture();

	static constexpr const TCHAR* SuspendedPrefix = TEXT("[muted:scope]");
	static constexpr const TCHAR* IgnoreListedPrefix = TEXT("[muted:ini]");

	static constexpr int32 MaxCapturedErrors = 10;
	static constexpr int32 MaxCapturedSuppressed = 25;
	static constexpr int32 MaxCapturedAmbientWarnings = 25;
	static constexpr int32 MaxDeferredRecords = 10;

	virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		if (Verbosity == ELogVerbosity::Warning && !bCaptureWarningLogs)
		{
			return;
		}

		if (Verbosity != ELogVerbosity::Error && Verbosity != ELogVerbosity::Warning)
		{
			return;
		}

		// Recording allocates and can itself log; re-entering would recurse through the shim and double-record.
		bool& bInsideCapture = InsideCaptureFlag();
		if (bInsideCapture)
		{
			return;
		}

		TGuardValue<bool> ReentrancyGuard(bInsideCapture, true);

		UModularTest* Test = CurrentTest.load(std::memory_order_acquire);
		if (!Test)
		{
			TryDeferredCapture(Message, Verbosity, Category);
			return;
		}

		// The ensure floor owns ensures; drop their own log line at either verbosity (GEnsuresAreErrors=0 emits Warning) so one never double-counts.
		if (Category == LogOutputDeviceCategory)
		{
			return;
		}

		if (FrameworkSuspendCount.load(std::memory_order_relaxed) > 0)
		{
			if (!bFrameworkDropMarkerLogged.exchange(true, std::memory_order_relaxed))
			{
				LogUnattributed(FString::Printf(TEXT("[muted:framework] first record this test: [%ls] %ls"), *Category.ToString(), Message));
			}

			return;
		}

		const FString TaggedMessage = FString::Printf(TEXT("[%ls] %ls"), *Category.ToString(), Message);

		if (TestSuspendCount.load(std::memory_order_relaxed) > 0)
		{
			RecordCaptured(Test, SuppressedCount, MaxCapturedSuppressed, TaggedMessage, FString::Printf(TEXT("%ls %ls"), SuspendedPrefix, *TaggedMessage), SuppressedCapMarker, SuppressedBehavior);
			return;
		}

		if (Verbosity == ELogVerbosity::Warning)
		{
			if (WarningIgnoredCategories.Contains(Category) || IgnoredCategories.Contains(Category))
			{
				return;
			}

			// Ambient capture has its own opt-in and its records are warnings by nature, so it ignores the escalation knob.
			RecordCaptured(Test, AmbientWarningCount, MaxCapturedAmbientWarnings, TaggedMessage, TaggedMessage, AmbientCapMarker, EMTFSuppressedRecordBehavior::Warn);
			return;
		}

		const bool bTolerant = !bFailOnIgnoreListedErrors.load(std::memory_order_relaxed);

		if (bTolerant && IgnoredCategories.Contains(Category))
		{
			RecordCaptured(Test, SuppressedCount, MaxCapturedSuppressed, TaggedMessage, FString::Printf(TEXT("%ls %ls"), IgnoreListedPrefix, *TaggedMessage), SuppressedCapMarker, SuppressedBehavior);
			return;
		}

		// Still reaches AddError so the occurrence tally advances, but must not spend the failure budget.
		if (Test->IsExpectedErrorMessage(TaggedMessage))
		{
			Test->AddError(TaggedMessage);
			return;
		}

		const int32 Count = CapturedCount.fetch_add(1, std::memory_order_relaxed);

		if (Count < MaxCapturedErrors)
		{
			Test->AddError(TaggedMessage);
		}
		else if (Count == MaxCapturedErrors)
		{
			Test->AddError(TEXT("(additional error-level log entries suppressed)"));
		}
	}

	virtual bool CanBeUsedOnMultipleThreads() const override
	{
		return true;
	}

	void SetCurrentTest(UModularTest* Test)
	{
		if (Test == nullptr)
		{
			// Reset on attach, not detach: an in-flight writer holding the old test must keep its tolerance or a droppable error records as a hard failure.
			CurrentTest.store(nullptr, std::memory_order_release);
			return;
		}

		CapturedCount.store(0, std::memory_order_relaxed);
		SuppressedCount.store(0, std::memory_order_relaxed);
		AmbientWarningCount.store(0, std::memory_order_relaxed);
		bFrameworkDropMarkerLogged.store(false, std::memory_order_relaxed);
		bFailOnIgnoreListedErrors.store(Test->ShouldFailOnIgnoreListedErrors(), std::memory_order_relaxed);

		// Release pairs with the capture paths' acquire: a writer that sees the new test also sees its reset counters and flag.
		CurrentTest.store(Test, std::memory_order_release);

		const bool bScopeLeaked = TestSuspendCount.load(std::memory_order_relaxed) != 0 || FrameworkSuspendCount.load(std::memory_order_relaxed) != 0;

		if (!bScopeLeaked)
		{
			bSuspendLeakLogged = false;
		}
		else if (!bSuspendLeakLogged)
		{
			bSuspendLeakLogged = true;
			LogUnattributed(FString::Printf(TEXT("Suspend scope still open at test start (test-owned %d, framework-owned %d); a scope leaked across a test boundary"), TestSuspendCount.load(std::memory_order_relaxed), FrameworkSuspendCount.load(std::memory_order_relaxed)));
		}
	}

	void SuspendCapture(EMTFSuppressionOwner Owner = EMTFSuppressionOwner::Test)
	{
		SuspendCountFor(Owner).fetch_add(1, std::memory_order_relaxed);
	}

	void ResumeCapture(EMTFSuppressionOwner Owner = EMTFSuppressionOwner::Test)
	{
		SuspendCountFor(Owner).fetch_sub(1, std::memory_order_relaxed);
	}

	// Suspended records bypass the shared cap: ensures fire once per site, so their text must survive.
	void HandleEnsureFailed(const ANSICHAR* Expr, const ANSICHAR* File, int32 Line, const TCHAR* Msg, const TCHAR* CombinedErrorMsg)
	{
		bool& bInsideCapture = InsideCaptureFlag();
		if (bInsideCapture)
		{
			return;
		}

		TGuardValue<bool> ReentrancyGuard(bInsideCapture, true);

		// Re-raised ensures (AutoRTFM replay, crash-report echoes) pass pre-formatted multi-line text in the raw-arg slots; records stay single-line.
		FString EnsureMessage = FString::Printf(TEXT("Ensure failed: %hs [%hs:%d] %s"), Expr, File, Line, Msg ? Msg : TEXT(""));
		EnsureMessage.ReplaceInline(TEXT("\r"), TEXT(""));
		EnsureMessage.ReplaceInline(TEXT("\n"), TEXT(" "));
		EnsureMessage.ReplaceInline(TEXT("\t"), TEXT(" "));

		UModularTest* Test = CurrentTest.load(std::memory_order_acquire);
		if (!Test)
		{
			// Buffered for a failing suite phase AND logged: the gap marker must survive even if the window is discarded.
			TryDeferredEnsureCapture(EnsureMessage);
			LogUnattributed(FString::Printf(TEXT("[muted:gap] %ls"), *EnsureMessage));
			return;
		}

		if (FrameworkSuspendCount.load(std::memory_order_relaxed) > 0)
		{
			// Framework-owned residue cannot attribute to the running test, but an ensure must never vanish.
			LogUnattributed(FString::Printf(TEXT("[muted:framework] %ls"), *EnsureMessage));
			return;
		}

		if (TestSuspendCount.load(std::memory_order_relaxed) > 0)
		{
			if (SuppressedBehavior == EMTFSuppressedRecordBehavior::Drop)
			{
				// Ensures never vanish: below the outcome threshold they still surface in the log.
				LogUnattributed(FString::Printf(TEXT("%ls %ls"), SuspendedPrefix, *EnsureMessage));
				return;
			}

			Test->AddCapturedRecord(EnsureMessage, FString::Printf(TEXT("%ls %ls"), SuspendedPrefix, *EnsureMessage), SuppressedBehavior == EMTFSuppressedRecordBehavior::Error);
			return;
		}

		Test->AddError(EnsureMessage);
	}

	// Buffers no-current-test errors (suite phases) instead of dropping them; the owner drains on
	// phase failure and replays, or discards on success, so ambient noise never fails a green phase.
	MODULARTESTFRAMEWORK_API void BeginDeferredWindow(bool bTolerateIgnoreListedErrors);
	MODULARTESTFRAMEWORK_API void DiscardDeferredWindow();
	MODULARTESTFRAMEWORK_API TArray<FMTFDeferredLogRecord> DrainDeferredWindow(int32& OutDroppedCount);

	static MODULARTESTFRAMEWORK_API void RegisterActive(FErrorLogCapture* Capture);
	static MODULARTESTFRAMEWORK_API void UnregisterActive(FErrorLogCapture* Capture);
	static MODULARTESTFRAMEWORK_API void SuspendActive(EMTFSuppressionOwner Owner);
	static MODULARTESTFRAMEWORK_API void ResumeActive(EMTFSuppressionOwner Owner);

private:
	std::atomic<int32>& SuspendCountFor(EMTFSuppressionOwner Owner)
	{
		return Owner == EMTFSuppressionOwner::Framework ? FrameworkSuspendCount : TestSuspendCount;
	}

	// Only the registered capture speaks for the run (self-test harness captures stay silent); the guard keeps its lines out of the capture itself.
	void LogUnattributed(const FString& Message)
	{
		if (GActive.load(std::memory_order_relaxed) != this)
		{
			return;
		}

		TGuardValue<bool> ReentrancyGuard(InsideCaptureFlag(), true);
		UE_LOGF(LogModularTest, Warning, "%ls", *Message);
	}

	void RecordCaptured(UModularTest* Test, std::atomic<int32>& Count, int32 Max, const FString& MatchText, const FString& RecordText, const TCHAR* CapMarker, EMTFSuppressedRecordBehavior Behavior)
	{
		if (Behavior == EMTFSuppressedRecordBehavior::Drop)
		{
			return;
		}

		const bool bAsError = Behavior == EMTFSuppressedRecordBehavior::Error;
		const int32 Current = Count.fetch_add(1, std::memory_order_relaxed);

		if (Current < Max)
		{
			Test->AddCapturedRecord(MatchText, RecordText, bAsError);
		}
		else if (Current == Max)
		{
			Test->AddCapturedRecord(CapMarker, CapMarker, bAsError);
		}
	}

	MODULARTESTFRAMEWORK_API void TryDeferredCapture(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category);
	MODULARTESTFRAMEWORK_API void TryDeferredEnsureCapture(const FString& EnsureMessage);
	void AppendDeferredRecord(const FName& Category, const TCHAR* Message);

	static constexpr const TCHAR* SuppressedCapMarker = TEXT("[muted:cap] (additional muted entries suppressed)");
	static constexpr const TCHAR* AmbientCapMarker = TEXT("(additional warning-level log entries suppressed)");
	std::atomic<UModularTest*> CurrentTest{nullptr};
	std::atomic<int32> CapturedCount{0};
	std::atomic<int32> SuppressedCount{0};
	std::atomic<int32> AmbientWarningCount{0};
	std::atomic<int32> TestSuspendCount{0};
	std::atomic<int32> FrameworkSuspendCount{0};
	std::atomic<bool> bFailOnIgnoreListedErrors{true};
	std::atomic<bool> bFrameworkDropMarkerLogged{false};
	std::atomic<bool> bDeferredWindowOpen{false};
	std::atomic<bool> bDeferredTolerant{false};
	bool bSuspendLeakLogged = false;
	FDelegateHandle EnsureFailedHandle;

	FTransactionallySafeCriticalSection DeferredLock;
	TArray<FMTFDeferredLogRecord> DeferredRecords;
	int32 DeferredDroppedCount = 0;

	// Set once in the constructor from project config; immutable after, so the capture paths read lock-free.
	bool bCaptureWarningLogs = false;
	EMTFSuppressedRecordBehavior SuppressedBehavior = EMTFSuppressedRecordBehavior::Drop;
	FName LogOutputDeviceCategory;
	TSet<FName> IgnoredCategories;
	TSet<FName> WarningIgnoredCategories;

	// Out-of-line definitions (in ModularTestErrorCapture.cpp) so framework + runner DLLs share one slot;
	// inline static would give each DLL its own copy and the suspend/register sites would never meet.
	// The reentrancy flag needs an accessor: MSVC rejects dll-exported thread_local data.
	static MODULARTESTFRAMEWORK_API std::atomic<FErrorLogCapture*> GActive;
	static MODULARTESTFRAMEWORK_API bool& InsideCaptureFlag();
};

#endif // WITH_MODULAR_TEST_RUNNER
