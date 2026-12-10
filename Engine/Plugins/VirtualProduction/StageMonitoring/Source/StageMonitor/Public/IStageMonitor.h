// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "StageMessages.h"
#include "UObject/StructOnScope.h"


class IStageMonitorSession;

/**
 * Interface for the stage monitor. Users can get the instance from the stage monitor module
 */
class STAGEMONITOR_API IStageMonitor
{
public:

	virtual ~IStageMonitor() {}
	
	/**
	 * Returns true if monitor is actively listening for activities
	 */
	virtual bool IsActive() const = 0;
};
