// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "UObject/ObjectMacros.h"
#include "AnimGenOfflineTrajectorySpeedProfile.generated.h"

#define UE_API ANIMGENOFFLINE_API

struct FMovieSceneFloatChannel;

/** The unit the speed up and the slow down of a trajectory are given in. */
UENUM()
enum class EAnimGenOfflineTrajectoryRampUnit : uint8
{
	// The speed up and the slow down each take a time in seconds.
	Time,

	// The speed up and the slow down each cover a distance in cm.
	Distance
};

/**
 * How fast a character moves along a trajectory over time: stand, speed up, move at one speed, slow down, stand.
 * Every part is optional. With the defaults the character moves at Speed from the first to the last frame.
 */
USTRUCT()
struct FAnimGenOfflineTrajectorySpeedProfile
{
	GENERATED_BODY()

	// The speed between the speed up and the slow down. 138.9 cm/s is a walk of 5 km/h.
	// A mode that fits a distance into a duration finds this speed itself and ignores the value.
	UPROPERTY(EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	double Speed = 138.889;

	// Whether the speed up and the slow down are given as times in seconds or as distances in cm.
	UPROPERTY(EditAnywhere, Category = "Speed")
	EAnimGenOfflineTrajectoryRampUnit RampUnit = EAnimGenOfflineTrajectoryRampUnit::Time;

	// The time the character takes to go from Start Speed to Speed. Zero starts the path at Speed.
	// Used when Ramp Unit is Time. A value left here while Ramp Unit is Distance is not used, and the log says so.
	UPROPERTY(EditAnywhere, Category = "Speed",
		meta = (ClampMin = "0.0", ForceUnits = "seconds", EditCondition = "RampUnit == EAnimGenOfflineTrajectoryRampUnit::Time", EditConditionHides))
	double AccelerationDuration = 0.0;

	// The distance over which the character goes from Start Speed to Speed. Zero starts the path at Speed.
	// Used when Ramp Unit is Distance.
	UPROPERTY(EditAnywhere, Category = "Speed",
		meta = (ClampMin = "0.0", Units = "cm", EditCondition = "RampUnit == EAnimGenOfflineTrajectoryRampUnit::Distance", EditConditionHides))
	double AccelerationDistance = 0.0;

	// The speed at the first moment of the speed up. Zero starts from standing still.
	// Only used when the acceleration time or distance is above zero.
	UPROPERTY(EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	double StartSpeed = 0.0;

	// The time the character takes to go from Speed to End Speed. Zero arrives at the end of the path at Speed.
	UPROPERTY(EditAnywhere, Category = "Speed",
		meta = (ClampMin = "0.0", ForceUnits = "seconds", EditCondition = "RampUnit == EAnimGenOfflineTrajectoryRampUnit::Time", EditConditionHides))
	double DecelerationDuration = 0.0;

	// The distance over which the character goes from Speed to End Speed. Zero arrives at the end of the path at Speed.
	UPROPERTY(EditAnywhere, Category = "Speed",
		meta = (ClampMin = "0.0", Units = "cm", EditCondition = "RampUnit == EAnimGenOfflineTrajectoryRampUnit::Distance", EditConditionHides))
	double DecelerationDistance = 0.0;

	// The speed at the last moment of the slow down. Zero stops the character at the end of the path.
	// Only used when the deceleration time or distance is above zero.
	UPROPERTY(EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	double EndSpeed = 0.0;

	// How long the character stands at the start of the path before it moves.
	UPROPERTY(EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", ForceUnits = "seconds"))
	double HoldDurationAtStart = 0.0;

	// How long the character stands at the end of the path after it arrived.
	UPROPERTY(EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", ForceUnits = "seconds"))
	double HoldDurationAtEnd = 0.0;
};

namespace UE::AnimGenOffline
{
	// Which of the three linked values a speed profile is solved for. The other two are given.
	enum class ETrajectorySpeedSolve : uint8
	{
		// Speed and distance are given, the duration follows.
		Duration,

		// Speed and duration are given, the distance follows.
		Distance,

		// Distance and duration are given, the speed between the ramps follows.
		Speed
	};

	// One stretch of a solved speed profile. The speed changes at a constant rate from StartSpeed to EndSpeed.
	struct FTrajectorySpeedPhase
	{
		double Duration = 0.0;
		double StartSpeed = 0.0;
		double EndSpeed = 0.0;
	};

	// A speed profile with every phase resolved to a duration in seconds and its speeds in cm per second.
	// Time counts from the start of the section. A phase with a duration of zero does not take part.
	struct FSolvedTrajectorySpeedProfile
	{
		static constexpr int32 HoldAtStartPhase = 0;
		static constexpr int32 AccelerationPhase = 1;
		static constexpr int32 CruisePhase = 2;
		static constexpr int32 DecelerationPhase = 3;
		static constexpr int32 HoldAtEndPhase = 4;
		static constexpr int32 NumPhases = 5;

		FTrajectorySpeedPhase Phases[NumPhases];

		// Whether the speed up and the slow down were shortened because they did not fit the distance or the duration.
		bool bRampsShortened = false;

		// The time all phases take together.
		UE_API double GetDuration() const;

		// The distance all phases cover together.
		UE_API double GetDistance() const;

		// The distance covered from the start of the profile until Time. Clamped to the profile.
		UE_API double GetDistanceAtTime(double Time) const;

		// The speed at Time. Where two phases meet, bAfter picks the phase that starts there and otherwise the one that ends there.
		UE_API double GetSpeedAtTime(double Time, bool bAfter = true) const;

		// Replaces the keys of a rail position channel with one cubic key per phase boundary, so the rail position is the
		// covered fraction of the path at every time between FirstTick and LastTick. Returns false when there is nothing to key.
		UE_API bool WriteRailKeys(FMovieSceneFloatChannel& Channel,
		                          FFrameNumber FirstTick,
		                          FFrameNumber LastTick,
		                          FFrameRate TickResolution) const;
	};

	// Resolves the settings into phases. Distance and Duration are the given values of the solve and ignored when solved for.
	// Ramps that do not fit are shortened in proportion. Returns false with the reason when no profile fits.
	UE_API bool SolveTrajectorySpeedProfile(const FAnimGenOfflineTrajectorySpeedProfile& Settings,
	                                        ETrajectorySpeedSolve Solve,
	                                        double Distance,
	                                        double Duration,
	                                        FSolvedTrajectorySpeedProfile& OutProfile,
	                                        FString& OutError);
}

#undef UE_API
