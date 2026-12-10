// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Box.h"

class UActorComponent;
template <class TClass> class TSubclassOf;

class AActor;

class FPaperGroupedSpriteUtilities
{
public:
	static void BuildHarvestList(const TArray<UObject*>& ObjectsToConsider, TSubclassOf<UActorComponent> HarvestClassType, TArray<UActorComponent*>& OutComponentsToHarvest, TArray<AActor*>& OutActorsToDelete);

	// Computes the enclosing bounding box of the specified components (using their individual bounds)
	static FBox ComputeBoundsForComponents(const TArray<UActorComponent*>& ComponentList);

	static void SplitSprites(const TArray<UObject*>& InObjectList);

	static void MergeSprites(const TArray<UObject*>& InObjectList);
};
