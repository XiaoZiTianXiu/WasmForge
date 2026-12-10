// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"
#include "Containers/Array.h"
#include "Templates/Function.h"

class AActor;
class UWorld;
class ALandscapeProxy;
class ULandscapeInfo;
class ALandscapeStreamingProxy;
class ALandscapeProxy;
class ALocationVolume;

namespace LandscapeRegionUtils
{
	// Create a LocationVolume for a Region located at RegionCoordinate with a Box shape of dimension RegionSize
	ALocationVolume* CreateLandscapeRegionVolume(UWorld* World, ALandscapeProxy* ParentLandscapeActor, const FIntPoint& RegionCoordinate, double RegionSize);

	// Iterate over all Components grouping by Region
	void ForEachComponentByRegion(int32 RegionSize, const TArray<FIntPoint>& ComponentCoordinates, TFunctionRef<bool(const FIntPoint&, const TArray<FIntPoint>&)> RegionFn);

	// Load, Process (call RegionFn) and Unload the Region
	void ForEachRegion_LoadProcessUnload(ULandscapeInfo* LandscapeInfo, UWorld* World, TFunctionRef<bool(const FBox&, const TArray<ALandscapeProxy*>)> RegionFn);

	// Number of landscape regions in this landscape.
	int32 NumLandscapeRegions(ULandscapeInfo* InLandscapeInfo);
}
