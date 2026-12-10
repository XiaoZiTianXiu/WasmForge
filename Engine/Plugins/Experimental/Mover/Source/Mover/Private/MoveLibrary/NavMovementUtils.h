// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector.h"

struct FNavLocation;
class INavigationDataInterface;
class UObject;

class NavMovementUtils
{
	public:
	
	static bool CalculateNavMeshNormal(const FNavLocation& Location, FVector& OutNormal, const INavigationDataInterface* NavData, UObject* LogOwner = nullptr);
};