// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartitionHLODUtilitiesModule.h"
#include "Modules/ModuleManager.h"

#include "WorldPartition/HLOD/Utilities/WorldPartitionHLODUtilities.h"

IMPLEMENT_MODULE(FWorldPartitionHLODUtilitiesModule, WorldPartitionHLODUtilities);

void FWorldPartitionHLODUtilitiesModule::StartupModule()
{
	Utilities = nullptr;
}

void FWorldPartitionHLODUtilitiesModule::ShutdownModule()
{
	if (Utilities)
	{
		delete Utilities;
		Utilities = nullptr;
	}
}

IWorldPartitionHLODUtilities* FWorldPartitionHLODUtilitiesModule::GetUtilities()
{
	if (Utilities == nullptr)
	{
		Utilities = new FWorldPartitionHLODUtilities();
	}

	return Utilities;
}
