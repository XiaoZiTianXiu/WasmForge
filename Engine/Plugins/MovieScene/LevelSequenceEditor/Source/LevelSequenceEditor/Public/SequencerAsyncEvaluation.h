// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

class UAsyncFunctionResult;
class UAsyncFunctionResultVoid;

namespace UE::Sequencer
{
	/** Completes the result. AfterWorldTick invokes it only after the call's capture step has ended. */
	using FAsyncCompletion = TUniqueFunction<void()>;

	/**
	 * Runs OnCompleted on the game thread after a world tick that began after this call, inside the
	 * result's undo-capture step, then ends the step and invokes the returned completion. OnAborted
	 * runs inside the step on cancellation (including the result being completed by someone else),
	 * on reaching the timeout before that world tick has run, or on engine exit; the result is then
	 * failed with the abort reason. When Slate is not running or TimeoutSeconds is not positive and
	 * finite, OnAborted runs and the result fails before this function returns. Callbacks must not
	 * complete the result themselves.
	 */
	LEVELSEQUENCEEDITOR_API void AfterWorldTick(
		UAsyncFunctionResult* Result,
		TUniqueFunction<FAsyncCompletion()>&& OnCompleted,
		TUniqueFunction<void()>&& OnAborted = {},
		double TimeoutSeconds = 10.0);

	/**
	 * Aborts every wait that has not finished, as if it were canceled with a shutdown reason, so no delegate
	 * registered by this module outlives it. Called when the Level Sequence Editor module shuts down.
	 */
	LEVELSEQUENCEEDITOR_API void AbortPendingEvaluations();

	/** Completes a void result after the next full world tick with no editing work of its own. */
	LEVELSEQUENCEEDITOR_API void CompleteAfterWorldTick(UAsyncFunctionResultVoid* Result, double TimeoutSeconds = 10.0);
}
