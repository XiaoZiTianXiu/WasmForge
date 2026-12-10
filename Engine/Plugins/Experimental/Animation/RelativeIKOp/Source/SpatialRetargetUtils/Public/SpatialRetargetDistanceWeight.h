// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SpatialRetargetDistanceWeight.generated.h"

UENUM(BlueprintType)
enum class ESpatialDistanceWeightMode : uint8
{
	Linear     UMETA(DisplayName = "Linear"),
	Quadratic  UMETA(DisplayName = "Quadratic"),
	Cubic      UMETA(DisplayName = "Cubic"),
	Quartic    UMETA(DisplayName = "Quartic"),
};

/**
 * Rational smooth step-down function.
 * Returns 1 at Distance=0, 0.5 at Distance=DistThreshold*DistHalfPointLambda, 0 at Distance>=DistThreshold.
 * Template parameter P controls curve order (1=linear, 2=quadratic, etc.).
 */
template<int P>
double RationalSmoothStepdown(double Distance, double DistThreshold, double DistHalfPointLambda)
{
	constexpr double kEps = UE_DOUBLE_SMALL_NUMBER;

	double x = FMath::Clamp(Distance / DistThreshold, 0., 1.);
	double a = FMath::Clamp(DistHalfPointLambda, kEps, 1.-kEps);
	const double ax = (1.0-a)*x;
	const double iax = a*(1.0-x);

	double r1 = ax;
	double r2 = iax;
	if constexpr (P > 1)
	{
		for (int i = 0; i < P - 1; ++i)
		{
			r1 *= ax;
			r2 *= iax;
		}
	}
	return (r2) / (r1 + r2);
}

/** Returns a distance-based weight in [0,1] using the specified falloff mode. */
inline double GetDistanceWeight(ESpatialDistanceWeightMode DistanceWeightMode, double Distance, double DistThreshold, double DistHalfPointLambda)
{
	switch (DistanceWeightMode)
	{
	case ESpatialDistanceWeightMode::Linear:
		return RationalSmoothStepdown<1>(Distance, DistThreshold, DistHalfPointLambda);
	case ESpatialDistanceWeightMode::Quadratic:
		return RationalSmoothStepdown<2>(Distance, DistThreshold, DistHalfPointLambda);
	case ESpatialDistanceWeightMode::Cubic:
		return RationalSmoothStepdown<3>(Distance, DistThreshold, DistHalfPointLambda);
	case ESpatialDistanceWeightMode::Quartic:
		return RationalSmoothStepdown<4>(Distance, DistThreshold, DistHalfPointLambda);
	default:
		return (Distance > DistThreshold) ? 0.0 : 1.0;
	}
}
