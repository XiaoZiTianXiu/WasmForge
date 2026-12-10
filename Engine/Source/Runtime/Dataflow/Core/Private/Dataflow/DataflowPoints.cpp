// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowPoints.h"
#include "GeometryCollection/Facades/PointsFacade.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowPoints)

const GeometryCollection::Facades::FPointsFacade FDataflowPoints::GetPointsFacade() const
{
	return GeometryCollection::Facades::FPointsFacade(Collection);
}

GeometryCollection::Facades::FPointsFacade FDataflowPoints::GetPointsFacade()
{
	return GeometryCollection::Facades::FPointsFacade(Collection);
}

void FDataflowPoints::Set(FManagedArrayCollection& InCollection) 
{ 
	InCollection.CopyTo(&Collection); 
}

void FDataflowPoints::Set(const FManagedArrayCollection& InCollection)
{
	InCollection.CopyTo(&Collection);
}

