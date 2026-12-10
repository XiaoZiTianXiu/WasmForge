// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UnrealEngine.h"

/**
 * An IEngineLoop that does nothing, for a host that drives the engine itself rather than
 * running FEngineLoop. UEngine keeps a raw IEngineLoop* and calls back into it for frame
 * pacing and pending-object cleanup, neither of which applies without a tick loop, so the
 * host needs an instance that outlives the engine object rather than a null pointer.
 */
class FUCNullEngineLoop : public IEngineLoop
{
public:

	virtual int32 Init() override
	{
		return 0;
	}

	virtual void Tick() override
	{
	}

	virtual void ClearPendingCleanupObjects() override
	{
	}
};
