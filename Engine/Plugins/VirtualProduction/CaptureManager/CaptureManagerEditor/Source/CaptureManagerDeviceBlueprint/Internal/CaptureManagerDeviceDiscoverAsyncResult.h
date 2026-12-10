// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureCancellableAsyncResult.h"

#include "CaptureManagerDeviceTypes.h"

#include "CaptureManagerDeviceDiscoverAsyncResult.generated.h"

/** Pending result of DiscoverDevices. */
UCLASS(MinimalAPI)
class UCaptureManagerDeviceDiscoverAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:
	/** Completes the result successfully. */
	bool SetValue(FCaptureManagerDiscoverDevicesResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Devices that replied; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FCaptureManagerDiscoverDevicesResult Value;
};
