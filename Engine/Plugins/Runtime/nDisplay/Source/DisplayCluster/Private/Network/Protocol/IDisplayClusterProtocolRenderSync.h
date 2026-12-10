// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Network/DisplayClusterNetworkTypes.h"


/**
 * Rendering synchronization protocol.
 * Used to synchronize frame presentation on RHI thread.
 */
class IDisplayClusterProtocolRenderSync
{
public:

	virtual ~IDisplayClusterProtocolRenderSync() = default;

public:

	/** Synchronize RHI thread on a network barrier */
	virtual EDisplayClusterCommResult SynchronizeOnBarrier() = 0;
};
