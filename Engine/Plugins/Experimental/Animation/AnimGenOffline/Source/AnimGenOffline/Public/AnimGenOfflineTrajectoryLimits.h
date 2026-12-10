// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/UnrealMathUtility.h"

namespace UE::AnimGenOffline
{
	// The longest path a trajectory generator builds, in cm, and the longest time a trajectory may take, in seconds.
	inline constexpr double MaxTrajectoryPathLength = 1.0e6;
	inline constexpr double MaxTrajectoryDurationSeconds = 3600.0;

	// The largest coordinate a waypoint may have, in cm. This is 100 km from the origin.
	inline constexpr double MaxTrajectoryCoordinate = 1.0e7;

	// A speed at or below this many cm per second counts as no speed. The waypoint generator then keeps the duration the
	// section has. The straight and circular generators refuse it where the speed decides the duration.
	inline constexpr double MinTrajectorySpeed = UE_DOUBLE_KINDA_SMALL_NUMBER;
}
