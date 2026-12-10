// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreEventsTest.h"
#include "LoreEvents.h"
#include "LoreTestCommon.h"
#include "LoreTypes.h"
#include "Misc/AutomationTest.h"

#include <type_traits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/**
	 * Owns the UTF-8 bytes every synthetic event's lore_string_t fields point at.
	 */
	TArray<FLoreString> GStringArena;

	/**
	 * Byte-for-byte against independently encoded bytes.
	 */
	bool MatchesUtf8(const lore_string_t& InString, const FString& InExpected)
	{
		const FTCHARToUTF8 ExpectedUTF8(*InExpected);
		if (InString.length != StaticCast<uintptr_t>(ExpectedUTF8.Length()))
		{
			return false;
		}

		if (InString.length == 0)
		{
			return InString.string == nullptr;
		}

		return FMemory::Memcmp(InString.string, ExpectedUTF8.Get(), InString.length) == 0;
	}

	/**
	 * Takes the config by const reference, the way every operation entry point will. Passing a bare
	 * lambda to this is the conversion the constrained template constructor exists for.
	 */
	void DeliverThroughConfig(const FLoreEventCallbackConfig& Config, FLoreEventView Event)
	{
		Config.GetHandler()(Event, Config.GetUserContext());
	}

	/**
	 * Builds an async-shaped handler and returns it, so the frame that created the lambda is
	 * gone before the caller invokes it. Captured by value: this is the case FLoreEventCallback
	 * exists for, and a by-reference capture here would be a use-after-free.
	 */
	FLoreEventCallback MakeOwningCallback(TSharedRef<FString> Observed)
	{
		return [Observed](FLoreEventView Event, uint64 UserContext)
		{
			*Observed = FString::Printf(TEXT("%u:%llu"), StaticCast<uint32>(Event.GetTag()), UserContext);
		};
	}
}

namespace LoreEvents
{
	lore_event_t MakeLogEvent(lore_log_level_t InLevel, const FString& InMessage)
	{
		// The arena element owns the bytes; the event's span borrows them. Emplace_GetRef returns
		// an lvalue reference, which is what binds FLoreString's const& conversion -- converting a
		// temporary would select the deleted const&& overload and fail to compile.
		const FLoreString& Message = GStringArena.Emplace_GetRef(InMessage);

		lore_event_t LogEvent{};
		LogEvent.tag = lore_event_id_t::LORE_EVENT_LOG;
		LogEvent.log.level = InLevel;
		LogEvent.log.message = Message;
		return LogEvent;
	}

	lore_event_t MakeErrorEvent(uint32 ErrorType, const FString& InErrorInner)
	{
		// An empty FString needs no special case here: FLoreString leaves its span {nullptr, 0}.
		const FLoreString& ErrorInner = GStringArena.Emplace_GetRef(InErrorInner);

		lore_event_t ErrorEvent{};
		ErrorEvent.tag = lore_event_id_t::LORE_EVENT_ERROR;
		ErrorEvent.error.error_type = ErrorType;
		ErrorEvent.error.error_inner = ErrorInner;
		return ErrorEvent;
	}

	lore_event_t MakeCompleteEvent(int32 InStatus)
	{
		lore_event_t CompleteEvent{};
		CompleteEvent.tag = lore_event_id_t::LORE_EVENT_COMPLETE;
		CompleteEvent.complete.status = InStatus;
		return CompleteEvent;
	}

	lore_event_t MakeEndEvent()
	{
		lore_event_t EndEvent{};
		EndEvent.tag = lore_event_id_t::LORE_EVENT_END;
		return EndEvent;
	}

	lore_event_t MakeLockFileQueryBeginEvent(uint64 InCount)
	{
		// No arena entry: the begin payload is a bare count, with no borrowed strings to keep alive.
		lore_event_t LockFileQueryBeginEvent{};
		LockFileQueryBeginEvent.tag = lore_event_id_t::LORE_EVENT_LOCK_FILE_QUERY_BEGIN;
		LockFileQueryBeginEvent.lock_file_query_begin.count = InCount;
		return LockFileQueryBeginEvent;
	}

	lore_event_t MakeLockFileQueryEvent(const FLoreBranchId& InBranch, const FString& InPath,
		const FString& InOwner, uint64 InLockedAt)
	{
		const int32 PathIndex  = GStringArena.Emplace(InPath);
		const int32 OwnerIndex = GStringArena.Emplace(InOwner);

		lore_event_t LockFileQueryEvent{};
		LockFileQueryEvent.tag = lore_event_id_t::LORE_EVENT_LOCK_FILE_QUERY;
		LockFileQueryEvent.lock_file_query.branch = InBranch;
		LockFileQueryEvent.lock_file_query.path = GStringArena[PathIndex];
		LockFileQueryEvent.lock_file_query.owner = GStringArena[OwnerIndex];
		LockFileQueryEvent.lock_file_query.locked_at = InLockedAt;
		return LockFileQueryEvent;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreEventsTest,
	"LoreCore.LoreEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreEventsTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	const FString FirstMessage = TEXT("first");
	const lore_event_t FirstLogEvent = MakeLogEvent(LORE_LOG_LEVEL_TRACE, FirstMessage);

	// LORE_EVENT_LOG
	{
		const FString Message = TEXT("Sync started");
		const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, Message);

		TestEqual(TEXT("MakeLogEvent sets the LOG tag"), LogEvent.tag, LORE_EVENT_LOG);
		TestEqual(TEXT("MakeLogEvent carries the level"), LogEvent.log.level, LORE_LOG_LEVEL_INFO);
		TestTrue(TEXT("MakeLogEvent round-trips an ASCII message"),
			MatchesUtf8(LogEvent.log.message, Message));
		TestNull(TEXT("MakeLogEvent leaves location empty"), LogEvent.log.location.string);
		TestEqual(TEXT("MakeLogEvent leaves category zeroed"), LogEvent.log.category, 0);
		TestEqual(TEXT("MakeLogEvent leaves timestamp zeroed"), LogEvent.log.timestamp, 0ull);
	}

	// A non-ASCII message survives the UTF-8 round trip. Built from code points rather than
	// literal characters so the test does not depend on this file's encoding: U+00E9 encodes
	// to two UTF-8 bytes and the three CJK code points to three bytes each.
	{
		const TCHAR MessageChars[] = {
			TCHAR('C'), TCHAR('a'), TCHAR('f'), TCHAR(0x00E9), TCHAR(' '),
			TCHAR(0x65E5), TCHAR(0x672C), TCHAR(0x8A9E),
			TCHAR('\0') };
		const FString Message(MessageChars);
		const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_WARN, Message);

