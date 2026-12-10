// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProximityIKOneEuroFilter.h"

#include "Math/Vector.h"

namespace ProximityIK
{
	double FOneEuroScalarFilter::Update(
		double InValue,
		double InDeltaTime,
		const FProximityIKOneEuroSettings& InSettings)
	{
		auto LowPass = [](const double InPrev, const double InCurrent, const double InAlpha) -> double
			{
				return InAlpha * InCurrent + (1.0 - InAlpha) * InPrev;
			};

		if (bIsFirstRun)
		{
			PrevValue = PrevRawValue = InValue;
			PrevValueDerivative = 0.0;
			bIsFirstRun = false;
		}

		const double Dt = ClampDeltaTime(InDeltaTime);

		// Derivative of the signal
		const double Derivative = (InValue - PrevRawValue) / Dt;
		PrevRawValue = InValue;
		const double VelCutoff = ClampFreqToFramerate(InSettings.VelocityCutoffFrequency, Dt);
		const double LPDerivative = LowPass(PrevValueDerivative, Derivative, AlphaFromHz(Dt, VelCutoff));
		PrevValueDerivative = LPDerivative;

		// Adaptive cutoff based on signal speed
		const double BaseCutoff = ClampFreqToFramerate(InSettings.CutoffFrequency, Dt);
		const double Cutoff = BaseCutoff + InSettings.Responsiveness * FMath::Abs(LPDerivative);

		// Filter the signal
		const double Result = LowPass(PrevValue, InValue, AlphaFromHz(Dt, Cutoff));
		PrevValue = Result;
		return Result;
	}

	double FOneEuroScalarFilter::AlphaFromHz(double InDeltaTime, double InFreqCutoffHz)
	{
		const double OmegaDt = 2.0 * PI * InFreqCutoffHz * InDeltaTime;
		return OmegaDt / (1.0 + OmegaDt);
	}

	double FOneEuroScalarFilter::ClampDeltaTime(double InDeltaTime)
	{
		constexpr double MAX_DELTATIME = 1.0 / 15.0;
		constexpr double MIN_DELTATIME = 1.0 / 240.0;
		return FMath::Clamp(InDeltaTime, MIN_DELTATIME, MAX_DELTATIME);
	}

	double FOneEuroScalarFilter::ClampFreqToFramerate(double InHz, double InDeltaTime)
	{
		const double NyquistFreq = 0.5 / InDeltaTime;
		return FMath::Min(InHz, NyquistFreq * 0.95);
	}

	FVector FOneEuroVectorFilter::Update(const FVector& InValue, double InDeltaTime, const FProximityIKOneEuroSettings& InSettings)
	{
		return FVector(
			X.Update(InValue.X, InDeltaTime, InSettings),
			Y.Update(InValue.Y, InDeltaTime, InSettings),
			Z.Update(InValue.Z, InDeltaTime, InSettings));
	}

	void FOneEuroVectorFilter::Reset(const FVector& InStartingValue)
	{
		X.Reset();
		Y.Reset();
		Z.Reset();
		// Prime with starting value so first Update doesn't spike
		X.Update(InStartingValue.X, 1.0 / 60.0, FProximityIKOneEuroSettings());
		Y.Update(InStartingValue.Y, 1.0 / 60.0, FProximityIKOneEuroSettings());
		Z.Update(InStartingValue.Z, 1.0 / 60.0, FProximityIKOneEuroSettings());
	}

	void FOneEuroVectorFilter::Reset()
	{
		X.Reset();
		Y.Reset();
		Z.Reset();
	}
	
}