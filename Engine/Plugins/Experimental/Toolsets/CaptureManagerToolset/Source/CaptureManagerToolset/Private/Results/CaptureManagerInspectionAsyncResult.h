// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"

#include "CaptureManagerInspectionTypes.h"

#include "CaptureManagerInspectionAsyncResult.generated.h"

/**
 * Pending result of InspectCapturedTake.
 *
 * The inspection runs on a worker thread because resolving an archive and parsing its manifest touches
 * the file system, which must not block the game thread. The call is still self-contained: this single
 * result resolves the complete inspection payload, so there is no status, poll, or cancel verb to call.
 *
 * A successful inspection delivers Value with field-level Findings. A call-level failure completes
 * through the inherited Error string; Value is not delivered on that path. The inherited Error string
 * carries the call-level failure; field-level details remain in Value.Findings.
 */
UCLASS()
class UCaptureManagerInspectionAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/**
	 * The completed inspection payload for a successful call. Missing optional metadata is represented by
	 * its native default and explained by findings when actionable.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FCaptureManagerCapturedTakeInspection Value;

	/** Completes the call successfully with the fully populated inspection payload. */
	void SetValue(FCaptureManagerCapturedTakeInspection&& InValue);
};
