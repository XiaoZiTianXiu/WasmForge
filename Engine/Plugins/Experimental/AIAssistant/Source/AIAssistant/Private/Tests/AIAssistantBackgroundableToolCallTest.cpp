// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Templates/ValueOrError.h"

#include "AIAssistantBackgroundableToolCall.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	namespace
	{
		struct FRecordedHandlers
		{
			TUniqueFunction<void()> OnWindowExpired()
			{
				return [this]() { ++WindowExpiredCount; };
			}

			FBackgroundableToolCall::FOnToolSettled OnToolSettled()
			{
				return
					[this](const TValueOrError<FString, FString>& ToolResult, bool bWasBackgrounded)
					{
						++ToolSettledCount;
						bSettledWasBackgrounded = bWasBackgrounded;
						SettledResult = ToolResult.HasError()
							? TValueOrError<FString, FString>(MakeError(ToolResult.GetError()))
							: TValueOrError<FString, FString>(MakeValue(ToolResult.GetValue()));
					};
			}

			int32 WindowExpiredCount = 0;
			int32 ToolSettledCount = 0;
			bool bSettledWasBackgrounded = false;
			TOptional<TValueOrError<FString, FString>> SettledResult;
		};

		const FString ToolSucceeded = TEXT(R"({"result": "success"})");
		const FString ToolFailed = TEXT("the tool exploded");
		constexpr float WindowSeconds = 5.0f;
	}

	BEGIN_DEFINE_SPEC(
		FAIAssistantBackgroundableToolCallSpec,
		"AIAssistant.Assistant.BackgroundableToolCall",
		AIAssistantTest::Flags)

		FRecordedHandlers Handlers;
		TOptional<TPromise<TValueOrError<FString, FString>>> ToolPromise;
		bool bToolPromiseSettled = false;

		TFuture<TValueOrError<void, FString>> Run(
			float BlockingWindowSeconds = WindowSeconds, bool bEnableBackgrounding = true);

		// Finish the tool, once. Tracked so teardown can settle a promise a test left
		// pending; an unset TPromise checks when destroyed. Settling also removes any
		// window still armed, so it cannot fire into a later test.
		void SettleTool(TValueOrError<FString, FString>&& ToolResult);

	END_DEFINE_SPEC(FAIAssistantBackgroundableToolCallSpec)

	TFuture<TValueOrError<void, FString>> FAIAssistantBackgroundableToolCallSpec::Run(
		float BlockingWindowSeconds, bool bEnableBackgrounding)
	{
		return FBackgroundableToolCall::Run(
			ToolPromise->GetFuture(), bEnableBackgrounding, BlockingWindowSeconds,
			Handlers.OnWindowExpired(), Handlers.OnToolSettled());
	}

	void FAIAssistantBackgroundableToolCallSpec::SettleTool(
		TValueOrError<FString, FString>&& ToolResult)
	{
		bToolPromiseSettled = true;
		ToolPromise->SetValue(MoveTemp(ToolResult));
	}

	void FAIAssistantBackgroundableToolCallSpec::Define()
	{
		BeforeEach([this]
		{
			Handlers = FRecordedHandlers();
			ToolPromise.Emplace();
			bToolPromiseSettled = false;
		});

		AfterEach([this]
		{
			if (!bToolPromiseSettled)
			{
				SettleTool(MakeError(FString(TEXT("cancelled"))));
			}
			ToolPromise.Reset();
		});

		It(TEXT("keeps the call blocking until the configured window elapses"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run(2.5f);

			FTSTicker::GetCoreTicker().Tick(2.0f);
			(void)TestEqual(TEXT("NotBackgroundedYet"), Handlers.WindowExpiredCount, 0);

			FTSTicker::GetCoreTicker().Tick(1.0f);
			(void)TestEqual(TEXT("Backgrounded"), Handlers.WindowExpiredCount, 1);
		});

		It(TEXT("never backgrounds a call when backgrounding is disabled"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer =
				Run(2.5f, /*bEnableBackgrounding=*/false);

			// Well past the window a scheduled call would have expired at.
			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 10.0f);

			TestEqual(TEXT("WindowExpiredCount"), Handlers.WindowExpiredCount, 0);
			TestFalse(TEXT("AnswerStillPending"), Answer.IsReady());

			SettleTool(MakeValue(ToolSucceeded));

			if (!TestTrue(TEXT("AnswerReady"), Answer.IsReady()))
			{
				return;
			}
			TestTrue(TEXT("AnswerSucceeded"), Answer.Get().HasValue());
			TestFalse(TEXT("WasBackgrounded"), Handlers.bSettledWasBackgrounded);
			if (!TestTrue(TEXT("SettledResultSet"), Handlers.SettledResult.IsSet()))
			{
				return;
			}
			TestEqual(TEXT("SettledResult"), Handlers.SettledResult->GetValue(), ToolSucceeded);
		});

		It(TEXT("schedules no window when the tool has already finished"), [this]
		{
			SettleTool(MakeValue(ToolSucceeded));

			TFuture<TValueOrError<void, FString>> Answer = Run();
			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 2.0f);

			(void)TestEqual(TEXT("WindowExpiredCount"), Handlers.WindowExpiredCount, 0);
			(void)TestEqual(TEXT("ToolSettledCount"), Handlers.ToolSettledCount, 1);
			(void)TestFalse(TEXT("WasBackgrounded"), Handlers.bSettledWasBackgrounded);
			(void)TestTrue(TEXT("AnswerReady"), Answer.IsReady());
		});

		It(TEXT("answers with the tool's result when the tool settles inside the window"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run();

			SettleTool(MakeValue(ToolSucceeded));

			if (!TestTrue(TEXT("AnswerReady"), Answer.IsReady()))
			{
				return;
			}
			(void)TestTrue(TEXT("AnswerSucceeded"), Answer.Get().HasValue());
			(void)TestEqual(TEXT("WindowExpiredCount"), Handlers.WindowExpiredCount, 0);
			if (!TestEqual(TEXT("ToolSettledCount"), Handlers.ToolSettledCount, 1))
			{
				return;
			}
			(void)TestFalse(TEXT("WasBackgrounded"), Handlers.bSettledWasBackgrounded);
			if (!TestTrue(TEXT("SettledResultSet"), Handlers.SettledResult.IsSet()))
			{
				return;
			}
			(void)TestEqual(
				TEXT("SettledResult"), Handlers.SettledResult->GetValue(), ToolSucceeded);
		});

		It(TEXT("fails the caller's answer when the tool fails inside the window"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run();

			SettleTool(MakeError(ToolFailed));

			if (!TestTrue(TEXT("AnswerReady"), Answer.IsReady()))
			{
				return;
			}
			if (!TestTrue(TEXT("AnswerFailed"), Answer.Get().HasError()))
			{
				return;
			}
			(void)TestEqual(TEXT("AnswerError"), Answer.Get().GetError(), ToolFailed);
		});

		It(TEXT("stops the window from firing once the tool has settled"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run();

			SettleTool(MakeValue(ToolSucceeded));
			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 2.0f);

			// Answered exactly once: the window is gone, and the claim would refuse it
			// even if it fired.
			(void)TestEqual(TEXT("WindowExpiredCount"), Handlers.WindowExpiredCount, 0);
			(void)TestEqual(TEXT("ToolSettledCount"), Handlers.ToolSettledCount, 1);
		});

		It(TEXT("reports the call as backgrounded when the window expires first"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run();

			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 2.0f);

			(void)TestEqual(TEXT("WindowExpiredCount"), Handlers.WindowExpiredCount, 1);
			(void)TestEqual(TEXT("ToolSettledCount"), Handlers.ToolSettledCount, 0);
		});

		It(TEXT("answers the caller successfully when the window expires"), [this]
		{
			// The caller advances on a backgrounded call rather than treating it as a
			// failure, so the message's remaining tool calls still run.
			TFuture<TValueOrError<void, FString>> Answer = Run();

			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 2.0f);

			if (!TestTrue(TEXT("AnswerReady"), Answer.IsReady()))
			{
				return;
			}
			(void)TestTrue(TEXT("AnswerSucceeded"), Answer.Get().HasValue());
		});

		It(TEXT("reports the tool's outcome when it settles after the window expired"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run();

			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 2.0f);
			SettleTool(MakeValue(ToolSucceeded));

			if (!TestEqual(TEXT("ToolSettledCount"), Handlers.ToolSettledCount, 1))
			{
				return;
			}
			(void)TestTrue(TEXT("WasBackgrounded"), Handlers.bSettledWasBackgrounded);
			if (!TestTrue(TEXT("SettledResultSet"), Handlers.SettledResult.IsSet()))
			{
				return;
			}
			(void)TestEqual(
				TEXT("SettledResult"), Handlers.SettledResult->GetValue(), ToolSucceeded);
		});

		It(TEXT("reports a backgrounded tool's failure as its outcome"), [this]
		{
			TFuture<TValueOrError<void, FString>> Answer = Run();

			FTSTicker::GetCoreTicker().Tick(WindowSeconds * 2.0f);
			SettleTool(MakeError(ToolFailed));

			if (!TestEqual(TEXT("ToolSettledCount"), Handlers.ToolSettledCount, 1))
			{
				return;
			}
			(void)TestTrue(TEXT("WasBackgrounded"), Handlers.bSettledWasBackgrounded);
			if (!TestTrue(TEXT("SettledResultSet"), Handlers.SettledResult.IsSet()))
			{
				return;
			}
			(void)TestTrue(TEXT("SettledFailed"), Handlers.SettledResult->HasError());
			// The caller was answered successfully when the window expired; a backgrounded
			// failure arriving later must not reopen that answer.
			if (!TestTrue(TEXT("AnswerReady"), Answer.IsReady()))
			{
				return;
			}
			(void)TestTrue(TEXT("AnswerSucceeded"), Answer.Get().HasValue());
		});
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
