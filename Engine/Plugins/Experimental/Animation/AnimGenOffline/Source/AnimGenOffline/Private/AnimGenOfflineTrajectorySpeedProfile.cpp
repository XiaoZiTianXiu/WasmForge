// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTrajectorySpeedProfile.h"

#include "AnimGenOfflineTrajectoryLimits.h"
#include "Channels/MovieSceneCurveChannelCommon.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Curves/RichCurve.h"
#include "Math/UnrealMathUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineTrajectorySpeedProfile)

namespace UE::AnimGenOffline
{
	namespace
	{
		// The number of halvings the search for a speed runs, which narrows any start range below the precision of a double.
		constexpr int32 NumSpeedSearchSteps = 200;

		// The number of times the upper end of the search range is doubled before the search gives up.
		constexpr int32 NumSpeedRangeDoublings = 64;

		// The time a ramp with a constant acceleration needs to cover a distance. Zero when it has nothing to cover,
		// and longer than any trajectory when it has a distance to cover and no speed at either end.
		double CalcRampTime(double RampDistance, double FromSpeed, double ToSpeed)
		{
			if (RampDistance <= 0.0)
			{
				return 0.0;
			}
			const double SpeedSum = FromSpeed + ToSpeed;
			return SpeedSum > UE_DOUBLE_SMALL_NUMBER ? 2.0 * RampDistance / SpeedSum : UE_DOUBLE_BIG_NUMBER;
		}

		// The time a move takes with ramps given as distances, for one speed between the ramps.
		double CalcMoveTimeForSpeed(const FAnimGenOfflineTrajectorySpeedProfile& Settings,
		                            double AccelerationDistance,
		                            double CruiseDistance,
		                            double DecelerationDistance,
		                            double CruiseSpeed)
		{
			const double CruiseTime = CruiseDistance > 0.0 ? CruiseDistance / CruiseSpeed : 0.0;
			return CalcRampTime(AccelerationDistance, Settings.StartSpeed, CruiseSpeed) + CruiseTime
				+ CalcRampTime(DecelerationDistance, CruiseSpeed, Settings.EndSpeed);
		}
	}

	double FSolvedTrajectorySpeedProfile::GetDuration() const
	{
		double Duration = 0.0;
		for (const FTrajectorySpeedPhase& Phase : Phases)
		{
			Duration += Phase.Duration;
		}
		return Duration;
	}

	double FSolvedTrajectorySpeedProfile::GetDistance() const
	{
		double Distance = 0.0;
		for (const FTrajectorySpeedPhase& Phase : Phases)
		{
			Distance += 0.5 * (Phase.StartSpeed + Phase.EndSpeed) * Phase.Duration;
		}
		return Distance;
	}

	double FSolvedTrajectorySpeedProfile::GetDistanceAtTime(double Time) const
	{
		double Distance = 0.0;
		double PhaseStartTime = 0.0;
		for (const FTrajectorySpeedPhase& Phase : Phases)
		{
			if (Phase.Duration <= 0.0)
			{
				continue;
			}
			const double TimeInPhase = FMath::Clamp(Time - PhaseStartTime, 0.0, Phase.Duration);
			const double Acceleration = (Phase.EndSpeed - Phase.StartSpeed) / Phase.Duration;
			Distance += Phase.StartSpeed * TimeInPhase + 0.5 * Acceleration * TimeInPhase * TimeInPhase;
			PhaseStartTime += Phase.Duration;
		}
		return Distance;
	}

	double FSolvedTrajectorySpeedProfile::GetSpeedAtTime(double Time, bool bAfter) const
	{
		double PhaseStartTime = 0.0;
		for (const FTrajectorySpeedPhase& Phase : Phases)
		{
			if (Phase.Duration <= 0.0)
			{
				continue;
			}
			const double PhaseEndTime = PhaseStartTime + Phase.Duration;
			const bool bIsInPhase = bAfter ? Time < PhaseEndTime : Time <= PhaseEndTime;
			if (bIsInPhase)
			{
				const double Alpha = FMath::Clamp((Time - PhaseStartTime) / Phase.Duration, 0.0, 1.0);
				return FMath::Lerp(Phase.StartSpeed, Phase.EndSpeed, Alpha);
			}
			PhaseStartTime = PhaseEndTime;
		}
		return 0.0;
	}

