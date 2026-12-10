// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InstancedActorsDebug.h"
#if WITH_INSTANCEDACTORS_DEBUG || UE_INSTANCEDACTORS_FORCE_DEBUG_DRAWING
#include "MassEntityQuery.h"
#endif
#include "MassProcessor.h"
#include "InstancedActorsDebugProcessor.generated.h"


UCLASS()
class UInstancedActorsDebugProcessor : public UMassProcessor
{
	GENERATED_BODY()

protected:
	UInstancedActorsDebugProcessor();

	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;

	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

#if WITH_INSTANCEDACTORS_DEBUG || UE_INSTANCEDACTORS_FORCE_DEBUG_DRAWING
	/**
	 *  The query used when drawing instanced actors at Detailed batch LOD
	 *  (see UE::InstancedActors::Debug::bDebugDrawDetailedCurrentRepresentation)
	 */
	FMassEntityQuery DetailedLODEntityQuery;

	/** The query used when "debug all entities" is enabled (see UE::InstancedActors::Debug::bDebugDrawAllEntities)*/
	FMassEntityQuery DebugAllEntityQuery;
#endif
};
