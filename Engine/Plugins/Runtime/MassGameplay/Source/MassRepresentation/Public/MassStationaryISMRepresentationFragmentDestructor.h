// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "MassEntityQuery.h"
#include "MassObserverProcessor.h"
#include "MassStationaryISMRepresentationFragmentDestructor.generated.h"

#define UE_API MASSREPRESENTATION_API


/** 
 * This class is responsible for cleaning up ISM instances visualizing stationary entities
 */
UCLASS(MinimalAPI)
class UMassStationaryISMRepresentationFragmentDestructor : public UMassObserverProcessor
{
	GENERATED_BODY()
public:
	UE_API UMassStationaryISMRepresentationFragmentDestructor();

protected:
	UE_API virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	UE_API virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery EntityQuery;
};

#undef UE_API