	bool FSolvedTrajectorySpeedProfile::WriteRailKeys(FMovieSceneFloatChannel& Channel,
	                                                  FFrameNumber FirstTick,
	                                                  FFrameNumber LastTick,
	                                                  FFrameRate TickResolution) const
	{
		const double TotalDistance = GetDistance();
		const double TicksPerSecond = TickResolution.AsDecimal();
		if (TotalDistance <= UE_DOUBLE_KINDA_SMALL_NUMBER || TicksPerSecond <= 0.0 || LastTick <= FirstTick)
		{
			return false;
		}

		// The rail takes its position as the covered fraction of the path. A constant acceleration is a parabola over time,
		// which a cubic key pair with the speeds as tangents follows exactly, so one key per phase boundary is enough.
		FFrameNumber BoundaryTicks[NumPhases + 1];
		double BoundaryDistances[NumPhases + 1];
		double BoundaryTime = 0.0;
		double BoundaryDistance = 0.0;
		for (int32 BoundaryIndex = 0; BoundaryIndex < NumPhases; ++BoundaryIndex)
		{
			const FTrajectorySpeedPhase& Phase = Phases[BoundaryIndex];
			BoundaryTicks[BoundaryIndex] = FMath::Clamp(FirstTick + FMath::RoundToInt32(BoundaryTime * TicksPerSecond), FirstTick, LastTick);
			BoundaryDistances[BoundaryIndex] = BoundaryDistance;
			BoundaryTime += Phase.Duration;
			BoundaryDistance += 0.5 * (Phase.StartSpeed + Phase.EndSpeed) * Phase.Duration;
		}
		BoundaryTicks[NumPhases] = LastTick;
		BoundaryDistances[NumPhases] = TotalDistance;

		// Boundaries on one tick share a key. Such a key arrives with the speed of the phase that ends there and leaves with
		// the speed of the phase that starts there, which keeps a jump in speed sharp.
		Channel.Reset();
		const double TangentScale = 1.0 / (TotalDistance * TicksPerSecond);
		int32 FirstBoundaryIndex = 0;
		while (FirstBoundaryIndex <= NumPhases)
		{
			int32 LastBoundaryIndex = FirstBoundaryIndex;
			while (LastBoundaryIndex < NumPhases && BoundaryTicks[LastBoundaryIndex + 1] == BoundaryTicks[FirstBoundaryIndex])
			{
				++LastBoundaryIndex;
			}

			const bool bHasPhaseBefore = FirstBoundaryIndex > 0;
			const bool bHasPhaseAfter = LastBoundaryIndex < NumPhases;
			const double LeaveSpeed = bHasPhaseAfter ? Phases[LastBoundaryIndex].StartSpeed : Phases[NumPhases - 1].EndSpeed;
			const double ArriveSpeed = bHasPhaseBefore ? Phases[FirstBoundaryIndex - 1].EndSpeed : LeaveSpeed;
			FMovieSceneTangentData Tangent;
			Tangent.ArriveTangent = static_cast<float>(ArriveSpeed * TangentScale);
			Tangent.LeaveTangent = static_cast<float>((bHasPhaseAfter ? LeaveSpeed : ArriveSpeed) * TangentScale);
			const double Fraction = bHasPhaseAfter ? FMath::Clamp(BoundaryDistances[LastBoundaryIndex] / TotalDistance, 0.0, 1.0) : 1.0;
			Channel.AddCubicKey(BoundaryTicks[FirstBoundaryIndex], static_cast<float>(Fraction), RCTM_Break, Tangent);
			FirstBoundaryIndex = LastBoundaryIndex + 1;
		}
		return Channel.GetNumKeys() >= 2;
	}

