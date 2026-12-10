// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassObserverProcessor.h"
#include "MassEntityQuery.h"
#include "MassNetworkIDFragmentInitializer.generated.h"

/**
 * Observer that stamps a fresh NetID on each entity that gains FMassNetworkIDFragment on the
 * server / standalone side. Net-mode-gated to NM_Standalone | NM_DedicatedServer | NM_ListenServer;
 * does not run on NM_Client (where the NetID arrives from the wire and is written by whichever
 * client-side replication path received it).
 */
UCLASS(MinimalAPI)
class UMassNetworkIDFragmentInitializer : public UMassObserverProcessor
{
	GENERATED_BODY()
public:
	MASSNETWORK_API UMassNetworkIDFragmentInitializer();

protected:
	MASSNETWORK_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	MASSNETWORK_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};
