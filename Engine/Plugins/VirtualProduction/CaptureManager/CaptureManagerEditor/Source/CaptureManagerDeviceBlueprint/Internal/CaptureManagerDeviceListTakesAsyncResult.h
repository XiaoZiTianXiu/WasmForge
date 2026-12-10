// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureCancellableAsyncResult.h"

#include "CaptureManagerDeviceTypes.h"

#include "CaptureManagerDeviceListTakesAsyncResult.generated.h"

/** Pending result of ListDeviceTakes. */
UCLASS(MinimalAPI)
class UCaptureManagerDeviceListTakesAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:
	/** Completes the result successfully. */
	bool SetValue(FCaptureManagerListDeviceTakesResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** One page of takes; unset on failure. Check bTruncated for more pages. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FCaptureManagerListDeviceTakesResult Value;
};
