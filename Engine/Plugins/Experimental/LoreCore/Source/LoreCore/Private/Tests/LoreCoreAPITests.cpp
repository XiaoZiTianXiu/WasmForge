// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreCoreAPI.h"
#include "LoreEventsTest.h"
#include "Async/Async.h"
#include "Async/Future.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * RunSync, RunAsync, FoldEvent and the call states live entirely in LoreCoreAPI.cpp, so there is no
 * header to include for them. Re-declaring them here is what lets this translation unit link
 * against those definitions.
 */
namespace LoreCore::Private
{
	FLoreResult RunSync(
		const FLoreGlobalArgs& Globals,
		TFunctionRef<int32(const lore_global_args_t*, lore_event_callback_config_t)> Invoke,
		const FLoreEventCallbackConfig& Callback);

	TFuture<FLoreResult> RunAsync(
		const FLoreGlobalArgs& Globals,
		TUniqueFunction<void(const lore_global_args_t*, lore_event_callback_config_t)> Invoke,
		FLoreEventCallbackConfig Callback,
		ELoreCompletionThread CompletionThread);

	void FoldEvent(const FLoreEventView& Event, FLoreResult& Result, ELoreFoldChannels Channels);

	FLoreResult FailSync(FString Error);

	TFuture<FLoreResult> FailAsync(FString Error, ELoreCompletionThread CompletionThread);

	extern const TCHAR* const LibraryUnavailableError;
}

namespace
{
	/** Delivers one synthetic event the way Lore would: through func, with func's own context. */
	void DriveEvent(const lore_event_callback_config_t& Config, const lore_event_t& Event)
	{
		Config.func(&Event, Config.user_context);
	}

	/** What a handler observed, so a test can assert on order rather than just on counts. */
	struct FObserved
	{
		TArray<lore_event_id_t> Tags;
		TArray<uint64> Contexts;
	};

	/**
	 * Records every event into Observed, which it captures by reference: the recorder is safe for as
	 * long as the block holding Observed is. The blocking driver cannot outlast it. Every async block
	 * using this either delivers its whole stream inside Invoke or joins its driver before the scope
	 * ends, which is what keeps it true there too.
	 */
	auto MakeRecorder(FObserved& Observed)
	{
		return [&Observed](FLoreEventView Event, uint64 UserContext)
		{
			Observed.Tags.Add(Event.GetTag());
			Observed.Contexts.Add(UserContext);
		};
	}

	/** How many entries landed across every text channel, so "and nowhere else" is one assertion. */
	int32 TotalChannelEntries(const FLoreResult& Result)
	{
		return Result.Trace.Num() + Result.Debug.Num() + Result.Messages.Num()
			+ Result.Warnings.Num() + Result.Errors.Num();
	}

	/** Renders every text channel, so a failure names where an entry went instead. */
	FString DescribeChannels(const FLoreResult& Result)
	{
		return FString::Printf(TEXT("Trace=[%s] Debug=[%s] Messages=[%s] Warnings=[%s] Errors=[%s]"),
			*FString::Join(Result.Trace, TEXT(",")),
			*FString::Join(Result.Debug, TEXT(",")),
			*FString::Join(Result.Messages, TEXT(",")),
			*FString::Join(Result.Warnings, TEXT(",")),
			*FString::Join(Result.Errors, TEXT(",")));
	}

	/** Waits with a bound, so a future that never resolves fails a test instead of hanging the run. */
	bool WaitForLoreResult(const TFuture<FLoreResult>& Future)
	{
		return Future.WaitFor(FTimespan::FromSeconds(5.0));
	}

	/**
	 * Waits, with the same bound, for the last reference to whatever Sentinel watches to be dropped.
	 *
	 * There is no point to synchronise on instead: the state is released on the completion thread, so
	 * neither a resolved future nor a joined worker says it has happened yet.
	 */
	bool WaitForRelease(const TWeakPtr<int32>& Sentinel)
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;

