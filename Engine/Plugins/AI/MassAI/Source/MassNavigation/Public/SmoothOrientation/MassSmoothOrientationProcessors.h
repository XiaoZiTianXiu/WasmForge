// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "MassSmoothOrientationProcessors.generated.h"

#define UE_API MASSNAVIGATION_API

/**
 * Updates agent's orientation based on current movement.
 */
UCLASS(MinimalAPI)
class UMassSmoothOrientationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UE_API UMassSmoothOrientationProcessor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery HighResEntityQuery;
	FMassEntityQuery LowResEntityQuery_Conditional;
};

#undef UE_API
