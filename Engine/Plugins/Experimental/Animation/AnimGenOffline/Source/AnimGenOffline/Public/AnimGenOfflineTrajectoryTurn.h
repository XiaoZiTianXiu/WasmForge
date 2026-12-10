// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"

#define UE_API ANIMGENOFFLINE_API

class USplineComponent;

namespace UE::AnimGenOffline
{
	// The fastest turn on the spot a trajectory may ask for, in degrees per second. A faster turn is refused.
	inline constexpr double MaxTrajectoryTurnRate = 360.0;

	// The largest angle one turn on the spot may have, in degrees, which is one full turn to either side. A larger turn is refused.
	inline constexpr double MaxTrajectoryTurnAngle = 360.0;

	// The yaw a rail adds to the facing of its path over time, as linear keys. Times are seconds from the start of the section,
	// offsets are degrees, clockwise seen from above.
	struct FTrajectoryFacingOffsetKeys
	{
		TArray<double> TimesInSeconds;
		TArray<float> YawOffsets;

		UE_API void Reset();

		// Adds a key behind the last one. A key at the time of the key before it replaces the value of that key.
		UE_API void AddKey(double TimeInSeconds, double YawOffset);

		// Whether the keys turn the character at any time. Keys that are all zero do not.
		UE_API bool HasTurn() const;

		// The offset at a time, by the linear interpolation the keys are written with.
		UE_API double Evaluate(double TimeInSeconds) const;
	};

	// The time a turn on the spot adds to the standing time: its duration when it has an angle and nothing without one.
	UE_API double GetTurnStandingTime(double TurnAngle, double TurnDuration);

	// Checks one turn on the spot: an angle within MaxTrajectoryTurnAngle, and for an angle that is not zero a duration above zero
	// and a rate within MaxTrajectoryTurnRate. Returns false with the reason, which names the two settings.
	UE_API bool CheckTurn(double TurnAngle, double TurnDuration, const TCHAR* AngleName, const TCHAR* DurationName, FString& OutError);

	// Whether the rail the spline belongs to can turn its mount over time, which the rail actor of this plugin can.
	UE_API bool CanRailTurn(const USplineComponent& SplineComponent);

	// Turns offsets sampled SampleSpacing seconds apart into keys. A key is left out when the line between the keys around it
	// gives its sample within Tolerance degrees.
	UE_API void ReduceFacingOffsetSamples(TConstArrayView<double> SampleOffsets,
	                                      double SampleSpacing,
	                                      double Tolerance,
	                                      FTrajectoryFacingOffsetKeys& OutKeys);
}

#undef UE_API
