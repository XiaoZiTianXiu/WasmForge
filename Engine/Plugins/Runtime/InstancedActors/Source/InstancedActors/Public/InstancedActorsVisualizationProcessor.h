// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassRepresentationProcessor.h"
#include "InstancedActorsVisualizationProcessor.generated.h"


/**
 * Tag required by Instanced Actors Visualization Processor to process given archetype. Removing the tag allows to support
 * disabling of processing for individual entities of given archetype.
 */
USTRUCT()
struct FInstancedActorsVisualizationProcessorTag : public FMassTag
{
	GENERATED_BODY();
};

UCLASS()
class UInstancedActorsVisualizationProcessor : public UMassVisualizationProcessor
{
	GENERATED_BODY()

protected:
	UInstancedActorsVisualizationProcessor();
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
};
