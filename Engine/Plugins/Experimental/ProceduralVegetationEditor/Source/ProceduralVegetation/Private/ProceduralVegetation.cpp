// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProceduralVegetation.h"

namespace PV
{
	const static FName DefaultGraphName = TEXT("ProceduralVegetationGraph");
};

void UProceduralVegetationGraph::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITOR
	if (HasAllFlags(RF_Transactional) == false)
	{
		SetFlags(RF_Transactional);
	}
#endif
}

void UProceduralVegetation::CreateGraph(const UProceduralVegetationGraph* InGraph /*= nullptr*/)
{
	// The graph is a subobject of this asset, but PV subgraph nodes in other assets hold a direct
	// pointer to it through UPCGGraphInstance::Graph, so it has to be publicly referenceable or
	// saving the referencing asset fails with "Illegal reference to private object".
	if (InGraph)
	{
		Graph = DuplicateObject(InGraph, this);
		Graph->SetFlags(RF_Public | RF_Transactional);
	}
	else
	{
		Graph = NewObject<UProceduralVegetationGraph>(this, PV::DefaultGraphName, RF_Public | RF_Transactional);
	}
}

UProceduralVegetationInstance::UProceduralVegetationInstance(const FObjectInitializer& InObjectInitializer)
	: Super(InObjectInitializer)
{
	GraphInstance = InObjectInitializer.CreateDefaultSubobject<UProceduralVegetationGraphInstance>(this, TEXT("ProceduralVegetationGraphInstance"));
}

#if WITH_EDITOR
void UProceduralVegetationGraphInstance::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.Property && PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UProceduralVegetationGraphInstance, ProceduralVegetation))
	{
		SetGraph(ProceduralVegetation ? ProceduralVegetation->GetGraph() : nullptr);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}

#endif

void UProceduralVegetationInstance::PostLoad()
{
	Super::PostLoad();

	if (GraphInstance && GraphInstance->ProceduralVegetation)
	{
		GraphInstance->SetGraph(GraphInstance->ProceduralVegetation->GetGraph());
	}
}
