// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "MassCharacterTrajectoryTypes.h"

#include "CharacterTrajectoryToUAFProcessor.generated.h"

namespace UE::Mass::ProcessorGroupNames
{
inline const FName CharacterTrajectoryToUAF = FName(TEXT("CharacterTrajectoryToUAF"));
} // namespace UE::Mass::ProcessorGroupNames

UCLASS()
class UCharacterTrajectoryToUAFProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UCharacterTrajectoryToUAFProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};
