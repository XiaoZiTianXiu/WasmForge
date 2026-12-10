// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureCancellableAsyncResult.h"

#include "CaptureManagerDeviceTypes.h"

#include "CaptureManagerDeviceDownloadAsyncResult.generated.h"

/** Pending result of DownloadDeviceTakes. */
UCLASS(MinimalAPI)
class UCaptureManagerDeviceDownloadAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:
	/** Completes the result successfully. */
	bool SetValue(FCaptureManagerBatchDownloadTakesResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Batch outcome, including partial failure, a lost connection and cancellation; check ErrorCode and each take's Status. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FCaptureManagerBatchDownloadTakesResult Value;
};
