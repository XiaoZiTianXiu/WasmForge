// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/ThreadSingleton.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"


/**
 * Per-thread communication context
 *
 * This container is used to pass any data from the failover controller to the cluster controller.
 */
struct FDisplayClusterCtrlContext
	: public TThreadSingleton<FDisplayClusterCtrlContext>
{
	/** If set, this node must be addressed during the current request. */
	TOptional<FName> TargetNodeId;

	/** Holds ID of a client set to use in the GP barrier sync transactions. */
	TOptional<int32> GPBClientId;
};