		TestTrue(TEXT("MakeLogEvent round-trips a multi-byte message"),
			MatchesUtf8(LogEvent.log.message, Message));
		TestTrue(TEXT("A multi-byte message is longer in bytes than in UTF-16 units"),
			LogEvent.log.message.length > StaticCast<uintptr_t>(Message.Len()));
	}

	// LORE_EVENT_ERROR
	{
		const FString ErrorInner = TEXT("repository is locked");
		const lore_event_t ErrorEvent = MakeErrorEvent(1, ErrorInner);

		TestEqual(TEXT("MakeErrorEvent sets the ERROR tag"), ErrorEvent.tag, LORE_EVENT_ERROR);
		TestEqual(TEXT("MakeErrorEvent carries the error type"), ErrorEvent.error.error_type, 1);
		TestTrue(TEXT("MakeErrorEvent round-trips the inner message"),
			MatchesUtf8(ErrorEvent.error.error_inner, ErrorInner));
	}

	// An empty string is a null pointer with length 0.
	{
		const lore_event_t ErrorEvent = MakeErrorEvent(0, FString());

		TestNull(TEXT("An empty inner message is a null pointer"), ErrorEvent.error.error_inner.string);
		TestEqual(TEXT("An empty inner message has zero length"),
			ErrorEvent.error.error_inner.length, 0ull);
	}

	// LORE_EVENT_COMPLETE
	{
		const lore_event_t CompleteEvent = MakeCompleteEvent(7);

		TestEqual(TEXT("MakeCompleteEvent sets the COMPLETE tag"), CompleteEvent.tag, LORE_EVENT_COMPLETE);
		TestEqual(TEXT("MakeCompleteEvent carries the status"), CompleteEvent.complete.status, 7);
		TestNull(TEXT("MakeCompleteEvent leaves the error detail empty"),
			CompleteEvent.complete.error.message.string);
	}

	// LORE_EVENT_END
	{
		const lore_event_t EndEvent = MakeEndEvent();

		TestEqual(TEXT("MakeEndEvent sets the END tag"), EndEvent.tag, LORE_EVENT_END);
		TestTrue(TEXT("MakeEndEvent does not leave the tag zeroed"), EndEvent.tag != LORE_EVENT_PROGRESS);
	}

	// All six log levels are constructible.
	{
		const lore_log_level_t Levels[] = {
			LORE_LOG_LEVEL_NONE,
			LORE_LOG_LEVEL_TRACE,
			LORE_LOG_LEVEL_DEBUG,
			LORE_LOG_LEVEL_INFO,
			LORE_LOG_LEVEL_WARN,
			LORE_LOG_LEVEL_ERROR };

		for (const lore_log_level_t Level : Levels)
		{
			const lore_event_t LogEvent = MakeLogEvent(Level, TEXT("level"));

			TestEqual(FString::Printf(TEXT("MakeLogEvent carries level %d"), Level),
				LogEvent.log.level, Level);
		}
	}

	// The arena reallocated several times above. Each FLoreString owns its bytes in its own
	// allocation, so the very first span handed out still resolves after the arena moved.
	TestTrue(TEXT("A span handed out before the arena grew is still valid"),
		MatchesUtf8(FirstLogEvent.log.message, FirstMessage));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreEventViewTest,
	"LoreCore.LoreEventView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreEventViewTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	// Each event is bound once to a named local and only ever viewed from there. Copying a
	// lore_event_t is what the view exists to avoid: the copy's lore_string_t fields point at
	// bytes Lore owns, which die when the callback that delivered them returns.
	const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, TEXT("Sync started"));
	const lore_event_t ErrorEvent = MakeErrorEvent(1, TEXT("repository is locked"));
	const lore_event_t CompleteEvent = MakeCompleteEvent(0);
	const lore_event_t EndEvent = MakeEndEvent();

	// GetTag reports the active tag of each standard event.
	{
		TestEqual(TEXT("A view over a LOG event reports LORE_EVENT_LOG"),
			FLoreEventView(LogEvent).GetTag(), LORE_EVENT_LOG);
		TestEqual(TEXT("A view over an ERROR event reports LORE_EVENT_ERROR"),
			FLoreEventView(ErrorEvent).GetTag(), LORE_EVENT_ERROR);
		TestEqual(TEXT("A view over a COMPLETE event reports LORE_EVENT_COMPLETE"),
			FLoreEventView(CompleteEvent).GetTag(), LORE_EVENT_COMPLETE);
		TestEqual(TEXT("A view over an END event reports LORE_EVENT_END"),
			FLoreEventView(EndEvent).GetTag(), LORE_EVENT_END);
	}

	// Copying the view is cheap and safe; copying the event it points at is what is not.
	{
		const FLoreEventView Original(ErrorEvent);
		const FLoreEventView Copy = Original;

		TestEqual(TEXT("A copied view reports the original's tag"),
			Copy.GetTag(), Original.GetTag());
	}

	// The handler owns its captures, so it still works after its creating frame is gone.
	{
		const TSharedRef<FString> Observed = MakeShared<FString>();
		FLoreEventCallback Callback = MakeOwningCallback(Observed);

		Callback(FLoreEventView(CompleteEvent), 99);

		const FString Expected = FString::Printf(TEXT("%u:%llu"),
			StaticCast<uint32>(lore_event_id_t::LORE_EVENT_COMPLETE), 99ull);
		TestEqual(TEXT("The async callback receives the event and the uint64 after its creating frame returned"),
			*Observed, Expected);
	}

	// Moving the callback transfers the handler; the moved-from callback is left unbound.
	{
		const TSharedRef<FString> Observed = MakeShared<FString>();
		FLoreEventCallback Source = MakeOwningCallback(Observed);
		FLoreEventCallback Moved = MoveTemp(Source);

		Moved(FLoreEventView(EndEvent), 7);

		const FString Expected = FString::Printf(TEXT("%u:%llu"),
			StaticCast<uint32>(lore_event_id_t::LORE_EVENT_END), 7ull);
		TestEqual(TEXT("A moved callback still invokes the handler"), *Observed, Expected);
		TestFalse(TEXT("A moved-from callback is left unbound"), StaticCast<bool>(Source));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreEventCallbackConfigTest,
	"LoreCore.LoreEventCallbackConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreEventCallbackConfigTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, TEXT("Sync started"));

	// A bare lambda converts to FLoreEventCallbackConfig.
	{
		lore_event_id_t SeenTag = lore_event_id_t::LORE_EVENT_PROGRESS;
		uint64 SeenContext = MAX_uint64;

		DeliverThroughConfig(
			[&SeenTag, &SeenContext](FLoreEventView Event, uint64 UserContext)
			{
				SeenTag = Event.GetTag();
				SeenContext = UserContext;
			},
			FLoreEventView(LogEvent));

		TestEqual(TEXT("A config built from a bare lambda delivers the event to it"),
			SeenTag, LORE_EVENT_LOG);
		TestEqual(TEXT("A config defaults the caller's context to zero"), SeenContext, 0ull);
	}

	// The caller's context is carried over verbatim and GetHandler hands back the caller's callable.
	{
		int32 CallCount = 0;
		const FLoreEventCallbackConfig Config(
			[&CallCount](FLoreEventView, uint64) { ++CallCount; }, 0xDEADBEEFCAFEull);

		Config.GetHandler()(FLoreEventView(LogEvent), Config.GetUserContext());

		TestEqual(TEXT("A config reports the caller's context unchanged"),
			Config.GetUserContext(), 0xDEADBEEFCAFEull);
		TestEqual(TEXT("A config's GetHandler() returns the caller's callable"), CallCount, 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreEventSubViewTest,
	"LoreCore.LoreEventSubViews",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreEventSubViewTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	const FString LogMessage = TEXT("Sync started");
	const FString ErrorMessage = TEXT("repository is locked");

	const lore_event_t LogEvent = MakeLogEvent(LORE_LOG_LEVEL_INFO, LogMessage);
	const lore_event_t ErrorEvent = MakeErrorEvent(3, ErrorMessage);
	const lore_event_t CompleteEvent = MakeCompleteEvent(7);
	const lore_event_t EndEvent = MakeEndEvent();
	const lore_event_t LockFileQueryBeginEvent = MakeLockFileQueryBeginEvent(3ull);
	const lore_event_t LockFileQueryEvent =
		MakeLockFileQueryEvent(FLoreBranchId(), TEXT("Content/Map.umap"), TEXT("owner"), 1ull);

	// Each accessor is truthy for exactly the event it names and falsy for the other five. This
	// is the safety property itself: a falsy view is what stops a caller reading an inactive
	// union member, so the thirty-six results below are the whole contract in one table.
	//
	// LOCK_FILE_QUERY_BEGIN and LOCK_FILE_QUERY are the pair most worth pinning here: they arrive
	// back to back in one callback stream, so an accessor that confused them would read a count as
	// a branch id, or a path pointer as a count.
	{
		TestTrue(TEXT("AsLog is truthy on a LOG event"),
			StaticCast<bool>(FLoreEventView(LogEvent).AsLog()));
		TestFalse(TEXT("AsLog is falsy on an ERROR event"),
			StaticCast<bool>(FLoreEventView(ErrorEvent).AsLog()));
		TestFalse(TEXT("AsLog is falsy on a COMPLETE event"),
			StaticCast<bool>(FLoreEventView(CompleteEvent).AsLog()));
		TestFalse(TEXT("AsLog is falsy on an END event"),
			StaticCast<bool>(FLoreEventView(EndEvent).AsLog()));
		TestFalse(TEXT("AsLog is falsy on a LOCK_FILE_QUERY_BEGIN event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryBeginEvent).AsLog()));
		TestFalse(TEXT("AsLog is falsy on a LOCK_FILE_QUERY event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryEvent).AsLog()));

		TestFalse(TEXT("AsError is falsy on a LOG event"),
			StaticCast<bool>(FLoreEventView(LogEvent).AsError()));
		TestTrue(TEXT("AsError is truthy on an ERROR event"),
			StaticCast<bool>(FLoreEventView(ErrorEvent).AsError()));
		TestFalse(TEXT("AsError is falsy on a COMPLETE event"),
			StaticCast<bool>(FLoreEventView(CompleteEvent).AsError()));
		TestFalse(TEXT("AsError is falsy on an END event"),
			StaticCast<bool>(FLoreEventView(EndEvent).AsError()));
		TestFalse(TEXT("AsError is falsy on a LOCK_FILE_QUERY_BEGIN event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryBeginEvent).AsError()));
		TestFalse(TEXT("AsError is falsy on a LOCK_FILE_QUERY event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryEvent).AsError()));

		TestFalse(TEXT("AsComplete is falsy on a LOG event"),
			StaticCast<bool>(FLoreEventView(LogEvent).AsComplete()));
		TestFalse(TEXT("AsComplete is falsy on an ERROR event"),
			StaticCast<bool>(FLoreEventView(ErrorEvent).AsComplete()));
		TestTrue(TEXT("AsComplete is truthy on a COMPLETE event"),
			StaticCast<bool>(FLoreEventView(CompleteEvent).AsComplete()));
		TestFalse(TEXT("AsComplete is falsy on an END event"),
			StaticCast<bool>(FLoreEventView(EndEvent).AsComplete()));
		TestFalse(TEXT("AsComplete is falsy on a LOCK_FILE_QUERY_BEGIN event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryBeginEvent).AsComplete()));
		TestFalse(TEXT("AsComplete is falsy on a LOCK_FILE_QUERY event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryEvent).AsComplete()));

		TestFalse(TEXT("AsEnd is falsy on a LOG event"),
			StaticCast<bool>(FLoreEventView(LogEvent).AsEnd()));
		TestFalse(TEXT("AsEnd is falsy on an ERROR event"),
			StaticCast<bool>(FLoreEventView(ErrorEvent).AsEnd()));
		TestFalse(TEXT("AsEnd is falsy on a COMPLETE event"),
			StaticCast<bool>(FLoreEventView(CompleteEvent).AsEnd()));
		TestTrue(TEXT("AsEnd is truthy on an END event"),
			StaticCast<bool>(FLoreEventView(EndEvent).AsEnd()));
		TestFalse(TEXT("AsEnd is falsy on a LOCK_FILE_QUERY_BEGIN event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryBeginEvent).AsEnd()));
		TestFalse(TEXT("AsEnd is falsy on a LOCK_FILE_QUERY event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryEvent).AsEnd()));

		TestFalse(TEXT("AsLockFileQueryBegin is falsy on a LOG event"),
			StaticCast<bool>(FLoreEventView(LogEvent).AsLockFileQueryBegin()));
		TestFalse(TEXT("AsLockFileQueryBegin is falsy on an ERROR event"),
			StaticCast<bool>(FLoreEventView(ErrorEvent).AsLockFileQueryBegin()));
		TestFalse(TEXT("AsLockFileQueryBegin is falsy on a COMPLETE event"),
			StaticCast<bool>(FLoreEventView(CompleteEvent).AsLockFileQueryBegin()));
		TestFalse(TEXT("AsLockFileQueryBegin is falsy on an END event"),
			StaticCast<bool>(FLoreEventView(EndEvent).AsLockFileQueryBegin()));
		TestTrue(TEXT("AsLockFileQueryBegin is truthy on a LOCK_FILE_QUERY_BEGIN event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryBeginEvent).AsLockFileQueryBegin()));
		TestFalse(TEXT("AsLockFileQueryBegin is falsy on a LOCK_FILE_QUERY event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryEvent).AsLockFileQueryBegin()));

		TestFalse(TEXT("AsLockFileQuery is falsy on a LOG event"),
			StaticCast<bool>(FLoreEventView(LogEvent).AsLockFileQuery()));
		TestFalse(TEXT("AsLockFileQuery is falsy on an ERROR event"),
			StaticCast<bool>(FLoreEventView(ErrorEvent).AsLockFileQuery()));
		TestFalse(TEXT("AsLockFileQuery is falsy on a COMPLETE event"),
			StaticCast<bool>(FLoreEventView(CompleteEvent).AsLockFileQuery()));
		TestFalse(TEXT("AsLockFileQuery is falsy on an END event"),
			StaticCast<bool>(FLoreEventView(EndEvent).AsLockFileQuery()));
		TestFalse(TEXT("AsLockFileQuery is falsy on a LOCK_FILE_QUERY_BEGIN event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryBeginEvent).AsLockFileQuery()));
		TestTrue(TEXT("AsLockFileQuery is truthy on a LOCK_FILE_QUERY event"),
			StaticCast<bool>(FLoreEventView(LockFileQueryEvent).AsLockFileQuery()));
	}

	// A matching view reads its payload. This is the shape the accessors exist to enable: the
	// view is tested and used in one expression, with no preceding GetTag() call.
	{
		if (const FLoreLogEventDataView Log = FLoreEventView(LogEvent).AsLog())
		{
			TestEqual(TEXT("A LOG view reports the level"), Log.GetLevel(), LORE_LOG_LEVEL_INFO);
			TestEqual(TEXT("A LOG view reports the message"), Log.GetMessage().ToString(), LogMessage);
			TestTrue(TEXT("A LOG view reports the empty location the builder left"),
				Log.GetLocation().IsEmpty());
			TestEqual(TEXT("A LOG view reports the zero timestamp the builder left"),
				Log.GetTimestamp(), 0ull);
		}
		else
		{
			AddError(TEXT("AsLog on a LOG event must yield a truthy view"));
		}

		if (const FLoreErrorEventDataView Error = FLoreEventView(ErrorEvent).AsError())
		{
			TestEqual(TEXT("An ERROR view reports the error type"), Error.GetErrorType(), 3u);
			TestEqual(TEXT("An ERROR view reports the inner message"),
				Error.GetErrorInner().ToString(), ErrorMessage);
		}
		else
		{
			AddError(TEXT("AsError on an ERROR event must yield a truthy view"));
		}

		TestEqual(TEXT("A COMPLETE view reports the non-zero failure status"),
			FLoreEventView(CompleteEvent).AsComplete().GetStatus(), 7);
	}

	// A success COMPLETE reports zero, which is why a falsy complete view must not: see below.
	{
		const lore_event_t SuccessEvent = MakeCompleteEvent(0);

		TestEqual(TEXT("A COMPLETE view reports a zero success status"),
			FLoreEventView(SuccessEvent).AsComplete().GetStatus(), 0);

		const FLoreErrorDetailView SuccessError = FLoreEventView(SuccessEvent).AsComplete().GetError();

		TestTrue(TEXT("A success COMPLETE still carries an error detail"), StaticCast<bool>(SuccessError));
		TestEqual(TEXT("A success COMPLETE reports error code zero"), SuccessError.GetErrorCode(), 0);
		TestTrue(TEXT("A success COMPLETE reports no error message"), SuccessError.GetMessage().IsEmpty());
		TestTrue(TEXT("A success COMPLETE reports no trace"), SuccessError.GetTraceLocations().IsEmpty());
	}

	// A failed COMPLETE carries the error detail alongside the status.
	{
		lore_event_t FailureEvent = MakeCompleteEvent(7);
		const FLoreString& Message = GStringArena.Emplace_GetRef(TEXT("operation failed"));
		FailureEvent.complete.error.error_code = 7;
		FailureEvent.complete.error.message = Message;

		const FLoreErrorDetailView Error = FLoreEventView(FailureEvent).AsComplete().GetError();

		TestTrue(TEXT("A failed COMPLETE yields a truthy error detail"), StaticCast<bool>(Error));
		TestEqual(TEXT("A failed COMPLETE reports the error code"), Error.GetErrorCode(), 7);
		TestEqual(TEXT("A failed COMPLETE reports the error message"),
			Error.GetMessage().ToString(), FString(TEXT("operation failed")));
		TestTrue(TEXT("A failed COMPLETE without a trace reports an empty trace"),
			Error.GetTraceLocations().IsEmpty());
	}

	// A falsy view reads no union member at all. Each event below carries a recognisable value in
	// one arm and is then retagged, so the mismatched accessor is pointed at live garbage: if a
	// getter dereferenced anyway, the sentinel would come back out.
	{
		lore_event_t RetaggedLog = MakeLogEvent(LORE_LOG_LEVEL_ERROR, TEXT("must not be read"));
		RetaggedLog.tag = LORE_EVENT_END;

		const FLoreLogEventDataView Log = FLoreEventView(RetaggedLog).AsLog();

		TestFalse(TEXT("AsLog on an event retagged to END is falsy"), StaticCast<bool>(Log));
		TestTrue(TEXT("A falsy log view reads no message"), Log.GetMessage().IsEmpty());
		TestTrue(TEXT("A falsy log view reads no location"), Log.GetLocation().IsEmpty());
		TestEqual(TEXT("A falsy log view reads no level"), Log.GetLevel(), LORE_LOG_LEVEL_NONE);
		TestEqual(TEXT("A falsy log view reads no timestamp"), Log.GetTimestamp(), 0ull);
	}

	{
		lore_event_t RetaggedError = MakeErrorEvent(0x5A5A5A5A, TEXT("must not be read"));
		RetaggedError.tag = LORE_EVENT_LOG;

		const FLoreErrorEventDataView Error = FLoreEventView(RetaggedError).AsError();

		TestFalse(TEXT("AsError on an event retagged to LOG is falsy"), StaticCast<bool>(Error));
		TestTrue(TEXT("A falsy error view reads no inner message"), Error.GetErrorInner().IsEmpty());
		TestEqual(TEXT("A falsy error view reads no error type"), Error.GetErrorType(), 0u);
	}

	// The falsy status is MAX_int32, not 0: zero is the success status, so a mismatched view that
	// returned it would read as "this operation succeeded". MAX_int32 is the same unset sentinel
	// FLoreResult::StatusCode uses.
	{
		lore_event_t RetaggedComplete = MakeCompleteEvent(0x5A5A5A5A);
		RetaggedComplete.tag = LORE_EVENT_END;

		const FLoreCompleteEventDataView Complete = FLoreEventView(RetaggedComplete).AsComplete();

		TestFalse(TEXT("AsComplete on an event retagged to END is falsy"), StaticCast<bool>(Complete));
		TestEqual(TEXT("A falsy complete view reads no status"), Complete.GetStatus(), MAX_int32);

		const FLoreErrorDetailView Error = Complete.GetError();

		TestFalse(TEXT("A falsy complete view yields a falsy error detail"), StaticCast<bool>(Error));
		TestEqual(TEXT("A falsy complete view reads no error code"), Error.GetErrorCode(), MAX_int32);
		TestTrue(TEXT("A falsy complete view reads no error message"), Error.GetMessage().IsEmpty());
	}

	// A default-constructed sub-view is falsy, so a caller can hold one before it has an event.
	{
		TestFalse(TEXT("A default log view is falsy"), StaticCast<bool>(FLoreLogEventDataView()));
		TestFalse(TEXT("A default error view is falsy"), StaticCast<bool>(FLoreErrorEventDataView()));
		TestFalse(TEXT("A default complete view is falsy"), StaticCast<bool>(FLoreCompleteEventDataView()));
		TestFalse(TEXT("A default end view is falsy"), StaticCast<bool>(FLoreEndEventDataView()));
		TestFalse(TEXT("A default lock file query begin view is falsy"),
			StaticCast<bool>(FLoreLockFileQueryBeginEventDataView()));
		TestFalse(TEXT("A default lock file query view is falsy"),
			StaticCast<bool>(FLoreLockFileQueryEventDataView()));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreLockFileQueryBeginViewTest,
	"LoreCore.LoreLockFileQueryBeginView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreLockFileQueryBeginViewTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	// Reading a field must not allocate. A view that owned storage would fail all three.
	static_assert(std::is_trivially_copyable_v<FLoreLockFileQueryBeginEventDataView>,
		"A view is a borrowed pointer; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreLockFileQueryBeginEventDataView>,
		"A view owns nothing, so it has nothing to release.");
	static_assert(sizeof(FLoreLockFileQueryBeginEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");

	// A matching view reads its payload.
	{
		const lore_event_t BeginEvent = MakeLockFileQueryBeginEvent(3ull);

		if (const FLoreLockFileQueryBeginEventDataView Begin =
				FLoreEventView(BeginEvent).AsLockFileQueryBegin())
		{
			TestEqual(TEXT("A LOCK_FILE_QUERY_BEGIN view reports how many matches follow"),
				Begin.GetCount(), 3ull);
		}
		else
		{
			AddError(TEXT("AsLockFileQueryBegin on a LOCK_FILE_QUERY_BEGIN event must yield a truthy view"));
		}
	}

	// The count is 64 bits wide the whole way through. A value above MAX_uint32 catches a getter
	// or a payload field that narrowed somewhere.
	{
		const uint64        LargeCount = MAX_uint64 - 1ull;
		const lore_event_t  BeginEvent = MakeLockFileQueryBeginEvent(LargeCount);

		TestEqual(TEXT("A LOCK_FILE_QUERY_BEGIN view reports a count above MAX_uint32 unnarrowed"),
			FLoreEventView(BeginEvent).AsLockFileQueryBegin().GetCount(), LargeCount);
	}

	// Zero is a result, not an absence: a query that matched nothing still emits BEGIN, and a
	// caller sizing a container off the count needs to be told zero rather than left guessing.
	{
		const lore_event_t EmptyEvent = MakeLockFileQueryBeginEvent(0ull);
		const FLoreEventView View(EmptyEvent);

		TestTrue(TEXT("A LOCK_FILE_QUERY_BEGIN view over a zero count is still truthy"),
			StaticCast<bool>(View.AsLockFileQueryBegin()));
		TestEqual(TEXT("A LOCK_FILE_QUERY_BEGIN view reports a zero count"),
			View.AsLockFileQueryBegin().GetCount(), 0ull);
	}

	// A falsy view reads no union member. The event below carries a recognisable count and is then
	// retagged, so the accessor is pointed at live garbage: if the getter dereferenced anyway, the
	// sentinel would come back out. The sentinel has to be non-zero, because zero is the answer a
	// falsy view gives -- a zero sentinel could not tell a stray read apart from correct behaviour.
	{
		lore_event_t Retagged = MakeLockFileQueryBeginEvent(0x5A5A5A5A5A5A5A5Aull);
		Retagged.tag = LORE_EVENT_END;

		const FLoreLockFileQueryBeginEventDataView Begin =
			FLoreEventView(Retagged).AsLockFileQueryBegin();

		TestFalse(TEXT("AsLockFileQueryBegin on an event retagged to END is falsy"),
			StaticCast<bool>(Begin));
		TestEqual(TEXT("A falsy lock file query begin view reads no count"), Begin.GetCount(), 0ull);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreLockFileQueryViewTest,
	"LoreCore.LoreLockFileQueryView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreLockFileQueryViewTest::RunTest(const FString& Parameters)
{
	using namespace LoreEvents;

	// Reading a field must not allocate. A view that owned storage would fail all three.
	static_assert(std::is_trivially_copyable_v<FLoreLockFileQueryEventDataView>,
		"A view is a borrowed pointer; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreLockFileQueryEventDataView>,
		"A view owns nothing, so it has nothing to release.");
	static_assert(sizeof(FLoreLockFileQueryEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");

	// Ascending bytes, so a reversed or word-swapped rendering cannot pass.
	lore_branch_id_t NativeBranch{};
	for (int32 Index = 0; Index < FLoreBranchId::NumBytes; ++Index)
	{
		NativeBranch.data[Index] = StaticCast<uint8>(Index);
	}

	const FLoreBranchId Branch(TConstArrayView<uint8>(NativeBranch.data, FLoreBranchId::NumBytes));
	const FString       BranchHex = TEXT("000102030405060708090a0b0c0d0e0f");
	const FString       Path      = TEXT("Content/Maps/Arena.umap");
	const FString       Owner     = TEXT("jane.doe");
	const uint64        LockedAt  = 1724198400000ull;

	const lore_event_t LockFileQueryEvent = MakeLockFileQueryEvent(Branch, Path, Owner, LockedAt);

	// A matching view reads its payload.
	{
		if (const FLoreLockFileQueryEventDataView Lock =
				FLoreEventView(LockFileQueryEvent).AsLockFileQuery())
		{
			// The path arrives repository-relative and stays that way: no event carries a
			// repository root, so joining one on is the caller's job.
			TestEqual(TEXT("A LOCK_FILE_QUERY view reports the relative path"),
				Lock.GetPath().ToString(), Path);
			TestEqual(TEXT("A LOCK_FILE_QUERY view reports the owner"),
				Lock.GetOwner().ToString(), Owner);
			TestEqual(TEXT("A LOCK_FILE_QUERY view reports the lock timestamp"),
				Lock.GetLockedAt(), LockedAt);

			TestFalse(TEXT("A LOCK_FILE_QUERY view reports a populated branch"),
				Lock.GetBranch().IsZero());
			TestEqual(TEXT("A LOCK_FILE_QUERY view renders the branch as lowercase hex"),
				Lock.GetBranch().ToString(), BranchHex);
		}
		else
		{
			AddError(TEXT("AsLockFileQuery on a LOCK_FILE_QUERY event must yield a truthy view"));
		}
	}

	// Multi-byte paths survive the borrow, since the view transcodes only when asked to.
	{
		const lore_event_t MultiByteEvent = MakeLockFileQueryEvent(
			FLoreBranchId(), LoreTestCommon::MultiByteText, LoreTestCommon::MultiByteText, 0ull);

		const FLoreLockFileQueryEventDataView Lock =
			FLoreEventView(MultiByteEvent).AsLockFileQuery();

		TestEqual(TEXT("A borrowed path is measured in UTF-8 bytes, not characters"),
			Lock.GetPath().NumBytes(), LoreTestCommon::MultiByteBytes);
		TestEqual(TEXT("A multi-byte path round trips through ToString"),
			Lock.GetPath().ToString(), FString(LoreTestCommon::MultiByteText));
		TestEqual(TEXT("A multi-byte owner round trips through ToString"),
			Lock.GetOwner().ToString(), FString(LoreTestCommon::MultiByteText));
	}

	// A falsy view reads no union member. The event below carries recognisable values in the
	// lock-file-query arm and is then retagged, so the accessor is pointed at live garbage: if a
	// getter dereferenced anyway, the sentinels would come back out.
	//
	// Copying the event is safe here and only here: it is synthetic, and its strings live in the
	// arena for the whole test rather than dying with a callback.
	{
		lore_event_t Retagged = MakeLockFileQueryEvent(
			Branch, TEXT("must not be read"), TEXT("must not be read"), 0x5A5A5A5A5A5A5A5Aull);
		Retagged.tag = LORE_EVENT_END;

		const FLoreLockFileQueryEventDataView Lock = FLoreEventView(Retagged).AsLockFileQuery();

		TestFalse(TEXT("AsLockFileQuery on an event retagged to END is falsy"),
			StaticCast<bool>(Lock));
		TestTrue(TEXT("A falsy lock file query view reads no path"), Lock.GetPath().IsEmpty());
		TestTrue(TEXT("A falsy lock file query view reads no owner"), Lock.GetOwner().IsEmpty());
		TestTrue(TEXT("A falsy lock file query view reads no branch"), Lock.GetBranch().IsZero());
		TestEqual(TEXT("A falsy lock file query view reads no timestamp"), Lock.GetLockedAt(), 0ull);
	}

	return true;
}

namespace
{
	/** Ascending bytes from InFirst, so ids built from different seeds cannot be mistaken for each other. */
	template <typename NativeIdType>
	NativeIdType MakeNativeId(uint8 InFirst)
	{
		NativeIdType NativeId{};
		for (int32 Index = 0; Index < TLoreId<NativeIdType>::NumBytes; ++Index)
		{
			NativeId.data[Index] = StaticCast<uint8>(InFirst + Index);
		}
		return NativeId;
	}

	template <typename NativeIdType>
	FString NativeIdToString(const NativeIdType& InNativeId)
	{
		return TLoreId<NativeIdType>(
			TConstArrayView<uint8>(InNativeId.data, TLoreId<NativeIdType>::NumBytes)).ToString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStorageItemCompleteErrorViewTest,
	"LoreCore.LoreStorageItemCompleteErrorView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStorageItemCompleteErrorViewTest::RunTest(const FString& Parameters)
{
	const FString      ErrorMessage = TEXT("remote asked the client to slow down");
	const FLoreString& Message = GStringArena.Emplace_GetRef(ErrorMessage);

	// The error sits mid-struct in the put item and last in the mutable list item, so a getter still
	// reading the old bare-code offset would come back with a neighbour's bytes in one or the other.
	{
		lore_storage_put_item_complete_event_data_t Payload{};
		Payload.id = 42ull;
		Payload.error.error_code = LORE_ERROR_CODE_SLOW_DOWN;
		Payload.error.message = Message;
		Payload.stored_local = 1;

		const FLoreStoragePutItemCompleteEventDataView View(Payload);

		TestEqual(TEXT("A put item view reports the error code from the error detail"),
			View.GetError().GetErrorCode(), StaticCast<int32>(LORE_ERROR_CODE_SLOW_DOWN));
		TestEqual(TEXT("A put item view reports the error message"),
			View.GetError().GetMessage().ToString(), ErrorMessage);
		TestEqual(TEXT("A put item view still reports the id"), View.GetId(), 42ull);
		TestTrue(TEXT("A put item view still reports the flags after the error"), View.IsStoredLocal());
	}

	// Lore's ShutDown (193): a registry code lore_error_code_t has no enumerator for, and outside the
	// range that enum can represent, so it has to come back as the raw code.
	{
		constexpr int32 ShutDownCode = 193;

		lore_storage_mutable_list_item_complete_event_data_t Payload{};
		Payload.id = 7ull;
		Payload.error.error_code = ShutDownCode;
		Payload.error.message = Message;

		const FLoreStorageMutableListItemCompleteEventDataView View(Payload);

		TestEqual(TEXT("A mutable list item view reports a code lore_error_code_t does not name"),
			View.GetError().GetErrorCode(), ShutDownCode);
		TestEqual(TEXT("A mutable list item view reports the error message"),
			View.GetError().GetMessage().ToString(), ErrorMessage);
	}

	// Success is the empty default detail.
	{
		const lore_storage_get_item_complete_event_data_t Payload{};
		const FLoreStorageGetItemCompleteEventDataView    View(Payload);

		TestEqual(TEXT("A successful item reports the no-error code"), View.GetError().GetErrorCode(), 0);
		TestTrue(TEXT("A successful item reports no error message"), View.GetError().GetMessage().IsEmpty());
	}

	// A falsy view answers MAX_int32, never the success code: zero would read as "the item succeeded".
	{
		const FLoreStorageUploadItemCompleteEventDataView View;

		TestFalse(TEXT("A falsy item view yields a falsy error detail"), StaticCast<bool>(View.GetError()));
		TestEqual(TEXT("A falsy item view answers MAX_int32, never the success code"),
			View.GetError().GetErrorCode(), MAX_int32);
		TestTrue(TEXT("A falsy item view reads no error message"), View.GetError().GetMessage().IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreRevisionResolveViewTest,
	"LoreCore.LoreRevisionResolveView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreRevisionResolveViewTest::RunTest(const FString& Parameters)
{
	const lore_hash_t NativeRevision = MakeNativeId<lore_hash_t>(0x40);

	{
		lore_revision_resolve_event_data_t Payload{};
		Payload.target = LORE_REVISION_RESOLVE_TARGET_SIGNATURE;
		Payload.revision = NativeRevision;
		Payload.remote = 1;

		const FLoreRevisionResolveEventDataView View(Payload);

		TestEqual(TEXT("A resolve view reports the target"),
			StaticCast<int32>(View.GetTarget()), StaticCast<int32>(LORE_REVISION_RESOLVE_TARGET_SIGNATURE));
		TestEqual(TEXT("A resolve view reports the revision hash"),
			View.GetRevision().ToString(), NativeIdToString(NativeRevision));
		TestEqual(TEXT("A signature resolve reports no revision number"), View.GetRevisionNumber(), 0ull);
		TestTrue(TEXT("A resolve view still reports the side after the hash"), View.IsRemote());
	}

	{
		lore_revision_resolve_event_data_t Payload{};
		Payload.target = LORE_REVISION_RESOLVE_TARGET_NUMBER;
		Payload.revision_number = 1234ull;

		const FLoreRevisionResolveEventDataView View(Payload);

		TestEqual(TEXT("A number resolve reports the target"),
			StaticCast<int32>(View.GetTarget()), StaticCast<int32>(LORE_REVISION_RESOLVE_TARGET_NUMBER));
		TestEqual(TEXT("A number resolve reports the revision number"), View.GetRevisionNumber(), 1234ull);
		TestTrue(TEXT("A number resolve reports a zero revision hash"), View.GetRevision().IsZero());
	}

	{
		const FLoreRevisionResolveEventDataView View;

		TestEqual(TEXT("A falsy resolve view answers the latest target"),
			StaticCast<int32>(View.GetTarget()), StaticCast<int32>(LORE_REVISION_RESOLVE_TARGET_LATEST));
		TestTrue(TEXT("A falsy resolve view reads no revision hash"), View.GetRevision().IsZero());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreBranchDiffBeginViewTest,
	"LoreCore.LoreBranchDiffBeginView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreBranchDiffBeginViewTest::RunTest(const FString& Parameters)
{
	const FString SourceName = TEXT("main");
	const FString TargetName = TEXT("release");

	lore_branch_diff_begin_event_data_t Payload{};
	Payload.source_branch = MakeNativeId<lore_branch_id_t>(0x10);
	Payload.source_branch_name = GStringArena.Emplace_GetRef(SourceName);
	Payload.source_revision = MakeNativeId<lore_hash_t>(0x20);
	Payload.target_branch = MakeNativeId<lore_branch_id_t>(0x30);
	Payload.target_branch_name = GStringArena.Emplace_GetRef(TargetName);
	Payload.target_revision = MakeNativeId<lore_hash_t>(0x40);
	Payload.base_revision = MakeNativeId<lore_hash_t>(0x50);

	// Every id is seeded differently, so a getter wired to a sibling field cannot pass.
	{
		const FLoreBranchDiffBeginEventDataView View(Payload);

		TestEqual(TEXT("Reports the source branch"),
			View.GetSourceBranch().ToString(), NativeIdToString(Payload.source_branch));
		TestEqual(TEXT("Reports the source branch name"), View.GetSourceBranchName().ToString(), SourceName);
		TestEqual(TEXT("Reports the source revision"),
			View.GetSourceRevision().ToString(), NativeIdToString(Payload.source_revision));
		TestEqual(TEXT("Reports the target branch"),
			View.GetTargetBranch().ToString(), NativeIdToString(Payload.target_branch));
		TestEqual(TEXT("Reports the target branch name"), View.GetTargetBranchName().ToString(), TargetName);
		TestEqual(TEXT("Reports the target revision"),
			View.GetTargetRevision().ToString(), NativeIdToString(Payload.target_revision));
		TestEqual(TEXT("Reports the base revision"),
			View.GetBaseRevision().ToString(), NativeIdToString(Payload.base_revision));
	}

	{
		const FLoreBranchDiffBeginEventDataView View;

		TestTrue(TEXT("A falsy view reads no source branch"), View.GetSourceBranch().IsZero());
		TestTrue(TEXT("A falsy view reads no source branch name"), View.GetSourceBranchName().IsEmpty());
		TestTrue(TEXT("A falsy view reads no target revision"), View.GetTargetRevision().IsZero());
		TestTrue(TEXT("A falsy view reads no base revision"), View.GetBaseRevision().IsZero());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreAuthViewTest,
	"LoreCore.LoreAuthView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreAuthViewTest::RunTest(const FString& Parameters)
{
	const FString Url      = TEXT("https://auth.example.com/device");
	const FString UserCode = TEXT("WDJB-MJHT");

	{
		lore_auth_url_event_data_t Payload{};
		Payload.url = GStringArena.Emplace_GetRef(Url);
		Payload.user_code = GStringArena.Emplace_GetRef(UserCode);

		const FLoreAuthUrlEventDataView View(Payload);

		TestEqual(TEXT("An auth URL view reports the URL"), View.GetUrl().ToString(), Url);
		TestEqual(TEXT("An auth URL view reports the user code"), View.GetUserCode().ToString(), UserCode);
	}

	// The refresh fields sit after expires, so a getter reading the wrong offset would come back
	// with the expiry instead.
	{
		lore_auth_user_token_event_data_t Payload{};
		Payload.expires = 1724198400000ull;
		Payload.refresh_expires = 1726790400000ull;
		Payload.refreshable = 1;

		const FLoreAuthUserTokenEventDataView View(Payload);

		TestEqual(TEXT("A user token view still reports the expiry"), View.GetExpires(), 1724198400000ull);
		TestEqual(TEXT("A user token view reports the refresh expiry"),
			View.GetRefreshExpires(), 1726790400000ull);
		TestTrue(TEXT("A user token view reports a stored refresh token"), View.IsRefreshable());
		TestFalse(TEXT("A user token view does not mistake the refresh flag for the service account flag"),
			View.IsServiceAccount());
	}

	{
		const FLoreAuthUrlEventDataView       UrlView;
		const FLoreAuthUserTokenEventDataView Token;

		TestTrue(TEXT("A falsy auth URL view reads no user code"), UrlView.GetUserCode().IsEmpty());
		TestEqual(TEXT("A falsy user token view reads no refresh expiry"), Token.GetRefreshExpires(), 0ull);
		TestFalse(TEXT("A falsy user token view reads no refresh flag"), Token.IsRefreshable());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreMaintenanceViewTest,
	"LoreCore.LoreMaintenanceView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreMaintenanceViewTest::RunTest(const FString& Parameters)
{
	static_assert(sizeof(FLoreMaintenanceEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");

	const FString Message = TEXT("compacting the local store");

	{
		lore_event_t Event{};
		Event.tag = LORE_EVENT_MAINTENANCE;
		Event.maintenance.message = GStringArena.Emplace_GetRef(Message);

		const FLoreEventView EventView(Event);

		TestEqual(TEXT("A MAINTENANCE view reports the message"),
			EventView.AsMaintenance().GetMessage().ToString(), Message);
		TestFalse(TEXT("AsLog is falsy on a MAINTENANCE event"), StaticCast<bool>(EventView.AsLog()));
	}

	{
		const FLoreMaintenanceEventDataView View;

		TestFalse(TEXT("A default maintenance view is falsy"), StaticCast<bool>(View));
		TestTrue(TEXT("A falsy maintenance view reads no message"), View.GetMessage().IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreFileAuditViewTest,
	"LoreCore.LoreFileAuditView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreFileAuditViewTest::RunTest(const FString& Parameters)
{
	static_assert(sizeof(FLoreFileAuditEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");

	lore_event_t Event{};
	Event.tag = LORE_EVENT_FILE_AUDIT;
	Event.file_audit.repository = MakeNativeId<lore_repository_id_t>(0x10);
	Event.file_audit.revision = MakeNativeId<lore_hash_t>(0x20);
	Event.file_audit.line_first = 12u;
	Event.file_audit.line_last = 40u;
	Event.file_audit.outcome = LORE_FILE_AUDIT_OUTCOME_ATTRIBUTED;

	// The ids are seeded differently, so a getter wired to the sibling field cannot pass.
	{
		if (const FLoreFileAuditEventDataView View = FLoreEventView(Event).AsFileAudit())
		{
			TestEqual(TEXT("A FILE_AUDIT view reports the repository"),
				View.GetRepository().ToString(), NativeIdToString(Event.file_audit.repository));
			TestEqual(TEXT("A FILE_AUDIT view reports the revision"),
				View.GetRevision().ToString(), NativeIdToString(Event.file_audit.revision));
			TestEqual(TEXT("A FILE_AUDIT view reports the first line"), View.GetLineFirst(), 12u);
			TestEqual(TEXT("A FILE_AUDIT view reports the last line"), View.GetLineLast(), 40u);
			TestEqual(TEXT("A FILE_AUDIT view reports the outcome"),
				StaticCast<int32>(View.GetOutcome()), StaticCast<int32>(LORE_FILE_AUDIT_OUTCOME_ATTRIBUTED));
		}
		else
		{
			AddError(TEXT("AsFileAudit on a FILE_AUDIT event must yield a truthy view"));
		}

		TestFalse(TEXT("AsFileHistory is falsy on a FILE_AUDIT event"),
			StaticCast<bool>(FLoreEventView(Event).AsFileHistory()));
	}

	// A falsy view answers unresolved, never attributed: attributed would claim a revision it cannot name.
	{
		const FLoreFileAuditEventDataView View;

		TestTrue(TEXT("A falsy file audit view reads no repository"), View.GetRepository().IsZero());
		TestTrue(TEXT("A falsy file audit view reads no revision"), View.GetRevision().IsZero());
		TestEqual(TEXT("A falsy file audit view reads no first line"), View.GetLineFirst(), 0u);
		TestEqual(TEXT("A falsy file audit view reads no last line"), View.GetLineLast(), 0u);
		TestEqual(TEXT("A falsy file audit view answers the unresolved outcome"),
			StaticCast<int32>(View.GetOutcome()), StaticCast<int32>(LORE_FILE_AUDIT_OUTCOME_UNRESOLVED));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreCherryPickResolveViewTest,
	"LoreCore.LoreCherryPickResolveView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreCherryPickResolveViewTest::RunTest(const FString& Parameters)
{
	static_assert(sizeof(FLoreCherryPickAbortBeginEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreCherryPickAbortEndEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreCherryPickUnresolveFileEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreCherryPickUnresolveRevisionEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreCherryPickResolveFileEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreCherryPickResolveRevisionEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");

	{
		lore_cherry_pick_abort_begin_event_data_t Payload{};
		Payload.state_staged_revision = MakeNativeId<lore_hash_t>(0x10);
		Payload.state_current_revision = MakeNativeId<lore_hash_t>(0x20);

		const FLoreCherryPickAbortBeginEventDataView View(Payload);

		TestEqual(TEXT("An abort begin view reports the staged revision"),
			View.GetStateStagedRevision().ToString(), NativeIdToString(Payload.state_staged_revision));
		TestEqual(TEXT("An abort begin view reports the current revision"),
			View.GetStateCurrentRevision().ToString(), NativeIdToString(Payload.state_current_revision));
	}

	// The unresolve and resolve events arrive in one stream, so each accessor must answer only its own tag.
	{
		const FString Path = TEXT("Content/Maps/Arena.umap");

		lore_event_t Event{};
		Event.tag = LORE_EVENT_CHERRY_PICK_RESOLVE_FILE;
		Event.cherry_pick_resolve_file.path = GStringArena.Emplace_GetRef(Path);

		const FLoreEventView EventView(Event);

		TestEqual(TEXT("A RESOLVE_FILE view reports the path"),
			EventView.AsCherryPickResolveFile().GetPath().ToString(), Path);
		TestFalse(TEXT("AsCherryPickUnresolveFile is falsy on a RESOLVE_FILE event"),
			StaticCast<bool>(EventView.AsCherryPickUnresolveFile()));
	}

	{
		lore_cherry_pick_unresolve_revision_event_data_t Payload{};
		Payload.repository = MakeNativeId<lore_repository_id_t>(0x30);
		Payload.revision = MakeNativeId<lore_hash_t>(0x40);

		const FLoreCherryPickUnresolveRevisionEventDataView View(Payload);

		TestEqual(TEXT("An unresolve revision view reports the repository"),
			View.GetRepository().ToString(), NativeIdToString(Payload.repository));
		TestEqual(TEXT("An unresolve revision view reports the revision"),
			View.GetRevision().ToString(), NativeIdToString(Payload.revision));
	}

	{
		const FLoreCherryPickAbortBeginEventDataView      AbortBegin;
		const FLoreCherryPickResolveRevisionEventDataView ResolveRevision;

		TestFalse(TEXT("A default abort end view is falsy"),
			StaticCast<bool>(FLoreCherryPickAbortEndEventDataView()));
		TestTrue(TEXT("A falsy abort begin view reads no staged revision"),
			AbortBegin.GetStateStagedRevision().IsZero());
		TestTrue(TEXT("A falsy resolve revision view reads no repository"),
			ResolveRevision.GetRepository().IsZero());
		TestTrue(TEXT("A falsy resolve revision view reads no revision"),
			ResolveRevision.GetRevision().IsZero());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreRepositoryInstanceDeleteMoveViewTest,
	"LoreCore.LoreRepositoryInstanceDeleteMoveView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreRepositoryInstanceDeleteMoveViewTest::RunTest(const FString& Parameters)
{
	static_assert(sizeof(FLoreRepositoryInstanceDeleteBeginEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreRepositoryInstanceDeleteProgressEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreRepositoryInstanceDeleteCompleteEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreRepositoryInstanceMoveBeginEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");
	static_assert(sizeof(FLoreRepositoryInstanceMoveCompleteEventDataView) == sizeof(void*),
		"A view is exactly its payload pointer -- anything larger means it is caching fields.");

	const lore_instance_id_t NativeInstance = MakeNativeId<lore_instance_id_t>(0x10);
	const FString            SourcePath = TEXT("D:/Work/Old");
	const FString            TargetPath = TEXT("D:/Work/New");

	// The two flags are set apart, so a getter reading its neighbour cannot pass.
	{
		lore_event_t Event{};
		Event.tag = LORE_EVENT_REPOSITORY_INSTANCE_DELETE_BEGIN;
		Event.repository_instance_delete_begin.instance_id = NativeInstance;
		Event.repository_instance_delete_begin.path = GStringArena.Emplace_GetRef(SourcePath);
		Event.repository_instance_delete_begin.is_swfs = 1;
		Event.repository_instance_delete_begin.dry_run = 0;

		if (const FLoreRepositoryInstanceDeleteBeginEventDataView View =
				FLoreEventView(Event).AsInstanceDeleteBegin())
		{
			TestEqual(TEXT("A DELETE_BEGIN view reports the instance id"),
				View.GetInstanceId().ToString(), NativeIdToString(NativeInstance));
			TestEqual(TEXT("A DELETE_BEGIN view reports the path"), View.GetPath().ToString(), SourcePath);
			TestTrue(TEXT("A DELETE_BEGIN view reports a SWFS instance"), View.IsSwfs());
			TestFalse(TEXT("A DELETE_BEGIN view reports a real delete"), View.IsDryRun());
		}
		else
		{
			AddError(TEXT("AsInstanceDeleteBegin on a DELETE_BEGIN event must yield a truthy view"));
		}

		TestFalse(TEXT("AsRepositoryInstance is falsy on a DELETE_BEGIN event"),
			StaticCast<bool>(FLoreEventView(Event).AsRepositoryInstance()));
	}

	{
		lore_repository_instance_delete_progress_event_data_t Payload{};
		Payload.phase = LORE_REPOSITORY_INSTANCE_DELETE_PHASE_DELETING_FILES;

		TestEqual(TEXT("A DELETE_PROGRESS view reports the phase"),
			StaticCast<int32>(FLoreRepositoryInstanceDeleteProgressEventDataView(Payload).GetPhase()),
			StaticCast<int32>(LORE_REPOSITORY_INSTANCE_DELETE_PHASE_DELETING_FILES));
	}

	{
		lore_repository_instance_delete_complete_event_data_t Payload{};
		Payload.instance_id = NativeInstance;

		TestEqual(TEXT("A DELETE_COMPLETE view reports the instance id"),
			FLoreRepositoryInstanceDeleteCompleteEventDataView(Payload).GetInstanceId().ToString(),
			NativeIdToString(NativeInstance));
	}

	// Source and target are both paths, so only distinct values show a getter wired to the wrong one.
	{
		lore_repository_instance_move_begin_event_data_t Payload{};
		Payload.instance_id = NativeInstance;
		Payload.source_path = GStringArena.Emplace_GetRef(SourcePath);
		Payload.target_path = GStringArena.Emplace_GetRef(TargetPath);

		const FLoreRepositoryInstanceMoveBeginEventDataView View(Payload);

		TestEqual(TEXT("A MOVE_BEGIN view reports the instance id"),
			View.GetInstanceId().ToString(), NativeIdToString(NativeInstance));
		TestEqual(TEXT("A MOVE_BEGIN view reports the source path"), View.GetSourcePath().ToString(), SourcePath);
		TestEqual(TEXT("A MOVE_BEGIN view reports the target path"), View.GetTargetPath().ToString(), TargetPath);
	}

	{
		lore_repository_instance_move_complete_event_data_t Payload{};
		Payload.instance_id = NativeInstance;
		Payload.target_path = GStringArena.Emplace_GetRef(TargetPath);

		const FLoreRepositoryInstanceMoveCompleteEventDataView View(Payload);

		TestEqual(TEXT("A MOVE_COMPLETE view reports the instance id"),
			View.GetInstanceId().ToString(), NativeIdToString(NativeInstance));
		TestEqual(TEXT("A MOVE_COMPLETE view reports the target path"),
			View.GetTargetPath().ToString(), TargetPath);
	}

	{
		const FLoreRepositoryInstanceDeleteBeginEventDataView    DeleteBegin;
		const FLoreRepositoryInstanceDeleteProgressEventDataView DeleteProgress;
		const FLoreRepositoryInstanceMoveBeginEventDataView      MoveBegin;

		TestTrue(TEXT("A falsy delete begin view reads no instance id"), DeleteBegin.GetInstanceId().IsZero());
		TestTrue(TEXT("A falsy delete begin view reads no path"), DeleteBegin.GetPath().IsEmpty());
		TestFalse(TEXT("A falsy delete begin view reads no SWFS flag"), DeleteBegin.IsSwfs());
		TestFalse(TEXT("A falsy delete begin view reads no dry-run flag"), DeleteBegin.IsDryRun());
		TestEqual(TEXT("A falsy delete progress view answers the unmounting phase"),
			StaticCast<int32>(DeleteProgress.GetPhase()),
			StaticCast<int32>(LORE_REPOSITORY_INSTANCE_DELETE_PHASE_UNMOUNTING));
		TestTrue(TEXT("A falsy move begin view reads no source path"), MoveBegin.GetSourcePath().IsEmpty());
		TestTrue(TEXT("A falsy move begin view reads no target path"), MoveBegin.GetTargetPath().IsEmpty());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
