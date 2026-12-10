// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTrajectoryTurn.h"

#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineTrajectoryLimits.h"
#include "Components/SplineComponent.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Casts.h"

namespace UE::AnimGenOffline
{
	namespace
	{
		// Two key times closer than this, in seconds, are one key. An offset below this many degrees is no turn.
		constexpr double KeyTimeTolerance = 1.0e-9;
		constexpr double NoTurnTolerance = 1.0e-6;

		// A rate may pass the limit by this fraction, so a turn exactly at the limit is not refused for a rounding error.
		constexpr double TurnRateSlack = 1.0e-9;
	}

	void FTrajectoryFacingOffsetKeys::Reset()
	{
		TimesInSeconds.Reset();
		YawOffsets.Reset();
	}

	void FTrajectoryFacingOffsetKeys::AddKey(double TimeInSeconds, double YawOffset)
	{
		if (!TimesInSeconds.IsEmpty() && !YawOffsets.IsEmpty() && TimeInSeconds <= TimesInSeconds.Last() + KeyTimeTolerance)
		{
			YawOffsets.Last() = static_cast<float>(YawOffset);
			return;
		}
		TimesInSeconds.Add(TimeInSeconds);
		YawOffsets.Add(static_cast<float>(YawOffset));
	}

	bool FTrajectoryFacingOffsetKeys::HasTurn() const
	{
		for (const float YawOffset : YawOffsets)
		{
			if (FMath::Abs(static_cast<double>(YawOffset)) > NoTurnTolerance)
			{
				return true;
			}
		}
		return false;
	}

	double FTrajectoryFacingOffsetKeys::Evaluate(double TimeInSeconds) const
	{
		const int32 NumKeys = FMath::Min(TimesInSeconds.Num(), YawOffsets.Num());
		if (NumKeys == 0)
		{
			return 0.0;
		}
		for (int32 KeyIndex = 1; KeyIndex < NumKeys; ++KeyIndex)
		{
			if (TimeInSeconds <= TimesInSeconds[KeyIndex])
			{
				const double KeySpacing = TimesInSeconds[KeyIndex] - TimesInSeconds[KeyIndex - 1];
				const double Alpha = KeySpacing > 0.0 ? FMath::Clamp((TimeInSeconds - TimesInSeconds[KeyIndex - 1]) / KeySpacing, 0.0, 1.0) : 1.0;
				return FMath::Lerp(static_cast<double>(YawOffsets[KeyIndex - 1]), static_cast<double>(YawOffsets[KeyIndex]), Alpha);
			}
		}
		return YawOffsets[NumKeys - 1];
	}

	double GetTurnStandingTime(double TurnAngle, double TurnDuration)
	{
		return TurnAngle != 0.0 ? FMath::Max(TurnDuration, 0.0) : 0.0;
	}

	bool CheckTurn(double TurnAngle, double TurnDuration, const TCHAR* AngleName, const TCHAR* DurationName, FString& OutError)
	{
		if (!FMath::IsFinite(TurnAngle) || FMath::Abs(TurnAngle) > MaxTrajectoryTurnAngle || !FMath::IsFinite(TurnDuration))
		{
			OutError = FString::Printf(TEXT("%s must be a number between -%.0f and %.0f degrees and %s a number of seconds"),
				AngleName, MaxTrajectoryTurnAngle, MaxTrajectoryTurnAngle, DurationName);
			return false;
		}
		if (TurnAngle == 0.0)
		{
			return true;
		}
		if (TurnDuration <= UE_DOUBLE_KINDA_SMALL_NUMBER || TurnDuration > MaxTrajectoryDurationSeconds)
		{
			OutError = FString::Printf(TEXT("%s must be above zero and at most %.0f seconds for a turn of %.1f degrees"),
				DurationName, MaxTrajectoryDurationSeconds, TurnAngle);
			return false;
		}
		const double TurnRate = FMath::Abs(TurnAngle) / TurnDuration;
		if (TurnRate > MaxTrajectoryTurnRate * (1.0 + TurnRateSlack))
		{
			OutError = FString::Printf(
				TEXT("%s of %.1f degrees in %.3f seconds is a turn of %.1f degrees per second. A turn may be at most %.0f degrees per second, so use a longer %s"),
				AngleName, TurnAngle, TurnDuration, TurnRate, MaxTrajectoryTurnRate, DurationName);
			return false;
		}
		return true;
	}

	bool CanRailTurn(const USplineComponent& SplineComponent)
	{
		return Cast<AAnimGenOfflineSplineActor>(SplineComponent.GetOwner()) != nullptr;
	}

	void ReduceFacingOffsetSamples(TConstArrayView<double> SampleOffsets,
	                               double SampleSpacing,
	                               double Tolerance,
	                               FTrajectoryFacingOffsetKeys& OutKeys)
	{
		OutKeys.Reset();
		const int32 NumSamples = SampleOffsets.Num();
		if (NumSamples < 2)
		{
			return;
		}

		// The slopes between MinSlope and MaxSlope are those of the lines from the anchor that pass every sample since within the
		// tolerance. A sample whose own line from the anchor leaves that window makes the sample before it the next key.
		OutKeys.TimesInSeconds.Reserve(NumSamples);
		OutKeys.YawOffsets.Reserve(NumSamples);
		OutKeys.AddKey(0.0, SampleOffsets[0]);
		int32 AnchorIndex = 0;
		double MinSlope = -UE_DOUBLE_BIG_NUMBER;
		double MaxSlope = UE_DOUBLE_BIG_NUMBER;
		for (int32 SampleIndex = 1; SampleIndex < NumSamples; ++SampleIndex)
		{
			const double Slope = (SampleOffsets[SampleIndex] - SampleOffsets[AnchorIndex]) / static_cast<double>(SampleIndex - AnchorIndex);
			if (Slope < MinSlope || Slope > MaxSlope)
			{
				AnchorIndex = SampleIndex - 1;
				OutKeys.AddKey(SampleSpacing * static_cast<double>(AnchorIndex), SampleOffsets[AnchorIndex]);
				MinSlope = -UE_DOUBLE_BIG_NUMBER;
				MaxSlope = UE_DOUBLE_BIG_NUMBER;
			}
			const double NumSteps = static_cast<double>(SampleIndex - AnchorIndex);
			const double Rise = SampleOffsets[SampleIndex] - SampleOffsets[AnchorIndex];
			MinSlope = FMath::Max(MinSlope, (Rise - Tolerance) / NumSteps);
			MaxSlope = FMath::Min(MaxSlope, (Rise + Tolerance) / NumSteps);
		}
		OutKeys.AddKey(SampleSpacing * static_cast<double>(NumSamples - 1), SampleOffsets[NumSamples - 1]);
	}
}
