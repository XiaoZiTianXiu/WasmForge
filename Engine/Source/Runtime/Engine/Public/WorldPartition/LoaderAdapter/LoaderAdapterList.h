// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "WorldPartition/WorldPartitionActorLoaderInterface.h"

#if WITH_EDITOR
/** Base class for actor loaders that contains a specific list of actors */
class FLoaderAdapterList : public IWorldPartitionActorLoaderInterface::ILoaderAdapter
{
public:
	ENGINE_API FLoaderAdapterList(UWorld* InWorld);
	virtual ~FLoaderAdapterList() = default;

	const TSet<FWorldPartitionHandle>& GetActors() const { return Actors; }

protected:
	//~ Begin ILoaderAdapter interface
	ENGINE_API virtual void ForEachActor(TFunctionRef<void(const FWorldPartitionHandle&)> InOperation) const override;
	//~ End ILoaderAdapter interface

private:
	ENGINE_API void HandleActorContainer(const FWorldPartitionHandle& InActor, TFunctionRef<void(const FWorldPartitionHandle&)> InOperation) const;

protected:

	TSet<FWorldPartitionHandle> Actors;
};
#endif
