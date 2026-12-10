// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "Blueprint/ScriptExceptionCapture.h"

#include "Internationalization/Text.h"
#include "TestHarness.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"

namespace UE::CoreUObject::Private
{
	// ThrowScriptException logs every exception to LogScript regardless of capture; the tests raise them on purpose.
	struct FScopedSilenceLogScript
	{
		// Without logging compiled in, LogScript has no SetVerbosity and there is nothing to silence.
#if !NO_LOGGING
		FScopedSilenceLogScript()
			: PreviousVerbosity(UE_GET_LOG_VERBOSITY(LogScript))
		{
			LogScript.SetVerbosity(ELogVerbosity::NoLogging);
		}

		~FScopedSilenceLogScript()
		{
			LogScript.SetVerbosity(PreviousVerbosity);
		}
#else
		// User-provided so the local variable isn't flagged as unused.
		FScopedSilenceLogScript() {}
		~FScopedSilenceLogScript() {}
#endif

		FScopedSilenceLogScript(const FScopedSilenceLogScript&) = delete;
		FScopedSilenceLogScript& operator=(const FScopedSilenceLogScript&) = delete;

#if !NO_LOGGING
	private:
		ELogVerbosity::Type PreviousVerbosity;
#endif
	};

	// Throws from the top script frame. Call within CallWithinScriptContext.
	static void ThrowScriptException(EBlueprintExceptionType::Type ExceptionType, const FString& Message)
	{
		FFrame* TopFrame = FFrame::GetThreadLocalTopStackFrame();
		REQUIRE(TopFrame != nullptr);
		FBlueprintCoreDelegates::ThrowScriptException(
			TopFrame->Object, *TopFrame,
			FBlueprintExceptionInfo(ExceptionType, FText::FromString(Message)));
	}
}

TEST_CASE("UE::CoreUObject::FScopedScriptExceptionCapture", "[CoreUObject][Blueprint]")
{
	using namespace UE::CoreUObject::Private;

	FScopedSilenceLogScript SilenceLogScript;

	SECTION("Captures nothing when no exception is raised")
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([]() {});
		CHECK(Capture.GetCapturedMessage().IsEmpty());
	}

	SECTION("Leaves a user raised error verbatim")
	{
		const FString Message = TEXT("an error");
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[&Message]()
			{
				ThrowScriptException(EBlueprintExceptionType::UserRaisedError, Message);
			});
		CHECK(Capture.GetCapturedMessage() == Message);
	}

	SECTION("Separates multiple errors with newlines")
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[]()
			{
				ThrowScriptException(EBlueprintExceptionType::UserRaisedError, TEXT("first"));
				ThrowScriptException(EBlueprintExceptionType::UserRaisedError, TEXT("second"));
			});
		CHECK(Capture.GetCapturedMessage() == TEXT("first\nsecond"));
	}

	SECTION("Names the throwing frame for an exception the caller did not raise itself")
	{
		const FString Message = TEXT("Accessed None trying to read (real) property Foo");
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[&Message]()
			{
				ThrowScriptException(EBlueprintExceptionType::AccessViolation, Message);
			});
		const FString Captured = Capture.GetCapturedMessage();
		CHECK(Captured.Contains(Message));
		CHECK(Captured.Contains(TEXT(" (in ")));
	}

	SECTION("Reports the exception type when no description is provided")
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[]()
			{
				ThrowScriptException(EBlueprintExceptionType::NonFatalError, FString());
			});
		CHECK(Capture.GetCapturedMessage().Contains(
			LexBlueprintExceptionType(EBlueprintExceptionType::NonFatalError)));
	}

	SECTION("Ignores debugging-only exceptions")
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[]()
			{
				ThrowScriptException(EBlueprintExceptionType::Breakpoint, FString());
				ThrowScriptException(EBlueprintExceptionType::Tracepoint, FString());
				ThrowScriptException(EBlueprintExceptionType::WireTracepoint, FString());
			});
		CHECK(Capture.GetCapturedMessage().IsEmpty());
	}

	SECTION("Does not capture exceptions raised before it was created")
	{
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[]()
			{
				ThrowScriptException(EBlueprintExceptionType::UserRaisedError, TEXT("early"));
			});
		FScopedScriptExceptionCapture Capture;
		CHECK(Capture.GetCapturedMessage().IsEmpty());
	}

	SECTION("StopCapturing freezes the captured message")
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[]()
			{
				ThrowScriptException(EBlueprintExceptionType::UserRaisedError, TEXT("before"));
			});
		Capture.StopCapturing();
		FScopedScriptExceptionCapture::CallWithinScriptContext(
			[]()
			{
				ThrowScriptException(EBlueprintExceptionType::UserRaisedError, TEXT("after"));
			});
		CHECK(Capture.GetCapturedMessage() == TEXT("before"));
	}

	SECTION("Claims script exceptions only while capturing")
	{
		const int32 BaseDepth = FBlueprintCoreDelegates::GetScriptExceptionClaimDepth();
		{
			FScopedScriptExceptionCapture Capture;
			CHECK(FBlueprintCoreDelegates::GetScriptExceptionClaimDepth() == BaseDepth + 1);
			Capture.StopCapturing();
			CHECK(FBlueprintCoreDelegates::GetScriptExceptionClaimDepth() == BaseDepth);
		}
		CHECK(FBlueprintCoreDelegates::GetScriptExceptionClaimDepth() == BaseDepth);
	}

	SECTION("StopCapturing can be called repeatedly")
	{
		const int32 BaseDepth = FBlueprintCoreDelegates::GetScriptExceptionClaimDepth();
		FScopedScriptExceptionCapture Capture;
		Capture.StopCapturing();
		Capture.StopCapturing();
		CHECK(FBlueprintCoreDelegates::GetScriptExceptionClaimDepth() == BaseDepth);
	}
}

#endif // WITH_LOW_LEVEL_TESTS