		while (Sentinel.IsValid())
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				return false;
			}

			FPlatformProcess::Sleep(0.001f);
		}

		return true;
	}

	/**
	 * Delivers one event off the calling thread, the way Lore does.
	 *
	 * Both parameters by value: the config is a POD and a synthetic event's spans point into the
	 * process-lifetime arena in LoreEventsTest.cpp, so a copy is safe to hand to another thread.
	 * Falls back to the calling thread where the platform has no threads to run it on, which costs
	 * the concurrency but not the assertions -- they are ordered around the call either way.
	 */
	TFuture<void> DriveEventFromWorker(lore_event_callback_config_t Config, lore_event_t Event)
	{
		return Async(EAsyncExecution::Thread, [Config, Event] { DriveEvent(Config, Event); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreFoldEventTest,
	"LoreCore.LoreFoldEvent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreFoldEventTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;
	using LoreCore::Private::FoldEvent;

	const FString Message = TEXT("Sync started");

	// Each level lands in exactly one channel. The member pointer is what lets the expectation be a
	// table rather than six near-identical blocks, and the total pins "and nowhere else".
	{
		const struct
		{
			lore_log_level_t       Level;
			TArray<FString> FLoreResult::* Channel;
			const TCHAR*           What;
		}
		LevelCases[] = {
			{ LORE_LOG_LEVEL_NONE,  &FLoreResult::Messages, TEXT("NONE") },
			{ LORE_LOG_LEVEL_TRACE, &FLoreResult::Trace,    TEXT("TRACE") },
			{ LORE_LOG_LEVEL_DEBUG, &FLoreResult::Debug,    TEXT("DEBUG") },
			{ LORE_LOG_LEVEL_INFO,  &FLoreResult::Messages, TEXT("INFO") },
			{ LORE_LOG_LEVEL_WARN,  &FLoreResult::Warnings, TEXT("WARN") },
			{ LORE_LOG_LEVEL_ERROR, &FLoreResult::Errors,   TEXT("ERROR") },
		};

		for (const auto& Case : LevelCases)
		{
			const lore_event_t LogEvent = MakeLogEvent(Case.Level, Message);

			FLoreResult Result;
			FoldEvent(FLoreEventView(LogEvent), Result, ELoreFoldChannels::All);

			TestEqual(FString::Printf(TEXT("A %s log folds into its own channel"), Case.What),
				Result.*Case.Channel, TArray<FString>{ Message });
			TestEqual(FString::Printf(TEXT("A %s log folds nowhere else -- %s"),
					Case.What, *DescribeChannels(Result)),
				TotalChannelEntries(Result), 1);
		}
	}

	// An ERROR event carries its own text rather than a log level, and folds to Errors.
	{
		const FString      ErrorInner = TEXT("repository is locked");
		const lore_event_t ErrorEvent = MakeErrorEvent(3, ErrorInner);

		FLoreResult Result;
		FoldEvent(FLoreEventView(ErrorEvent), Result, ELoreFoldChannels::All);

		TestEqual(TEXT("An ERROR event folds its inner message into Errors"),
			Result.Errors, TArray<FString>{ ErrorInner });
		TestEqual(TEXT("An ERROR event folds nowhere else"), TotalChannelEntries(Result), 1);
	}

	// COMPLETE carries the status, and only the status: IsSuccess() also wants END, which the fold
	// deliberately leaves to the dispatch layer.
	{
		const lore_event_t SuccessEvent = MakeCompleteEvent(0);

		FLoreResult Result;
		FoldEvent(FLoreEventView(SuccessEvent), Result, ELoreFoldChannels::All);

		TestEqual(TEXT("A COMPLETE of zero folds to a zero status"), Result.StatusCode, 0);
		TestFalse(TEXT("Folding COMPLETE does not claim END arrived"), Result.bEndEventDelivered);
		TestFalse(TEXT("A folded COMPLETE of zero is not yet a success"), Result.IsSuccess());
		TestEqual(TEXT("A COMPLETE folds no text"), TotalChannelEntries(Result), 0);
	}

	{
		const lore_event_t FailureEvent = MakeCompleteEvent(7);

		FLoreResult Result;
		FoldEvent(FLoreEventView(FailureEvent), Result, ELoreFoldChannels::All);

		TestEqual(TEXT("A COMPLETE of seven folds to a status of seven"), Result.StatusCode, 7);
		TestFalse(TEXT("A COMPLETE of seven is not a success"), Result.IsSuccess());
	}

	// END is a lifetime signal, so the fold ignores it entirely -- including bEndEventDelivered.
	{
		const lore_event_t EndEvent = MakeEndEvent();

		FLoreResult Result;
		FoldEvent(FLoreEventView(EndEvent), Result, ELoreFoldChannels::All);

		TestEqual(TEXT("END folds no text"), TotalChannelEntries(Result), 0);
		TestEqual(TEXT("END leaves the status at its unset default"), Result.StatusCode, MAX_int32);
		TestFalse(TEXT("END is not recorded by the fold"), Result.bEndEventDelivered);
	}

	// An operation-specific event is the handler's business, not the fold's.
	{
		const lore_event_t LockEvent =
			MakeLockFileQueryEvent(FLoreBranchId(), TEXT("Content/Map.umap"), TEXT("owner"), 1ull);

		FLoreResult Result;
		FoldEvent(FLoreEventView(LockEvent), Result, ELoreFoldChannels::All);

		TestEqual(TEXT("A lock-query event folds no text"), TotalChannelEntries(Result), 0);
		TestEqual(TEXT("A lock-query event leaves the status untouched"), Result.StatusCode, MAX_int32);
	}

	// A whole stream accumulates in arrival order with nothing lost, across every channel at once.
	{
		const lore_event_t First  = MakeLogEvent(LORE_LOG_LEVEL_INFO,  TEXT("one"));
		const lore_event_t Second = MakeLogEvent(LORE_LOG_LEVEL_WARN,  TEXT("two"));
		const lore_event_t Third  = MakeLogEvent(LORE_LOG_LEVEL_TRACE, TEXT("three"));
		const lore_event_t Fourth = MakeErrorEvent(1, TEXT("four"));
		const lore_event_t Fifth  = MakeLogEvent(LORE_LOG_LEVEL_INFO,  TEXT("five"));
		const lore_event_t Sixth  = MakeLogEvent(LORE_LOG_LEVEL_DEBUG, TEXT("six"));
		const lore_event_t Seventh = MakeLogEvent(LORE_LOG_LEVEL_ERROR, TEXT("seven"));
		const lore_event_t Eighth = MakeLockFileQueryBeginEvent(2ull);
		const lore_event_t Ninth  = MakeCompleteEvent(0);
		const lore_event_t Tenth  = MakeEndEvent();

		const lore_event_t* Stream[] = {
			&First, &Second, &Third, &Fourth, &Fifth, &Sixth, &Seventh, &Eighth, &Ninth, &Tenth };

		FLoreResult Result;
		for (const lore_event_t* Event : Stream)
		{
			FoldEvent(FLoreEventView(*Event), Result, ELoreFoldChannels::All);
		}

		TestEqual(TEXT("Repeated INFO logs accumulate in arrival order"),
			Result.Messages, TArray<FString>{ TEXT("one"), TEXT("five") });
		TestEqual(TEXT("A WARN log accumulates alongside them"),
			Result.Warnings, TArray<FString>{ TEXT("two") });
		TestEqual(TEXT("A TRACE log accumulates alongside them"),
			Result.Trace, TArray<FString>{ TEXT("three") });
		TestEqual(TEXT("A DEBUG log accumulates alongside them"),
			Result.Debug, TArray<FString>{ TEXT("six") });
		TestEqual(TEXT("An ERROR event and an ERROR log share Errors, in arrival order"),
			Result.Errors, TArray<FString>{ TEXT("four"), TEXT("seven") });
		TestEqual(TEXT("Ten mixed events lose nothing"), TotalChannelEntries(Result), 7);
		TestEqual(TEXT("The stream's COMPLETE still folds its status"), Result.StatusCode, 0);
	}

	// Folding appends; it never clears what a previous fold -- or the caller -- put there.
	{
		FLoreResult Result;
		Result.Errors.Add(TEXT("already here"));

		const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, Message);
		FoldEvent(FLoreEventView(LogEvent), Result, ELoreFoldChannels::All);

		TestEqual(TEXT("Folding does not clear a previously accumulated entry"),
			Result.Errors, TArray<FString>{ TEXT("already here") });
		TestEqual(TEXT("Folding still appends its own entry"),
			Result.Messages, TArray<FString>{ Message });
	}

	// None is the default every caller gets: no text at all, but still a usable status.
	{
		const lore_log_level_t EveryLevel[] = {
			LORE_LOG_LEVEL_NONE,
			LORE_LOG_LEVEL_TRACE,
			LORE_LOG_LEVEL_DEBUG,
			LORE_LOG_LEVEL_INFO,
			LORE_LOG_LEVEL_WARN,
			LORE_LOG_LEVEL_ERROR };

		FLoreResult Result;
		for (const lore_log_level_t Level : EveryLevel)
		{
			const lore_event_t LogEvent = MakeLogEvent(Level, Message);
			FoldEvent(FLoreEventView(LogEvent), Result, ELoreFoldChannels::None);
		}

		const lore_event_t ErrorEvent = MakeErrorEvent(1, TEXT("dropped too"));
		FoldEvent(FLoreEventView(ErrorEvent), Result, ELoreFoldChannels::None);

		TestEqual(FString::Printf(TEXT("None accumulates no text -- %s"), *DescribeChannels(Result)),
			TotalChannelEntries(Result), 0);

		const lore_event_t FailureEvent = MakeCompleteEvent(7);
		FoldEvent(FLoreEventView(FailureEvent), Result, ELoreFoldChannels::None);

		TestEqual(TEXT("None still folds the status, which is not a channel"), Result.StatusCode, 7);
	}

	// A single-bit mask keeps exactly its own channel.
	{
		const lore_event_t ErrorLog   = MakeLogEvent(LORE_LOG_LEVEL_ERROR, TEXT("error log"));
		const lore_event_t WarnLog    = MakeLogEvent(LORE_LOG_LEVEL_WARN,  TEXT("warn log"));
		const lore_event_t InfoLog    = MakeLogEvent(LORE_LOG_LEVEL_INFO,  TEXT("info log"));
		const lore_event_t ErrorEvent = MakeErrorEvent(1, TEXT("error event"));

		FLoreResult Result;
		FoldEvent(FLoreEventView(ErrorLog),   Result, ELoreFoldChannels::Errors);
		FoldEvent(FLoreEventView(WarnLog),    Result, ELoreFoldChannels::Errors);
		FoldEvent(FLoreEventView(InfoLog),    Result, ELoreFoldChannels::Errors);
		FoldEvent(FLoreEventView(ErrorEvent), Result, ELoreFoldChannels::Errors);

		TestEqual(TEXT("An Errors-only mask keeps both an ERROR log and an ERROR event"),
			Result.Errors, TArray<FString>{ TEXT("error log"), TEXT("error event") });
		TestEqual(FString::Printf(TEXT("An Errors-only mask drops every other channel -- %s"),
				*DescribeChannels(Result)),
			TotalChannelEntries(Result), 2);
	}

	// A two-bit mask keeps both of its channels and no others.
	{
		const lore_event_t TraceLog = MakeLogEvent(LORE_LOG_LEVEL_TRACE, TEXT("trace log"));
		const lore_event_t DebugLog = MakeLogEvent(LORE_LOG_LEVEL_DEBUG, TEXT("debug log"));
		const lore_event_t InfoLog  = MakeLogEvent(LORE_LOG_LEVEL_INFO,  TEXT("info log"));

		const ELoreFoldChannels Mask = ELoreFoldChannels::Trace | ELoreFoldChannels::Debug;

		FLoreResult Result;
		FoldEvent(FLoreEventView(TraceLog), Result, Mask);
		FoldEvent(FLoreEventView(DebugLog), Result, Mask);
		FoldEvent(FLoreEventView(InfoLog),  Result, Mask);

		TestEqual(TEXT("A Trace|Debug mask keeps the trace log"),
			Result.Trace, TArray<FString>{ TEXT("trace log") });
		TestEqual(TEXT("A Trace|Debug mask keeps the debug log"),
			Result.Debug, TArray<FString>{ TEXT("debug log") });
		TestEqual(FString::Printf(TEXT("A Trace|Debug mask drops Messages -- %s"),
				*DescribeChannels(Result)),
			TotalChannelEntries(Result), 2);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreRunSyncTest,
	"LoreCore.LoreRunSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreRunSyncTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	// The missing-END case below trips an ensure, and one ensure is not one error line: it emits the
	// condition, the message, "=== Handled ensure: ===", "Stack:", blank separators and a line per
	// callstack frame, each as its own error. Anything left undeclared fails the test, so the noise
	// has to be declared alongside the message. Same shape as FLoreIdConstructionTest.
	//
	// Every occurrence count is -1 -- "ignore any number, including none" -- rather than 0, which
	// would require at least one. ensureMsgf gates on a per-call-site bGEnsureHasExecuted flag, so
	// it fires once per process: a second run of this test in the same editor session emits nothing
	// and a required occurrence would fail it.
	AddExpectedErrorPlain(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("without emitting END"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("^\\s*$"), EAutomationExpectedErrorFlags::Contains, -1);

	const FString LogMessage = TEXT("Sync started");

	const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, LogMessage);
	const lore_event_t ErrorEvent = MakeErrorEvent(3, TEXT("repository is locked"));
	const lore_event_t SuccessEvent = MakeCompleteEvent(0);
	const lore_event_t FailureEvent = MakeCompleteEvent(7);
	const lore_event_t EndEvent = MakeEndEvent();

	FLoreGlobalArgs Globals;
	Globals.SetRepositoryPath(TEXT("D:/Repository"));

	// A COMPLETE of zero with an END behind it is the shape of a successful operation,
	// and every event reaches the handler in arrival order rather than the driver swallowing the
	// standard ones it reads for itself.
	{
		FObserved Observed;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&LogEvent, &ErrorEvent, &SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, LogEvent);
				DriveEvent(Config, ErrorEvent);
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				return 0;
			},
			MakeRecorder(Observed));

		const TArray<lore_event_id_t> Expected{
			LORE_EVENT_LOG, LORE_EVENT_ERROR, LORE_EVENT_COMPLETE, LORE_EVENT_END };

		TestEqual(TEXT("The handler saw all four events in arrival order"), Observed.Tags, Expected);
		TestTrue(TEXT("A COMPLETE of zero followed by END is a success"), Result.IsSuccess());
		TestEqual(TEXT("A COMPLETE of zero sets the status to zero"), Result.StatusCode, 0);
		TestTrue(TEXT("END is recorded on the result, not only delivered to the handler"),
			Result.bEndEventDelivered);

		// A bare lambda folds nothing, so a caller reading only the status pays for no FString it
		// will not read. The LOG and the ERROR above both reached the handler regardless.
		TestEqual(FString::Printf(TEXT("A default config accumulates no text -- %s"),
				*DescribeChannels(Result)),
			TotalChannelEntries(Result), 0);
	}

	// Asking for the channels is what fills them, and it costs the handler nothing: the same four
	// events still arrive, in the same order.
	{
		FObserved Observed;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&LogEvent, &ErrorEvent, &SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, LogEvent);
				DriveEvent(Config, ErrorEvent);
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				return 0;
			},
			FLoreEventCallbackConfig(MakeRecorder(Observed), 0, ELoreFoldChannels::All));

		const TArray<lore_event_id_t> Expected{
			LORE_EVENT_LOG, LORE_EVENT_ERROR, LORE_EVENT_COMPLETE, LORE_EVENT_END };

		TestEqual(TEXT("Folding does not stop the handler seeing every event in arrival order"),
			Observed.Tags, Expected);
		TestEqual(TEXT("The driver folds an INFO log into Messages"),
			Result.Messages, TArray<FString>{ LogMessage });
		TestEqual(TEXT("The driver folds an ERROR event into Errors"),
			Result.Errors, TArray<FString>{ TEXT("repository is locked") });
		TestEqual(FString::Printf(TEXT("The driver folds nowhere else -- %s"),
				*DescribeChannels(Result)),
			TotalChannelEntries(Result), 2);
		TestTrue(TEXT("Folding leaves the outcome unchanged"), Result.IsSuccess());
	}

	// The caller's uint64 is forwarded verbatim, even though the native context channel is carrying
	// the state pointer.
	{
		FObserved Observed;
		uint64 NativeContext = 0;
		bool bHasFunc = false;

		LoreCore::Private::RunSync(Globals,
			[&SuccessEvent, &EndEvent, &NativeContext, &bHasFunc](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				NativeContext = Config.user_context;
				bHasFunc = Config.func != nullptr;

				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				return 0;
			},
			FLoreEventCallbackConfig(MakeRecorder(Observed), 0xDEADBEEFCAFEull));

		// TestNotEqual has no integer overload, hence TestTrue on the comparison.
		TestTrue(TEXT("The native config carries a callback function"), bHasFunc);
		TestTrue(TEXT("The native user_context carries the state address, not the caller's value"),
			NativeContext != 0xDEADBEEFCAFEull);

		for (const uint64 Context : Observed.Contexts)
		{
			TestEqual(TEXT("The handler received the caller's uint64 unchanged"),
				Context, 0xDEADBEEFCAFEull);
		}
	}

	// A non-zero return means the call might have failed, so it outranks a COMPLETE that says success.
	{
		FObserved Observed;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				return 7;
			},
			MakeRecorder(Observed));

		TestFalse(TEXT("A non-zero return fails the call regardless of a successful COMPLETE"),
			Result.IsSuccess());
		TestEqual(TEXT("A non-zero return becomes the status"), Result.StatusCode, 7);
	}

	// A COMPLETE of seven is a failed operation, which the driver reports without inventing a code.
	{
		FObserved Observed;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&FailureEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, FailureEvent);
				DriveEvent(Config, EndEvent);
				return 0;
			},
			MakeRecorder(Observed));

		TestFalse(TEXT("A COMPLETE of seven is not a success"), Result.IsSuccess());
		TestEqual(TEXT("A COMPLETE of seven sets the status to seven"), Result.StatusCode, 7);
	}

	// Every event reaches the handler before RunSync returns.
	{
		FObserved Observed;
		int32 SeenInsideInvoke = -1;

		LoreCore::Private::RunSync(Globals,
			[&LogEvent, &SuccessEvent, &EndEvent, &Observed, &SeenInsideInvoke](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, LogEvent);
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);

				SeenInsideInvoke = Observed.Tags.Num();
				return 0;
			},
			MakeRecorder(Observed));

		TestEqual(TEXT("All three events had reached the handler before RunSync returned"),
			SeenInsideInvoke, 3);
	}

	// A null event is ignored rather than dereferenced.
	{
		FObserved Observed;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				Config.func(nullptr, Config.user_context);

				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				return 0;
			},
			MakeRecorder(Observed));

		TestEqual(TEXT("A null event is dropped without reaching the handler"), Observed.Tags.Num(), 2);
		TestTrue(TEXT("A null event does not stop the rest of the stream being collected"),
			Result.IsSuccess());
	}

	// Two calls in flight share no state.
	{
		FObserved Outer;
		FObserved Inner;

		const FLoreResult OuterResult = LoreCore::Private::RunSync(Globals,
			[&](const lore_global_args_t*, lore_event_callback_config_t OuterConfig)
			{
				DriveEvent(OuterConfig, LogEvent);

				const FLoreResult InnerResult = LoreCore::Private::RunSync(Globals,
					[&FailureEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t InnerConfig)
					{
						DriveEvent(InnerConfig, FailureEvent);
						DriveEvent(InnerConfig, EndEvent);
						return 0;
					},
					FLoreEventCallbackConfig(MakeRecorder(Inner), 2ull));

				TestEqual(TEXT("The inner call reports its own status"), InnerResult.StatusCode, 7);

				DriveEvent(OuterConfig, SuccessEvent);
				DriveEvent(OuterConfig, EndEvent);
				return 0;
			},
			FLoreEventCallbackConfig(MakeRecorder(Outer), 1ull));

		TestEqual(TEXT("The outer call's status is untouched by the inner call"),
			OuterResult.StatusCode, 0);
		TestEqual(TEXT("The outer handler saw only its own three events"), Outer.Tags.Num(), 3);
		TestEqual(TEXT("The inner handler saw only its own two events"), Inner.Tags.Num(), 2);

		for (const uint64 Context : Outer.Contexts)
		{
			TestEqual(TEXT("The outer handler saw only its own uint64"), Context, 1ull);
		}
		for (const uint64 Context : Inner.Contexts)
		{
			TestEqual(TEXT("The inner handler saw only its own uint64"), Context, 2ull);
		}
	}

	// The duration covers the native call. Asserted one-sided on purpose: Sleep may oversleep by
	// any amount on a loaded machine, so an upper bound would be the flaky half of the check.
	{
		FObserved Observed;
		const float SleepSeconds = 0.05f;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&SuccessEvent, &EndEvent, SleepSeconds](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				FPlatformProcess::Sleep(SleepSeconds);

				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				return 0;
			},
			MakeRecorder(Observed));

		TestTrue(TEXT("The duration is timed rather than left at its default"),
			Result.DurationSeconds > 0.0);
		TestTrue(TEXT("The duration covers an Invoke that slept a known interval"),
			Result.DurationSeconds >= 0.04);
	}

	// A stream that never terminates is a library-contract violation, so it reports itself. The
	// ensure noise is declared at the top of this test.
	{
		FObserved Observed;

		const FLoreResult Result = LoreCore::Private::RunSync(Globals,
			[&SuccessEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, SuccessEvent);
				return 0;
			},
			MakeRecorder(Observed));

		TestEqual(TEXT("A missing END still leaves the status COMPLETE reported"), Result.StatusCode, 0);
		TestFalse(TEXT("A missing END is recorded as such"), Result.bEndEventDelivered);
		TestFalse(TEXT("A truncated stream is not a success even though COMPLETE said zero"),
			Result.IsSuccess());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreRunAsyncTest,
	"LoreCore.LoreRunAsync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreRunAsyncTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	// The repeated-END case below trips an ensure, which emits a spread of error lines rather than
	// one. Declared for the same reasons, and with the same -1 counts, as FLoreRunSyncTest.
	AddExpectedErrorPlain(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("second END"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("^\\s*$"), EAutomationExpectedErrorFlags::Contains, -1);

	const FString LogMessage = TEXT("Async started");

	// Built up front, before any worker exists: MakeLogEvent and friends append to an arena a worker
	// may already be reading through an event it was handed.
	const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, LogMessage);
	const lore_event_t ErrorEvent = MakeErrorEvent(3, TEXT("repository is locked"));
	const lore_event_t SuccessEvent = MakeCompleteEvent(0);
	const lore_event_t FailureEvent = MakeCompleteEvent(7);
	const lore_event_t EndEvent = MakeEndEvent();

	FLoreGlobalArgs Globals;
	Globals.SetRepositoryPath(TEXT("D:/Repository"));

	// There is deliberately no "a non-zero return outranks COMPLETE" case here: the native
	// lore_*_async() functions return void, so COMPLETE is the only outcome channel this driver has.

	// A COMPLETE of zero with an END behind it resolves the future with the same result the blocking
	// driver would have returned, and every event still reaches the handler in arrival order.
	{
		FObserved Observed;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&LogEvent, &SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, LogEvent);
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
			},
			MakeRecorder(Observed),
			ELoreCompletionThread::WorkerThread);

		if (TestTrue(TEXT("END resolves the future"), WaitForLoreResult(Future)))
		{
			const FLoreResult& Result = Future.Get();

			const TArray<lore_event_id_t> Expected{
				LORE_EVENT_LOG, LORE_EVENT_COMPLETE, LORE_EVENT_END };

			TestEqual(TEXT("The handler saw all three events in arrival order"), Observed.Tags, Expected);
			TestTrue(TEXT("A COMPLETE of zero followed by END is a success"), Result.IsSuccess());
			TestEqual(TEXT("A COMPLETE of zero sets the status to zero"), Result.StatusCode, 0);
			TestTrue(TEXT("END is recorded on the result, not only delivered to the handler"),
				Result.bEndEventDelivered);

			// A bare lambda folds nothing, so a caller reading only the status pays for no FString it
			// will not read. The LOG above reached the handler regardless.
			TestEqual(FString::Printf(TEXT("A default config accumulates no text -- %s"),
					*DescribeChannels(Result)),
				TotalChannelEntries(Result), 0);
		}
	}

	// The future stays unresolved until END arrives, however long after the call that started it,
	// and whichever thread delivers it.
	{
		FObserved Observed;
		lore_event_callback_config_t SavedConfig = {};

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&LogEvent, &SuccessEvent, &SavedConfig](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				SavedConfig = Config;

				DriveEvent(Config, LogEvent);
				DriveEvent(Config, SuccessEvent);
			},
			MakeRecorder(Observed),
			ELoreCompletionThread::WorkerThread);

		TestFalse(TEXT("A COMPLETE without an END leaves the future unresolved"), Future.IsReady());
		TestFalse(TEXT("Waiting on it times out rather than returning a result"),
			Future.WaitFor(FTimespan::Zero()));

		TFuture<void> Driver = DriveEventFromWorker(SavedConfig, EndEvent);

		if (TestTrue(TEXT("An END delivered after the call returned resolves the future"),
			WaitForLoreResult(Future)))
		{
			TestTrue(TEXT("A late END still carries the outcome COMPLETE reported"),
				Future.Get().IsSuccess());
		}

		Driver.Wait();
	}

	// The handler owns its captures, so they outlive the frame that built it: this is what the
	// owning config exists for. Those same captures then report the release, on the path where END
	// arrives on a worker after the entry point has returned.
	{
		TSharedPtr<int32> Payload = MakeShared<int32>(0);
		const TWeakPtr<int32> Sentinel = Payload;
		int32 DeliveredWithLivePayload = 0;
		lore_event_callback_config_t SavedConfig = {};

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SavedConfig](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				SavedConfig = Config;
			},
			[Payload, &DeliveredWithLivePayload](FLoreEventView, uint64)
			{
				if (Payload.IsValid())
				{
					++DeliveredWithLivePayload;
				}
			},
			ELoreCompletionThread::WorkerThread);

		// The handler's copy is the only owner from here on, so a borrowed capture would already be
		// dangling when the events below arrive, and the sentinel reports on nothing but the state.
		Payload.Reset();

		TFuture<void> Driver = DriveEventFromWorker(SavedConfig, SuccessEvent);
		Driver.Wait();

		Driver = DriveEventFromWorker(SavedConfig, EndEvent);

		if (TestTrue(TEXT("The late stream resolves the future"), WaitForLoreResult(Future)))
		{
			TestEqual(TEXT("Both events reached the handler with its captured payload alive"),
				DeliveredWithLivePayload, 2);
		}

		Driver.Wait();

		// Waited for rather than asserted outright: the worker that delivered END only queues the
		// completion, and the state goes with it once that has run, so neither the resolved future
		// above nor the joined driver here pins the release down to a moment already past.
		TestTrue(TEXT("The state is gone once the completion has run"), WaitForRelease(Sentinel));
	}

	// The same release on the other path. Here the whole stream runs inside Invoke, so END arrives on
	// the calling thread -- and the state still outlives the entry point, because the completion it
	// queues from in there runs elsewhere. Asserted through the handler's own capture, which the state
	// owns.
	{
		TSharedPtr<int32> Payload = MakeShared<int32>(0);
		const TWeakPtr<int32> Sentinel = Payload;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
			},
			[Payload](FLoreEventView, uint64) {},
			ELoreCompletionThread::WorkerThread);

		// Ours and the handler's are the only two references, so dropping ours leaves the sentinel
		// reporting on nothing but whether the state let go of the handler.
		Payload.Reset();

		TestTrue(TEXT("Letting go of the state does not cost the result"),
			WaitForLoreResult(Future) && Future.Get().IsSuccess());
		TestTrue(TEXT("The state and the handler it owns are gone once the completion has run"),
			WaitForRelease(Sentinel));
	}

	// The default completion hops onto a UE background worker before the promise is set. Both halves
	// of that matter: a continuation runs the instant the promise is fulfilled, so fulfilling it where
	// END arrived would run caller code on a Lore worker thread, inside the library's own call stack,
	// where lore.h documents that blocking stalls other in-flight calls.
	{
		lore_event_callback_config_t SavedConfig = {};
		uint32 EndThreadId = 0;
		uint32 ContinuationThreadId = 0;
		bool bContinuedOnGameThread = true;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SavedConfig](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				SavedConfig = Config;
			},
			[&EndThreadId](FLoreEventView Event, uint64)
			{
				if (Event.AsEnd())
				{
					EndThreadId = FPlatformTLS::GetCurrentThreadId();
				}
			},
			ELoreCompletionThread::WorkerThread);

		// Attached before END is driven, which is the whole of what makes this measure the hop: a
		// continuation on a future that has already resolved runs inline on the thread attaching it,
		// and would report this one.
		TFuture<FLoreResult> Continued = Future.Next(
			[&ContinuationThreadId, &bContinuedOnGameThread](FLoreResult Result)
			{
				ContinuationThreadId = FPlatformTLS::GetCurrentThreadId();
				bContinuedOnGameThread = IsInGameThread();

				return MoveTemp(Result);
			});

		TFuture<void> Driver = DriveEventFromWorker(SavedConfig, EndEvent);
		Driver.Wait();

		if (TestTrue(TEXT("The continuation runs"), WaitForLoreResult(Continued)))
		{
			TestTrue(TEXT("A hopped completion still carries the result"), Continued.Get().bEndEventDelivered);
			TestFalse(TEXT("The continuation does not run on the game thread"), bContinuedOnGameThread);
			TestNotEqual(TEXT("The continuation does not run on the thread that delivered END"),
				ContinuationThreadId, EndThreadId);
		}
	}

	// A second END delivered while the entry point is still on the stack is refused: RunAsync holds a
	// reference of its own until it returns, so the extra END finds a live state, the completion latch
	// turns it away, and it reaches the handler like any other event. That window is the whole of what
	// the latch can cover -- once RunAsync has returned the first END frees the state, and a second one
	// after that is a use-after-free no latch inside it can see. The ensure noise is declared at the
	// top of this test.
	{
		FObserved Observed;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
				DriveEvent(Config, EndEvent);
			},
			MakeRecorder(Observed),
			ELoreCompletionThread::WorkerThread);

		const TArray<lore_event_id_t> Expected{
			LORE_EVENT_COMPLETE, LORE_EVENT_END, LORE_EVENT_END };

		TestEqual(TEXT("Both ENDs reach the handler; only completion is latched"),
			Observed.Tags, Expected);
		TestTrue(TEXT("A repeated END leaves the first one's result standing"),
			WaitForLoreResult(Future) && Future.Get().IsSuccess());
	}

	// The caller's uint64 is forwarded verbatim, even though the native context channel is carrying
	// the state pointer.
	{
		FObserved Observed;
		uint64 NativeContext = 0;
		bool bHasFunc = false;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SuccessEvent, &EndEvent, &NativeContext, &bHasFunc](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				NativeContext = Config.user_context;
				bHasFunc = Config.func != nullptr;

				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
			},
			FLoreEventCallbackConfig(MakeRecorder(Observed), 0xDEADBEEFCAFEull),
			ELoreCompletionThread::WorkerThread);

		if (TestTrue(TEXT("The stream resolves the future"), WaitForLoreResult(Future)))
		{
			// TestNotEqual has no integer overload, hence TestTrue on the comparison.
			TestTrue(TEXT("The native config carries a callback function"), bHasFunc);
			TestTrue(TEXT("The native user_context carries the state address, not the caller's value"),
				NativeContext != 0xDEADBEEFCAFEull);

			for (const uint64 Context : Observed.Contexts)
			{
				TestEqual(TEXT("The handler received the caller's uint64 unchanged"),
					Context, 0xDEADBEEFCAFEull);
			}
		}
	}

	// A null event is ignored rather than dereferenced.
	{
		FObserved Observed;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SuccessEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				Config.func(nullptr, Config.user_context);

				DriveEvent(Config, SuccessEvent);
				DriveEvent(Config, EndEvent);
			},
			MakeRecorder(Observed),
			ELoreCompletionThread::WorkerThread);

		if (TestTrue(TEXT("The stream resolves the future"), WaitForLoreResult(Future)))
		{
			TestEqual(TEXT("A null event is dropped without reaching the handler"),
				Observed.Tags.Num(), 2);
			TestTrue(TEXT("A null event does not stop the rest of the stream being collected"),
				Future.Get().IsSuccess());
		}
	}

	// Two calls in flight, completing on threads of their own, share no state.
	{
		FObserved First;
		FObserved Second;
		lore_event_callback_config_t FirstConfig = {};
		lore_event_callback_config_t SecondConfig = {};

		TFuture<FLoreResult> FirstFuture = LoreCore::Private::RunAsync(Globals,
			[&FirstConfig](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				FirstConfig = Config;
			},
			FLoreEventCallbackConfig(MakeRecorder(First), 1ull),
			ELoreCompletionThread::WorkerThread);

		TFuture<FLoreResult> SecondFuture = LoreCore::Private::RunAsync(Globals,
			[&SecondConfig](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				SecondConfig = Config;
			},
			FLoreEventCallbackConfig(MakeRecorder(Second), 2ull),
			ELoreCompletionThread::WorkerThread);

		TFuture<void> FirstDriver = DriveEventFromWorker(FirstConfig, SuccessEvent);
		TFuture<void> SecondDriver = DriveEventFromWorker(SecondConfig, FailureEvent);
		FirstDriver.Wait();
		SecondDriver.Wait();

		FirstDriver = DriveEventFromWorker(FirstConfig, EndEvent);
		SecondDriver = DriveEventFromWorker(SecondConfig, EndEvent);

		// Both waited on before either is judged, so one call failing to resolve does not hide
		// whether the other did.
		const bool bFirstResolved = TestTrue(TEXT("The first call resolves"), WaitForLoreResult(FirstFuture));
		const bool bSecondResolved = TestTrue(TEXT("The second call resolves"), WaitForLoreResult(SecondFuture));

		if (bFirstResolved && bSecondResolved)
		{
			TestEqual(TEXT("The first call reports its own status"), FirstFuture.Get().StatusCode, 0);
			TestEqual(TEXT("The second call reports its own status"), SecondFuture.Get().StatusCode, 7);
			TestEqual(TEXT("The first handler saw only its own two events"), First.Tags.Num(), 2);
			TestEqual(TEXT("The second handler saw only its own two events"), Second.Tags.Num(), 2);

			for (const uint64 Context : First.Contexts)
			{
				TestEqual(TEXT("The first handler saw only its own uint64"), Context, 1ull);
			}
			for (const uint64 Context : Second.Contexts)
			{
				TestEqual(TEXT("The second handler saw only its own uint64"), Context, 2ull);
			}
		}

		FirstDriver.Wait();
		SecondDriver.Wait();
	}

	// Asking for the channels is what fills them, exactly as on the blocking driver.
	{
		FObserved Observed;

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&LogEvent, &ErrorEvent, &FailureEvent, &EndEvent](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				DriveEvent(Config, LogEvent);
				DriveEvent(Config, ErrorEvent);
				DriveEvent(Config, FailureEvent);
				DriveEvent(Config, EndEvent);
			},
			FLoreEventCallbackConfig(MakeRecorder(Observed), 0, ELoreFoldChannels::All),
			ELoreCompletionThread::WorkerThread);

		if (TestTrue(TEXT("The stream resolves the future"), WaitForLoreResult(Future)))
		{
			const FLoreResult& Result = Future.Get();

			TestEqual(TEXT("The driver folds an INFO log into Messages"),
				Result.Messages, TArray<FString>{ LogMessage });
			TestEqual(TEXT("The driver folds an ERROR event into Errors"),
				Result.Errors, TArray<FString>{ TEXT("repository is locked") });
			TestEqual(FString::Printf(TEXT("The driver folds nowhere else -- %s"),
					*DescribeChannels(Result)),
				TotalChannelEntries(Result), 2);
			TestEqual(TEXT("A COMPLETE of seven sets the status to seven"), Result.StatusCode, 7);
			TestFalse(TEXT("A COMPLETE of seven is not a success"), Result.IsSuccess());
		}
	}

	// The duration is timed from the start of the call, not around the non-blocking entry point, so
	// the wait below sits after Invoke has returned -- where a duration measured the way the
	// blocking driver measures its own would see nothing at all.
	// One-sided for the same reason as the blocking driver's: Sleep may oversleep by any amount.
	{
		FObserved Observed;
		const float SleepSeconds = 0.05f;
		lore_event_callback_config_t SavedConfig = {};

		TFuture<FLoreResult> Future = LoreCore::Private::RunAsync(Globals,
			[&SavedConfig](const lore_global_args_t*, lore_event_callback_config_t Config)
			{
				SavedConfig = Config;
			},
			MakeRecorder(Observed),
			ELoreCompletionThread::WorkerThread);

		FPlatformProcess::Sleep(SleepSeconds);

		DriveEventFromWorker(SavedConfig, SuccessEvent).Wait();
		TFuture<void> Driver = DriveEventFromWorker(SavedConfig, EndEvent);

		if (TestTrue(TEXT("The stream resolves the future"), WaitForLoreResult(Future)))
		{
			const FLoreResult& Result = Future.Get();

			TestTrue(TEXT("The duration is timed rather than left at its default"),
				Result.DurationSeconds > 0.0);
			TestTrue(TEXT("The duration covers the interval after the entry point returned"),
				Result.DurationSeconds >= 0.04);
		}

		Driver.Wait();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreTerminalFailureTest,
	"LoreCore.LoreTerminalFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreTerminalFailureTest::RunTest(const FString& Parameters)
{
	using LoreCore::Private::FailAsync;
	using LoreCore::Private::FailSync;
	using LoreCore::Private::LibraryUnavailableError;

	// The shape of a precondition the caller failed before there was a call to make.
	const FString PreconditionError = TEXT("Precondition not fulfilled.");


	// A call that never reached Lore has its error to report and nothing else: no status, because no
	// COMPLETE arrived to carry one, and no END, because there was no stream.
	{
		const FLoreResult Result = FailSync(PreconditionError);

		TestFalse(TEXT("A terminal failure is not a success"), Result.IsSuccess());
		TestEqual(TEXT("A terminal failure reports the error it was given"),
			Result.Errors, TArray<FString>{ PreconditionError });
		TestEqual(TEXT("A terminal failure sets no status"), Result.StatusCode, MAX_int32);
		TestFalse(TEXT("A terminal failure claims no END"), Result.bEndEventDelivered);
		TestTrue(TEXT("A call that never ran took no time"), Result.DurationSeconds == 0.0);
	}

	// The asynchronous route resolves once.
	{
		int32 ContinuationRuns = 0;

		TFuture<FLoreResult> Future = FailAsync(PreconditionError, ELoreCompletionThread::WorkerThread);

		TFuture<FLoreResult> Continued = Future.Next(
			[&ContinuationRuns](FLoreResult Result)
			{
				++ContinuationRuns;

				return MoveTemp(Result);
			});

		if (TestTrue(TEXT("A terminal failure resolves the future"), WaitForLoreResult(Continued)))
		{
			const FLoreResult& Result = Continued.Get();

			TestFalse(TEXT("The resolved failure is not a success"), Result.IsSuccess());
			TestEqual(TEXT("The resolved failure carries the error it was given"),
				Result.Errors, TArray<FString>{ PreconditionError });
			TestEqual(TEXT("The resolved failure invents no status"), Result.StatusCode, MAX_int32);
			TestFalse(TEXT("The resolved failure claims no END"), Result.bEndEventDelivered);
			TestEqual(TEXT("The future resolved exactly once"), ContinuationRuns, 1);
		}
	}

	// The library-unavailable failure travels the same route, so an asynchronous shim needs no
	// fallback of its own either.
	{
		TFuture<FLoreResult> Future = FailAsync(LibraryUnavailableError, ELoreCompletionThread::WorkerThread);

		if (TestTrue(TEXT("A library-unavailable failure resolves the future"),
			WaitForLoreResult(Future)))
		{
			const FLoreResult& Result = Future.Get();

			TestEqual(TEXT("The asynchronous route carries the same shared text"),
				Result.Errors, TArray<FString>{ FString(LibraryUnavailableError) });
			TestFalse(TEXT("A resolved library-unavailable failure is not a success"),
				Result.IsSuccess());
		}
	}

	// Everything the terminal path carries is let go of once it has resolved. The sentinel rides in a
	// continuation the future's own state owns, and MarkComplete() destroys that continuation as soon
	// as it has run, so the release reports on the state rather than on this scope ending.
	{
		TSharedPtr<int32> Payload = MakeShared<int32>(0);
		const TWeakPtr<int32> Sentinel = Payload;

		TFuture<FLoreResult> Future = FailAsync(PreconditionError, ELoreCompletionThread::WorkerThread);

		TFuture<FLoreResult> Continued = Future.Next(
			[Payload](FLoreResult Result)
			{
				return MoveTemp(Result);
			});

		// The continuation's copy is the only owner from here on, so the sentinel reports on nothing
		// but whether the terminal path let go.
		Payload.Reset();

		TestTrue(TEXT("The terminal failure resolves"), WaitForLoreResult(Continued));
		TestTrue(TEXT("Nothing the terminal failure carried outlives it"), WaitForRelease(Sentinel));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
