// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassObserverProcessor.h"
#include "MassCharacterReplicationDestructionObserver.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

// Temporary workaround to deal with cleanup not running in UMassReplicationProcessor
// after last entity of an archetype got destroyed.
// TODO: review entity removal architecture in MassReplication for a general fix
UCLASS(MinimalAPI, meta = (DisplayName = "Character Replication Destruction Observer"))
class UMassCharacterReplicationDestructionObserver : public UMassObserverProcessor
{
	GENERATED_BODY()

public:
	UE_API UMassCharacterReplicationDestructionObserver();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

#undef UE_API
