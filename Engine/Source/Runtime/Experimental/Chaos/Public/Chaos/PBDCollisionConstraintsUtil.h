// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/ExternalCollisionData.h"
#include "Chaos/PBDCollisionConstraints.h"
#include "Chaos/CollisionResolutionTypes.h"

namespace Chaos
{
	void CHAOS_API ComputeHashTable(const TArray<Chaos::FPBDCollisionConstraint>& ConstraintsArray,
									const FBox& BoundingBox, TMultiMap<int32, int32>& HashTableMap, const Chaos::FReal SpatialHashRadius);

	void CHAOS_API ComputeHashTable(const TArray<FCollidingData>& CollisionsArray,
									const FBox& BoundingBox, TMultiMap<int32, int32>& HashTableMap, const Chaos::FReal SpatialHashRadius);

	void CHAOS_API ComputeHashTable(const TArray<FCollidingDataExt>& CollisionsArray,
									const FBox& BoundingBox, TMultiMap<int32, int32>& HashTableMap, const Chaos::FReal SpatialHashRadius);

	void CHAOS_API ComputeHashTable(const TArray<FVector>& ParticleArray, const FBox& BoundingBox, 
									TMultiMap<int32, int32>& HashTableMap, const float SpatialHashRadius);

	void CHAOS_API ComputeHashTable(const TArray<FBreakingData>& BreakingsArray,
									const FBox& BoundingBox, TMultiMap<int32, int32>& HashTableMap, const Chaos::FReal SpatialHashRadius);

	void CHAOS_API ComputeHashTable(const TArray<FBreakingDataExt>& BreakingsArray,
									const FBox& BoundingBox, TMultiMap<int32, int32>& HashTableMap, const Chaos::FReal SpatialHashRadius);
}
