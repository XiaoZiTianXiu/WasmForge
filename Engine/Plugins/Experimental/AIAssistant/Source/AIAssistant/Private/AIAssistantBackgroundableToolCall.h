// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>

#include "Async/Future.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

namespace UE::AIAssistant
{
	/**
	 * Runs a tool call and gets its result back to the caller, even when the tool
	 * outlasts how long the caller is willing to wait for it.
	 *
	 * The call is answered once, by whichever comes first: the tool finishing, or the
	 * window running out. If the window runs out first, the tool keeps going and its
	 * result is reported separately when it lands.
	 */
	class FBackgroundableToolCall
		: public TSharedFromThis<FBackgroundableToolCall, ESPMode::ThreadSafe>
	{
	public:
		using FOnToolSettled = TUniqueFunction<void(
			const TValueOrError<FString, FString>& ToolResult, bool bWasBackgrounded)>;

		/** Answers the call if neither side did, so the caller's future is never dropped. */
		~FBackgroundableToolCall();

		/**
		 * Start a tool call and wait up to BlockingWindowSeconds for it to finish.
		 *
		 * Each call starts one tool call. The object it creates looks after itself and
		 * goes away once the tool and the timer are both finished with it, so the caller
		 * only holds the returned future.
		 *
		 * Both handlers run on the game thread, so they may touch editor state directly.
		 *
		 * @param ToolFuture The tool's result. A tool that has already finished is
		 *        reported straight away, with no waiting and no timer.
		 * @param bEnableBackgrounding Whether the call may be backgrounded at all. When
		 *        false no window is armed, OnWindowExpired never runs, and the call is
		 *        answered only by the tool finishing however long that takes -
		 *        BlockingWindowSeconds is then unused.
		 * @param BlockingWindowSeconds How long to wait for the tool before answering the
		 *        caller without it. Ignored when bEnableBackgrounding is false.
		 * @param OnWindowExpired The wait ran out: the call is answered now, and the tool
		 *        carries on running.
		 * @param OnToolSettled The tool finished. Its bWasBackgrounded is true when the
		 *        wait had already run out, so this result is arriving late rather than
		 *        being the answer.
		 * @return The caller's answer: the tool's result if it finished in time, success
		 *         if the wait ran out first, or AbandonedMessage as an error if the call
		 *         was dropped before either happened.
		 */
		static TFuture<TValueOrError<void, FString>> Run(
			TFuture<TValueOrError<FString, FString>>&& ToolFuture,
			bool bEnableBackgrounding,
			float BlockingWindowSeconds,
			TUniqueFunction<void()>&& OnWindowExpired,
			FOnToolSettled&& OnToolSettled);

		/**
		 * Not an FString: a static one would be built when the module loads and torn
		 * down during static destruction, after the log and the allocator have gone.
		 */
		static constexpr TCHAR AbandonedMessage[] =
			TEXT("Tool call abandoned before it was answered");

	private:
		FBackgroundableToolCall(
			bool bInBackgroundingEnabled,
			TUniqueFunction<void()>&& InOnWindowExpired,
			FOnToolSettled&& InOnToolSettled);

		/** Elect the side that reports this call's outcome. True for the first caller only. */
		bool ClaimReporter();

		/**
		 * Settle the caller's answer, at most once.
		 *
		 * Separate from ClaimReporter: the tool claims on the thread it settled on and
		 * the value is set later on the game thread, so a claim is not proof of an answer.
		 */
		void SettleAnswer(TValueOrError<void, FString>&& Result);

		/** The window elapsed. Always on the game thread. */
		void OnWindowExpired();

		/** The tool settled, on whatever thread finished it. */
		void OnToolSettled(const TValueOrError<FString, FString>& ToolResult);

		TUniqueFunction<void()> WindowExpiredHandler;
		FOnToolSettled ToolSettledHandler;
		// Whether this call was allowed to background. Retained so the paths that only exist
		// for backgrounding can assert they are never reached with it disabled.
		const bool bBackgroundingEnabled;
		std::atomic<bool> bReporterClaimed = false;
		std::atomic<bool> bAnswerSettled = false;
		// Written before the tool's continuation is attached and read from it afterwards;
		// attaching the continuation is what publishes it to the settling thread.
		FTSTicker::FDelegateHandle BackgroundTicker;
		TPromise<TValueOrError<void, FString>> Answer;
	};
}
