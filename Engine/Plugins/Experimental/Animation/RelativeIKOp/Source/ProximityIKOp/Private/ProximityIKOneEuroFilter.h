// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProximityIKOneEuroFilter.generated.h"

/** Settings for the One Euro adaptive low-pass filter. */
USTRUCT(BlueprintType)
struct FProximityIKOneEuroSettings
{
	GENERATED_BODY()

	/** How quickly the filter reacts to fast motion. Higher = snappier tracking, lower = smoother but laggier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "One Euro Filter")
	double Responsiveness = 1.0;

	/** Smoothing amount when the correction is nearly still (Hz). Higher = less smoothing at rest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "One Euro Filter")
	double CutoffFrequency = 2.5;

	/** Smoothing on the speed estimate itself (Hz). Lower = stabler speed tracking. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "One Euro Filter")
	double VelocityCutoffFrequency = 15.0;
};


namespace ProximityIK
{
	
/** Velocity-adaptive scalar filter (One Euro method). */
struct FOneEuroScalarFilter
{
	double Update(double InValue, double InDeltaTime, const FProximityIKOneEuroSettings& InSettings);
	void Reset() { bIsFirstRun = true; }

private:
	static double AlphaFromHz(double InDeltaTime, double InFreqCutoffHz);
	static double ClampDeltaTime(double InDeltaTime);
	static double ClampFreqToFramerate(double InHz, double InDeltaTime);

	double PrevValue = 0.0;
	double PrevRawValue = 0.0;
	double PrevValueDerivative = 0.0;
	bool bIsFirstRun = true;
};

/** Velocity-adaptive 3D vector filter (applies One Euro independently per component). */
struct FOneEuroVectorFilter
{
	FVector Update(const FVector& InValue, double InDeltaTime, const FProximityIKOneEuroSettings& InSettings);
	void Reset(const FVector& InStartingValue);
	void Reset();

private:
	FOneEuroScalarFilter X;
	FOneEuroScalarFilter Y;
	FOneEuroScalarFilter Z;
};
		
}