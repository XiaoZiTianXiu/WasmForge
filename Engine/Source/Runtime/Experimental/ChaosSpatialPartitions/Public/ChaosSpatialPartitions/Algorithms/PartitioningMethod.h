// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

UE_EXPERIMENTAL(5.8, "The new spatial partition module is experimental")
namespace Chaos::SpatialPartition
{
	// Methods for partitioning objects when building a spatial partition.
	enum EPartitioningMethod
	{
		// Split using the spatial median (aabb center) of the object centers.
		CentroidSpatialMedian,
		// Split using the variance of the object centers.
		CentroidVariance,
		// Split using a surface area heuristic.
		SurfaceArea,
	};
} // namespace Chaos::SpatialPartition
