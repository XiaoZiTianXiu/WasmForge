// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Plane.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"

namespace UE::Anim::FootPlacement
{
	// Since we are calculating in world-space, when too far from the origin FMath::LinePlaneIntersection can introduce numerical error
	// and consider the line's start/end to be at the same location.
	// Use point-direction instead to avoid this
	// See UE-162275
	// A direction parallel to the plane, a zero direction or a plane without a normal has no finite intersection.
	// The point is returned unchanged in that case instead of dividing by zero.
	inline FVector PointDirectionPlaneIntersection(const FVector Point, const FVector Direction, const FPlane Plane)
	{
		const FVector::FReal DirectionDotNormal = Direction | Plane;
		if (FMath::Abs(DirectionDotNormal) <= UE_DELTA)
		{
			return Point;
		}

		return
			Point
			+ Direction
			* ((Plane.W - (Point | Plane)) / DirectionDotNormal);
	}
}
