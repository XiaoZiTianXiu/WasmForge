// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

struct FAudioOutputDeviceInfo;

namespace Audio
{
	struct FAudioPlatformDeviceInfo;
}

namespace UE::Audio::OutputDevicePrivate
{
	/** Sets bIsCurrentDevice on the entry whose DeviceId is CurrentDeviceId and clears it on the rest. */
	void MarkCurrentOutputDevice(TArray<FAudioOutputDeviceInfo>& InOutDevices, const FString& CurrentDeviceId);

	/**
	 * True when the platform's current device is one of AcceptedDeviceIds: the requested device, or the logical devices
	 * of a requested aggregate. Empty means the system default device, judged by the current device's own flag.
	 */
	bool IsOnRequestedOutputDevice(const TArray<FString>& AcceptedDeviceIds, const ::Audio::FAudioPlatformDeviceInfo& CurrentDevice);
}
