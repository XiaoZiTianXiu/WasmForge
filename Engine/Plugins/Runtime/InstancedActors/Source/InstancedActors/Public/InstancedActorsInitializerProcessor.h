// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "InstancedActorsInitializerProcessor.generated.h"


class UInstancedActorsData;

USTRUCT()
struct FInstancedActorsMassSpawnData
{
	GENERATED_BODY()

	TWeakObjectPtr<UInstancedActorsData> InstanceData;
};

/** Initializes the fragments of all entities that fit the query specified in ConfigureQueries, which are all considered Instanced Actors. */
UCLASS()
class UInstancedActorsInitializerProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UInstancedActorsInitializerProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};
