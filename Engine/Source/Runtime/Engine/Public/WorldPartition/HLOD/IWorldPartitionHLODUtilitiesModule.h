// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "WorldPartition/HLOD/IWorldPartitionHLODUtilities.h"

#if WITH_EDITOR

class IWorldPartitionHLODUtilitiesModule : public IModuleInterface
{
public:
	virtual IWorldPartitionHLODUtilities* GetUtilities() = 0;
};

#endif
