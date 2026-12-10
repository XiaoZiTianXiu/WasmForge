// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/CollisionQueryFilterCallback.h"

struct FHitResult;

class UE_DEPRECATED(5.8, "This was unused and will be removed") FCollisionStructure
{
	TArray<bool>					ValidFlag;
	TArray<FBox>					Bounds;
	TArray<FKAggregateGeom>			Geom;
	TArray<FTransform>				Transform;
	TArray<FCollisionFilterData>	QueryFilter;
	TArray<FCollisionFilterData>	SimFilter;

	TArray<int32>					FreeList;

	FCollisionStructure();
	~FCollisionStructure() {}

public:
	int32 CreateCollisionEntry(const FKAggregateGeom& InGeom, const FTransform& InTransform, const FCollisionFilterData& InQueryFilter, const FCollisionFilterData& InSimFilter);

	void DestroyCollisionEntry(int32 EntryIndex);

	void SetEntryTransform(int32 EntryIndex, const FTransform& InTransform);

	bool RaycastSingle(const FVector& Start, const FVector& End, FHitResult& OutHit, const FCollisionFilterData& QueryFilter);

	bool EntryIsValid(int32 EntryIndex);

private:

	void UpdateBounds(int32 EntryIndex);
};