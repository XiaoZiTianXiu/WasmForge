// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GeometryCollection/Facades/PointsFacade.h"
#include "GeometryCollection/ManagedArrayCollection.h"

#include "DataflowPoints.generated.h"

/** 
* Represents a pointcloud with attributes for dataflow
* Data stored in Points group
*/
USTRUCT()
struct FDataflowPoints
{
	GENERATED_USTRUCT_BODY()

public:
	DATAFLOWCORE_API const GeometryCollection::Facades::FPointsFacade GetPointsFacade() const;
	DATAFLOWCORE_API GeometryCollection::Facades::FPointsFacade GetPointsFacade();

	DATAFLOWCORE_API void Set(const FManagedArrayCollection& InCollection);
	DATAFLOWCORE_API void Set(FManagedArrayCollection& InCollection);

private:
	UPROPERTY() 
	FManagedArrayCollection Collection;
};
