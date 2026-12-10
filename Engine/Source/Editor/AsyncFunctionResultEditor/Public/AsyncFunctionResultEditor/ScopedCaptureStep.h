// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/NotNull.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"

namespace UE::AsyncFunctionResult
{

/**
 * Captures an async tool's edits into its call's undo buffer for the scope it lives in.
 *
 * The dispatch only brackets the tool function's own invocation, so a tool that edits from a
 * later tick opens a step around the edit. Close the scope before SetValue or SetError, since
 * publishing can dispatch the next tool call.
 *
 * Does nothing when no step can be opened (no context or capture buffer installed, or the
 * editor refuses) or when one is already open, and only closes a step it opened itself.
 *
 * Game thread only.
 */
class FScopedCaptureStep
{
public:
	/**
	 * @param InResult The tool's pending result, which must outlive this scope.
	 */
	explicit FScopedCaptureStep(TNotNull<UAsyncFunctionResult*> InResult)
		: Result(InResult)
		, bOpenedStep(
			InResult->GetToolCallContext() != nullptr && InResult->BeginCaptureStep())
	{
	}

	~FScopedCaptureStep()
	{
		if (bOpenedStep)
		{
			Result->EndCaptureStep();
		}
	}

	FScopedCaptureStep(const FScopedCaptureStep&) = delete;
	FScopedCaptureStep& operator=(const FScopedCaptureStep&) = delete;

private:
	UAsyncFunctionResult* Result;
	bool bOpenedStep;
};

} // namespace UE::AsyncFunctionResult
