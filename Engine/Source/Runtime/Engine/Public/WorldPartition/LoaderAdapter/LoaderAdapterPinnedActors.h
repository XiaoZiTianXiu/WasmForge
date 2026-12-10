// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_EDITOR

#include "WorldPartition/LoaderAdapter/LoaderAdapterActorList.h"

class AActor;
class FWorldPartitionActorDesc;
class FWorldPartitionActorDescInstance;

class FLoaderAdapterPinnedActors : public FLoaderAdapterActorList
{
public:
	FLoaderAdapterPinnedActors(UWorld* InWorld)
		: FLoaderAdapterActorList(InWorld)
	{}

	UE_DEPRECATED(5.4, "Use FWorldPartitionActorDescInstance version instead")
	static bool SupportsPinning(FWorldPartitionActorDesc* InActorDesc) { return false;}

	static ENGINE_API bool SupportsPinning(FWorldPartitionActorDescInstance* InActorDescInstance);
	static ENGINE_API bool SupportsPinning(AActor* InActor);

protected:
	ENGINE_API virtual bool PassActorDescFilter(const FWorldPartitionHandle& ActorHandle) const override;
};

#endif
