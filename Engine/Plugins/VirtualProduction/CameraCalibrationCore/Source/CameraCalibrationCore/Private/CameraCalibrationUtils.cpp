// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "CameraCalibrationUtils.h"

#include "Math/UnrealMathUtility.h"

bool FCameraCalibrationUtils::IsNearlyEqual(const FTransform& A, const FTransform& B, float MaxLocationDelta, float MaxAngleDeltaDegrees)
{
	// Location check

	const float LocationDeltaInCm = (B.GetLocation() - A.GetLocation()).Size();

	if (LocationDeltaInCm > MaxLocationDelta)
	{
		return false;
	}

	// Rotation check

	const float AngularDistanceRadians = FMath::Abs(A.GetRotation().AngularDistance(B.GetRotation()));

	if (AngularDistanceRadians > FMath::DegreesToRadians(MaxAngleDeltaDegrees))
	{
		return false;
	}

	return true;
}

