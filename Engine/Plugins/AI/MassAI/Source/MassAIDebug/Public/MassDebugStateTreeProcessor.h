// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "MassDebugStateTreeProcessor.generated.h"

#define UE_API MASSAIDEBUG_API

struct FMassEntityManager;
struct FMassEntityQuery;
struct FMassExecutionContext;

UCLASS(MinimalAPI)
class UMassDebugStateTreeProcessor : public UMassProcessor
{
	GENERATED_BODY()

protected:
	UE_API UMassDebugStateTreeProcessor();

	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

#undef UE_API
