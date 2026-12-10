// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterMediaSubsystem.h"

/**
 * Access to the media captures and inputs that the DisplayClusterMedia module created for this cluster node.
 * Game thread only.
 */
class IDisplayClusterMediaDevices
{
public:

	virtual ~IDisplayClusterMediaDevices() = default;

	/** The DisplayClusterMedia module's devices; null if the module isn't loaded. */
	static DISPLAYCLUSTERMEDIA_API IDisplayClusterMediaDevices* Get();

	/** Appends every capture (first) and input of this node to OutDevices. Adds nothing before media is initialized. */
	virtual void GetDevices(TArray<FDisplayClusterMediaDeviceInfo>& OutDevices) const = 0;

	/** Whether a device with this id exists. */
	virtual bool HasDevice(const FString& MediaId) const = 0;

	/**
	 * Whether this id is a capture whose media output has a synchronization policy. Synchronized captures share the
	 * policy's synchronization, so stopping one of them stalls the others.
	 */
	virtual bool IsSynchronizedCapture(const FString& MediaId) const = 0;

	/**
	 * Stops a device and suppresses its automatic restart (bStopped = true), or clears that and starts it (false).
	 * Returns false if no device has this id. Don't stop a synchronized capture (see IsSynchronizedCapture).
	 */
	virtual bool SetDeviceStoppedByRequest(const FString& MediaId, bool bStopped) = 0;
};
