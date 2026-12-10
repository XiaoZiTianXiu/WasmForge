// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_EDITOR
#include "CoreMinimal.h"
#include "WorldPartition/LoaderAdapter/LoaderAdapterList.h"

/** Loader adapter that contains an actor list. */
class FLoaderAdapterActorList: public FLoaderAdapterList
{
public:
	ENGINE_API FLoaderAdapterActorList(UWorld* InWorld);

	ENGINE_API void AddActors(const TArray<FGuid>& ActorGuids);
	ENGINE_API void AddActors(const TArray<FWorldPartitionHandle>& ActorHandles);

	ENGINE_API void RemoveActors(const TArray<FGuid>& ActorGuids);
	ENGINE_API void RemoveActors(const TArray<FWorldPartitionHandle>& ActorHandles);

	ENGINE_API bool ContainsActor(const FGuid& ActorGuid) const;
	ENGINE_API bool ContainsActor(const FWorldPartitionHandle& ActorHandle) const;

protected:
	//~ Begin IWorldPartitionActorLoaderInterface::ILoaderAdapterList interface
	ENGINE_API virtual bool PassActorDescFilter(const FWorldPartitionHandle& ActorHandle) const override;
	//~ End IWorldPartitionActorLoaderInterface::ILoaderAdapterList interface

	TSet<FWorldPartitionHandle> ActorsToRemove;
};
#endif
