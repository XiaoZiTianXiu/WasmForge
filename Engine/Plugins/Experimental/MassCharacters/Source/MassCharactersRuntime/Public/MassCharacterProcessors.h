// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassObserverProcessor.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "MassCharacterProcessors.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

/**
 * 
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Character Smooth Replication Transform"))
class UMassCharacterSmoothReplicationTransformProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UE_API UMassCharacterSmoothReplicationTransformProcessor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

UCLASS(MinimalAPI, meta = (DisplayName = "Character Instance Updater"))
class UMassCharacterInstanceProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UE_API UMassCharacterInstanceProcessor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

UCLASS(MinimalAPI, meta = (DisplayName = "Character Instanced Animation Calculator"))
class UMassCharacterInstancedAnimationCalculatorProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UE_API UMassCharacterInstancedAnimationCalculatorProcessor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

UCLASS(MinimalAPI, meta = (DisplayName = "Character Instanced Animation Updater"))
class UMassCharacterInstancedAnimationProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UE_API UMassCharacterInstancedAnimationProcessor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

// Observes FMassCharacterVisualizationFragment removal to clean up ISKM instances in the
// representation subsystem when a Mass Character entity is destroyed. The base
// UMassRepresentationFragmentDestructor only handles actor-based representations.
UCLASS(MinimalAPI, meta = (DisplayName = "Character Visualization Instance Remover"))
class UMassCharacterVisualizationInstanceRemover : public UMassObserverProcessor
{
	GENERATED_BODY()
public:
	UE_API UMassCharacterVisualizationInstanceRemover();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

UCLASS(MinimalAPI, meta = (DisplayName = "Character Pawn Replication Filter"))
class UMassCharacterPawnReplicationFilterProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UE_API UMassCharacterPawnReplicationFilterProcessor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	/** Wipes per-entity ConnectionId-keyed state queued by the subsystem since the last tick. */
	void CleanupStaleConnectionIds(FMassExecutionContext& Context, bool bHasEntities);

	FMassEntityQuery EntityQuery;
};



#undef UE_API
