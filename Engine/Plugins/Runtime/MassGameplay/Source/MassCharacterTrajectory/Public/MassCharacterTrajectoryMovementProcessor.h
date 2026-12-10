// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "MassCharacterTrajectoryMovementProcessor.generated.h"

struct FMassExecutionContext;

/** Moves the character along the generated trajectory.
 *  Requires FCharacterTrajectoryMovementTag (added by UCharacterTrajectoryMovementTrait). */
UCLASS(MinimalAPI)
class UCharacterTrajectoryToMovementProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	MASSCHARACTERTRAJECTORY_API UCharacterTrajectoryToMovementProcessor();

protected:
	MASSCHARACTERTRAJECTORY_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	MASSCHARACTERTRAJECTORY_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