	bool SolveTrajectorySpeedProfile(const FAnimGenOfflineTrajectorySpeedProfile& Settings,
	                                 ETrajectorySpeedSolve Solve,
	                                 double Distance,
	                                 double Duration,
	                                 FSolvedTrajectorySpeedProfile& OutProfile,
	                                 FString& OutError)
	{
		OutProfile = FSolvedTrajectorySpeedProfile();

		const double Numbers[] = {
			Settings.Speed, Settings.StartSpeed, Settings.EndSpeed, Settings.AccelerationDuration, Settings.AccelerationDistance,
			Settings.DecelerationDuration, Settings.DecelerationDistance, Settings.HoldDurationAtStart, Settings.HoldDurationAtEnd, Distance, Duration
		};
		for (const double Number : Numbers)
		{
			if (!FMath::IsFinite(Number) || Number < 0.0)
			{
				OutError = TEXT("Every speed, time and distance must be a number of zero or more");
				return false;
			}
		}
		if (Settings.AccelerationDuration > MaxTrajectoryDurationSeconds || Settings.DecelerationDuration > MaxTrajectoryDurationSeconds
			|| Settings.HoldDurationAtStart > MaxTrajectoryDurationSeconds || Settings.HoldDurationAtEnd > MaxTrajectoryDurationSeconds
			|| Duration > MaxTrajectoryDurationSeconds || Distance > MaxTrajectoryPathLength
			|| Settings.AccelerationDistance > MaxTrajectoryPathLength || Settings.DecelerationDistance > MaxTrajectoryPathLength)
		{
			OutError = FString::Printf(TEXT("A trajectory may take at most %.0f seconds and cover at most %.0f cm, and so may each of its parts"),
				MaxTrajectoryDurationSeconds, MaxTrajectoryPathLength);
			return false;
		}

		const bool bRampsByTime = Settings.RampUnit == EAnimGenOfflineTrajectoryRampUnit::Time;
		const bool bHasAcceleration = bRampsByTime ? Settings.AccelerationDuration > 0.0 : Settings.AccelerationDistance > 0.0;
		const bool bHasDeceleration = bRampsByTime ? Settings.DecelerationDuration > 0.0 : Settings.DecelerationDistance > 0.0;
		const double MoveTime = Duration - Settings.HoldDurationAtStart - Settings.HoldDurationAtEnd;
		if (Solve != ETrajectorySpeedSolve::Duration && MoveTime <= UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			OutError = FString::Printf(
				TEXT("HoldDurationAtStart and HoldDurationAtEnd take %.3f seconds, which leaves no time to move in a duration of %.3f seconds. Shorten the holds or use a longer duration"),
				Settings.HoldDurationAtStart + Settings.HoldDurationAtEnd, Duration);
			return false;
		}
		if (Solve != ETrajectorySpeedSolve::Distance && Distance <= UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			OutError = TEXT("The path needs a length above zero");
			return false;
		}

		double CruiseSpeed = Settings.Speed;
		double AccelerationDuration = 0.0;
		double DecelerationDuration = 0.0;
		double CruiseTime = 0.0;
		bool bRampsShortened = false;
		if (Solve == ETrajectorySpeedSolve::Duration)
		{
			if (CruiseSpeed <= MinTrajectorySpeed)
			{
				OutError = TEXT("Speed must be above zero when the speed and the distance decide how long the path takes");
				return false;
			}
			const double StartSpeed = bHasAcceleration ? Settings.StartSpeed : CruiseSpeed;
			const double EndSpeed = bHasDeceleration ? Settings.EndSpeed : CruiseSpeed;
			double AccelerationDistance = bRampsByTime ? 0.5 * (StartSpeed + CruiseSpeed) * Settings.AccelerationDuration : Settings.AccelerationDistance;
			double DecelerationDistance = bRampsByTime ? 0.5 * (CruiseSpeed + EndSpeed) * Settings.DecelerationDuration : Settings.DecelerationDistance;
			const double RampDistance = AccelerationDistance + DecelerationDistance;
			if (RampDistance > Distance)
			{
				const double RampScale = Distance / RampDistance;
				AccelerationDistance *= RampScale;
				DecelerationDistance *= RampScale;
				bRampsShortened = true;
			}
			AccelerationDuration = CalcRampTime(AccelerationDistance, StartSpeed, CruiseSpeed);
			DecelerationDuration = CalcRampTime(DecelerationDistance, CruiseSpeed, EndSpeed);
			CruiseTime = FMath::Max(Distance - AccelerationDistance - DecelerationDistance, 0.0) / CruiseSpeed;
		}
		else if (Solve == ETrajectorySpeedSolve::Distance || bRampsByTime)
		{
			if (bRampsByTime)
			{
				AccelerationDuration = Settings.AccelerationDuration;
				DecelerationDuration = Settings.DecelerationDuration;
			}
			else
			{
				if ((bHasAcceleration && Settings.StartSpeed + CruiseSpeed <= UE_DOUBLE_SMALL_NUMBER)
					|| (bHasDeceleration && CruiseSpeed + Settings.EndSpeed <= UE_DOUBLE_SMALL_NUMBER))
				{
					OutError = TEXT("A speed up or slow down over a distance needs a speed above zero at one of its ends");
					return false;
				}
				AccelerationDuration = CalcRampTime(Settings.AccelerationDistance, Settings.StartSpeed, CruiseSpeed);
				DecelerationDuration = CalcRampTime(Settings.DecelerationDistance, CruiseSpeed, Settings.EndSpeed);
			}
			const double RampTime = AccelerationDuration + DecelerationDuration;
			if (RampTime > MoveTime)
			{
				const double RampScale = MoveTime / RampTime;
				AccelerationDuration *= RampScale;
				DecelerationDuration *= RampScale;
				bRampsShortened = true;
			}
			CruiseTime = FMath::Max(MoveTime - AccelerationDuration - DecelerationDuration, 0.0);
			if (Solve == ETrajectorySpeedSolve::Speed)
			{
				// The distance is linear in the speed between the ramps, so that speed follows directly.
				CruiseSpeed = (Distance - 0.5 * Settings.StartSpeed * AccelerationDuration - 0.5 * Settings.EndSpeed * DecelerationDuration)
					/ (0.5 * AccelerationDuration + CruiseTime + 0.5 * DecelerationDuration);
				if (CruiseSpeed < 0.0)
				{
					OutError = TEXT("StartSpeed and EndSpeed alone cover more than the distance in this duration. Lower them, shorten the ramps or use a longer distance");
					return false;
				}
			}
		}
		else
		{
			double AccelerationDistance = Settings.AccelerationDistance;
			double DecelerationDistance = Settings.DecelerationDistance;
			const double RampDistance = AccelerationDistance + DecelerationDistance;
			if (RampDistance > Distance)
			{
				const double RampScale = Distance / RampDistance;
				AccelerationDistance *= RampScale;
				DecelerationDistance *= RampScale;
				bRampsShortened = true;
			}
			const double CruiseDistance = FMath::Max(Distance - AccelerationDistance - DecelerationDistance, 0.0);

			// A higher speed between the ramps always shortens the move, so the speed that fits the duration is found by halving a range.
			double LowSpeed = UE_DOUBLE_SMALL_NUMBER;
			double HighSpeed = FMath::Max(Distance / MoveTime, 1.0);
			if (CalcMoveTimeForSpeed(Settings, AccelerationDistance, CruiseDistance, DecelerationDistance, LowSpeed) < MoveTime)
			{
				OutError = TEXT("No speed makes the path take this long, because the ramps at StartSpeed and EndSpeed are faster than that. Lower them or use a shorter duration");
				return false;
			}
			for (int32 DoublingIndex = 0; DoublingIndex < NumSpeedRangeDoublings
				&& CalcMoveTimeForSpeed(Settings, AccelerationDistance, CruiseDistance, DecelerationDistance, HighSpeed) > MoveTime; ++DoublingIndex)
			{
				HighSpeed *= 2.0;
			}
			for (int32 StepIndex = 0; StepIndex < NumSpeedSearchSteps; ++StepIndex)
			{
				const double MiddleSpeed = 0.5 * (LowSpeed + HighSpeed);
				if (CalcMoveTimeForSpeed(Settings, AccelerationDistance, CruiseDistance, DecelerationDistance, MiddleSpeed) > MoveTime)
				{
					LowSpeed = MiddleSpeed;
				}
				else
				{
					HighSpeed = MiddleSpeed;
				}
			}
			CruiseSpeed = 0.5 * (LowSpeed + HighSpeed);
			AccelerationDuration = CalcRampTime(AccelerationDistance, Settings.StartSpeed, CruiseSpeed);
			DecelerationDuration = CalcRampTime(DecelerationDistance, CruiseSpeed, Settings.EndSpeed);
			CruiseTime = FMath::Max(MoveTime - AccelerationDuration - DecelerationDuration, 0.0);
		}

		OutProfile.bRampsShortened = bRampsShortened;
		OutProfile.Phases[FSolvedTrajectorySpeedProfile::HoldAtStartPhase] = {Settings.HoldDurationAtStart, 0.0, 0.0};
		OutProfile.Phases[FSolvedTrajectorySpeedProfile::AccelerationPhase] = {AccelerationDuration, bHasAcceleration ? Settings.StartSpeed : CruiseSpeed, CruiseSpeed};
		OutProfile.Phases[FSolvedTrajectorySpeedProfile::CruisePhase] = {CruiseTime, CruiseSpeed, CruiseSpeed};
		OutProfile.Phases[FSolvedTrajectorySpeedProfile::DecelerationPhase] = {DecelerationDuration, CruiseSpeed, bHasDeceleration ? Settings.EndSpeed : CruiseSpeed};
		OutProfile.Phases[FSolvedTrajectorySpeedProfile::HoldAtEndPhase] = {Settings.HoldDurationAtEnd, 0.0, 0.0};

		const double SolvedDistance = OutProfile.GetDistance();
		const double SolvedDuration = OutProfile.GetDuration();
		if (!FMath::IsFinite(SolvedDistance) || !FMath::IsFinite(SolvedDuration) || SolvedDistance <= UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			OutError = TEXT("The path has no length, because the character never moves. Use a Speed, StartSpeed or EndSpeed above zero");
			return false;
		}
		if (SolvedDistance > MaxTrajectoryPathLength || SolvedDuration > MaxTrajectoryDurationSeconds)
		{
			OutError = FString::Printf(
				TEXT("The path is %.0f cm long and takes %.1f seconds. A path may be at most %.0f cm long and take at most %.0f seconds"),
				SolvedDistance, SolvedDuration, MaxTrajectoryPathLength, MaxTrajectoryDurationSeconds);
			return false;
		}
		return true;
	}
}
