// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldPartition/WorldPartitionActorLoaderInterface.h"

class FHLODActorDesc;

class FLoaderAdapterHLOD : public IWorldPartitionActorLoaderInterface::ILoaderAdapter
{
public:
	FLoaderAdapterHLOD(UWorld* InWorld);

protected:
	//~ Begin ILoaderAdapter interface
	virtual void ForEachActor(TFunctionRef<void(const FWorldPartitionHandle&)> InOperation) const override;
	virtual bool PassActorDescFilter(const FWorldPartitionHandle& ActorHandle) const override;
	//~ End ILoaderAdapter interface
};
