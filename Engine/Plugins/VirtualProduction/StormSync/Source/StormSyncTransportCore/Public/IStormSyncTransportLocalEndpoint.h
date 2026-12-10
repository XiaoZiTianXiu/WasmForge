// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FMessageEndpoint;

/**
 * Interface representing a local endpoint you can send from for Storm Sync
 */
class IStormSyncTransportLocalEndpoint : public TSharedFromThis<IStormSyncTransportLocalEndpoint, ESPMode::ThreadSafe>
{
public:
	/** Virtual destructor */
	virtual ~IStormSyncTransportLocalEndpoint() = default;

	/** Returns whether message endpoint is currently active */
	virtual bool IsRunning() const = 0;

	/** Returns underlying message endpoint implemented by the local endpoint provider */
	virtual TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> GetMessageEndpoint() const = 0;
};
