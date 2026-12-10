// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineWaypointTrajectoryGenerator.h"

#include "Algo/BinarySearch.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTrajectoryLimits.h"
#include "AnimGenOfflineTrajectoryTurn.h"
#include "CineSplineComponent.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "MovieScene.h"
#include "Sections/MovieScene3DAttachSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineWaypointTrajectoryGenerator)

namespace UE::AnimGenOffline::WaypointTrajectory
{
	// Corners are rounded with one arc vertex per this many degrees of turning.
	constexpr double ArcStepDegrees = 5.0;

	// The facing direction is measured over this distance on both sides of the character, which smooths it at corners.
	constexpr double FacingSampleDistance = 10.0;

	// The spline gets one point per this distance along the path, in cm.
	constexpr double SplinePointSpacing = 10.0;

	// The rail position is keyed at least this often per second while the speed changes.
	constexpr double MinKeysPerSecond = 30.0;

	// Rail position keys that deviate less than this from a constant speed are left out.
	constexpr double RailKeyTolerance = 1.0e-7;

	// Two rail position keys are at least this far apart, in seconds, which is a few ticks at the usual tick resolutions.
	constexpr double MinRailKeySpacing = 1.0e-3;

	// A polyline with the arc length at each vertex, which is what the time samples are read from.
	struct FPath
	{
		TArray<FVector> Vertices;
		TArray<double> Distances;

		double GetLength() const
		{
			return Distances.IsEmpty() ? 0.0 : Distances.Last();
		}

		FVector GetPosition(double Distance) const
		{
			if (Vertices.IsEmpty())
			{
				return FVector::ZeroVector;
			}
			const double ClampedDistance = FMath::Clamp(Distance, 0.0, GetLength());
			const int32 UpperIndex = FMath::Clamp(Algo::UpperBound(Distances, ClampedDistance), 1, FMath::Max(Vertices.Num() - 1, 1));
			if (!Vertices.IsValidIndex(UpperIndex))
			{
				return Vertices[0];
			}
			const double SegmentLength = Distances[UpperIndex] - Distances[UpperIndex - 1];
			const double Alpha = SegmentLength > UE_DOUBLE_SMALL_NUMBER ? (ClampedDistance - Distances[UpperIndex - 1]) / SegmentLength : 0.0;
			return FMath::Lerp(Vertices[UpperIndex - 1], Vertices[UpperIndex], FMath::Clamp(Alpha, 0.0, 1.0));
		}
	};

	// Connects the points with straight segments and replaces each corner with an arc of at most CornerRadius.
	void BuildPath(TConstArrayView<FVector> Points, double CornerRadius, FPath& OutPath)
	{
		OutPath.Vertices.Reset();
		OutPath.Distances.Reset();

		TArray<FVector> UniquePoints;
		UniquePoints.Reserve(Points.Num());
		for (const FVector& Point : Points)
		{
			if (UniquePoints.IsEmpty() || !UniquePoints.Last().Equals(Point, UE_DOUBLE_KINDA_SMALL_NUMBER))
			{
				UniquePoints.Add(Point);
			}
		}
		if (UniquePoints.IsEmpty())
		{
			return;
		}

		OutPath.Vertices.Reserve(UniquePoints.Num() * 20);
		OutPath.Vertices.Add(UniquePoints[0]);
		for (int32 PointIndex = 1; PointIndex + 1 < UniquePoints.Num(); ++PointIndex)
		{
			const FVector& Corner = UniquePoints[PointIndex];
			const FVector Incoming = Corner - UniquePoints[PointIndex - 1];
			const FVector Outgoing = UniquePoints[PointIndex + 1] - Corner;
			const double IncomingLength = Incoming.Size();
			const double OutgoingLength = Outgoing.Size();
			const FVector IncomingDirection = Incoming / IncomingLength;
			const FVector OutgoingDirection = Outgoing / OutgoingLength;
			const double TurnRadians = FMath::Acos(FMath::Clamp(FVector::DotProduct(IncomingDirection, OutgoingDirection), -1.0, 1.0));
			const double TurnDegrees = FMath::RadiansToDegrees(TurnRadians);
			if (CornerRadius <= UE_DOUBLE_KINDA_SMALL_NUMBER || TurnDegrees < 1.0 || TurnDegrees > 179.0)
			{
				OutPath.Vertices.Add(Corner);
				continue;
			}

			// Each leg gives up at most half its length, so neighboring arcs never overlap.
			const double HalfTurnTangent = FMath::Tan(TurnRadians * 0.5);
			const double TangentDistance = FMath::Min(CornerRadius * HalfTurnTangent, FMath::Min(IncomingLength, OutgoingLength) * 0.5);
			const double Radius = TangentDistance / HalfTurnTangent;
			const FVector ArcStart = Corner - IncomingDirection * TangentDistance;
			const FVector ArcEnd = Corner + OutgoingDirection * TangentDistance;
			const FVector Center = Corner + (OutgoingDirection - IncomingDirection).GetSafeNormal() * (Radius / FMath::Cos(TurnRadians * 0.5));
			const FVector StartOffset = ArcStart - Center;
			const FVector Axis = FVector::CrossProduct(StartOffset, ArcEnd - Center).GetSafeNormal();
			const int32 NumSteps = FMath::Max(FMath::CeilToInt32(TurnDegrees / ArcStepDegrees), 2);

			OutPath.Vertices.Add(ArcStart);
			for (int32 StepIndex = 1; StepIndex < NumSteps; ++StepIndex)
			{
				const double StepDegrees = TurnDegrees * static_cast<double>(StepIndex) / static_cast<double>(NumSteps);
				OutPath.Vertices.Add(Center + StartOffset.RotateAngleAxis(StepDegrees, Axis));
			}
			OutPath.Vertices.Add(ArcEnd);
		}
		if (UniquePoints.Num() > 1)
		{
			OutPath.Vertices.Add(UniquePoints.Last());
		}

		OutPath.Distances.SetNumUninitialized(OutPath.Vertices.Num());
		OutPath.Distances[0] = 0.0;
		for (int32 VertexIndex = 1; VertexIndex < OutPath.Vertices.Num(); ++VertexIndex)
		{
			OutPath.Distances[VertexIndex] = OutPath.Distances[VertexIndex - 1] + FVector::Dist(OutPath.Vertices[VertexIndex - 1], OutPath.Vertices[VertexIndex]);
		}
	}

	// Speed over time as a trapezoid: speed up, cruise, slow down. Durations are in seconds, speed in cm per second.
	struct FSpeedProfile
	{
		double CruiseSpeed = 0.0;
		double AccelerationDuration = 0.0;
		double CruiseDuration = 0.0;
		double DecelerationDuration = 0.0;

		double GetMoveDuration() const
		{
			return AccelerationDuration + CruiseDuration + DecelerationDuration;
		}

		double GetDistance(double Time) const
		{
			const double MoveDuration = GetMoveDuration();
			const double TotalDistance = CruiseSpeed * (AccelerationDuration * 0.5 + CruiseDuration + DecelerationDuration * 0.5);
			if (Time <= 0.0)
			{
				return 0.0;
			}
			if (Time >= MoveDuration)
			{
				return TotalDistance;
			}
			if (Time < AccelerationDuration)
			{
				return CruiseSpeed * Time * Time / (2.0 * AccelerationDuration);
			}
			if (Time <= AccelerationDuration + CruiseDuration)
			{
				return CruiseSpeed * (AccelerationDuration * 0.5 + (Time - AccelerationDuration));
			}
			const double TimeLeft = MoveDuration - Time;
			return TotalDistance - CruiseSpeed * TimeLeft * TimeLeft / (2.0 * DecelerationDuration);
		}
	};

	// Fits the profile to the path length. A positive speed decides the duration, otherwise MoveDuration decides the speed.
	bool MakeSpeedProfile(double PathLength, double Speed, double MoveDuration, double AccelerationDuration, double DecelerationDuration,
		FSpeedProfile& OutProfile)
	{
		double RampDuration = AccelerationDuration + DecelerationDuration;
		if (Speed > MinTrajectorySpeed)
		{
			// Ramps that alone would overshoot the path are shortened until they cover it exactly.
			const double RampDistance = Speed * RampDuration * 0.5;
			const double RampScale = RampDistance > PathLength ? PathLength / RampDistance : 1.0;
			OutProfile.CruiseSpeed = Speed;
			OutProfile.AccelerationDuration = AccelerationDuration * RampScale;
			OutProfile.DecelerationDuration = DecelerationDuration * RampScale;
			OutProfile.CruiseDuration = FMath::Max(PathLength - RampDistance * RampScale, 0.0) / Speed;
			return true;
		}

		if (MoveDuration <= UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			return false;
		}
		const double RampScale = RampDuration > MoveDuration ? MoveDuration / RampDuration : 1.0;
		RampDuration *= RampScale;
		OutProfile.AccelerationDuration = AccelerationDuration * RampScale;
		OutProfile.DecelerationDuration = DecelerationDuration * RampScale;
		OutProfile.CruiseDuration = MoveDuration - RampDuration;
		OutProfile.CruiseSpeed = PathLength / (MoveDuration - RampDuration * 0.5);
		return true;
	}
}

bool UAnimGenOfflineWaypointTrajectoryGenerator::GenerateTrajectorySpline(UMovieScene* MovieScene,
                                                                          UCineSplineComponent& SplineComponent,
                                                                          UAnimGenOfflineGeneratorSection& GeneratorSection,
                                                                          UMovieScene3DAttachSection& AttachSection)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::WaypointTrajectory;

	if (!MovieScene)
	{
		return false;
	}

	FString LimitError;
	if (!CheckLimits(FAnimGenOfflineHelpers::GetSectionDurationSeconds(MovieScene, GeneratorSection), LimitError))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "Waypoint trajectory generation failed. {Reason}", LimitError);
		return false;
	}

	// The spline stores its points in the space of its component, so world space waypoints are brought into it first.
	TArray<FVector> LocalWaypoints;
	LocalWaypoints.Reserve(Waypoints.Num());
	const FTransform SplineTransform = SplineComponent.GetComponentTransform();
	for (const FVector& Waypoint : Waypoints)
	{
		LocalWaypoints.Add(bWorldSpace ? SplineTransform.InverseTransformPosition(Waypoint) : Waypoint);
	}

	FPath Path;
	BuildPath(LocalWaypoints, CornerRadius, Path);
	const double PathLength = Path.GetLength();
	if (Path.Vertices.Num() < 2 || PathLength <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "Waypoint trajectory generation needs at least two different waypoints.");
		return false;
	}

	// A turn on the spot is standing time: the one at the start comes before the motion, the one at the end before the hold.
	const double StartTurnDuration = GetTurnStandingTime(TurnAngleAtStart, TurnDurationAtStart);
	const double EndTurnDuration = GetTurnStandingTime(TurnAngleAtEnd, TurnDurationAtEnd);
	const double HoldDuration = FMath::Max(HoldDurationAtEnd, 0.0) + EndTurnDuration;
	const double SectionDuration = FAnimGenOfflineHelpers::GetSectionDurationSeconds(MovieScene, GeneratorSection);
	FSpeedProfile Profile;
	if (!MakeSpeedProfile(PathLength, Speed, SectionDuration - HoldDuration - StartTurnDuration, FMath::Max(AccelerationDuration, 0.0),
		FMath::Max(DecelerationDuration, 0.0), Profile))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"Waypoint trajectory generation failed because the section is not longer than the hold and the turns on the spot. Set a speed or make the section longer.");
		return false;
	}

	const double TotalDuration = StartTurnDuration + Profile.GetMoveDuration() + HoldDuration;
	TRange<FFrameNumber> SectionRange = GeneratorSection.GetRange();
	if (UsesSpeed())
	{
		SectionRange = FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, GeneratorSection.GetInclusiveStartFrame(), TotalDuration);
	}
	if (SectionRange.IsEmpty() || SectionRange.IsDegenerate() || !SectionRange.HasLowerBound() || !SectionRange.HasUpperBound())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "Waypoint trajectory generation failed as the section range is empty or invalid.");
		return false;
	}

	// The model faces along this actor axis, so the yaw that points it down the path is measured against it.
	const UAnimGenOfflinePoseGenerator* PoseGenerator = GeneratorSection.GetPoseGenerator();
	const FVector FacingAxis = PoseGenerator ? PoseGenerator->GetModelFacingAxis() : FVector::YAxisVector;
	const double FacingAxisYaw = FMath::RadiansToDegrees(FMath::Atan2(FacingAxis.Y, FacingAxis.X));

	// The spline holds the shape of the path with the facing at each point, evenly spaced by distance.
	const int32 NumSplinePoints = FMath::Max(FMath::CeilToInt32(PathLength / SplinePointSpacing), 1) + 1;
	TArray<FTransform> SplineTransforms;
	SplineTransforms.SetNum(NumSplinePoints);

	// A fixed facing is a yaw in the space of the waypoints, which the yaw of the facing axis and of the spline are taken out of.
	const double SplineYaw = bWorldSpace ? SplineTransform.Rotator().Yaw : 0.0;
	double Yaw = ActorRotationOffset - FacingAxisYaw - SplineYaw;
	for (int32 PointIndex = 0; PointIndex < NumSplinePoints; ++PointIndex)
	{
		const double Distance = PathLength * static_cast<double>(PointIndex) / static_cast<double>(NumSplinePoints - 1);
		if (bFaceAlongPath)
		{
			const FVector Tangent = Path.GetPosition(Distance + FacingSampleDistance) - Path.GetPosition(Distance - FacingSampleDistance);
			if (Tangent.SizeSquared2D() > UE_DOUBLE_KINDA_SMALL_NUMBER)
			{
				Yaw = FMath::RadiansToDegrees(FMath::Atan2(Tangent.Y, Tangent.X)) - FacingAxisYaw + ActorRotationOffset;
			}
		}
		SplineTransforms[PointIndex] = FTransform(FRotator(0.0, Yaw, 0.0), Path.GetPosition(Distance));
	}

	// The rail moves the character by distance along the spline, so the speed over time goes into the rail position
	// keys. Keys inside a stretch of constant speed are left out.
	const double KeysPerSecond = FMath::Max(MovieScene->GetDisplayRate().AsDecimal(), MinKeysPerSecond);
	const int32 NumSamples = FMath::Max(FMath::CeilToInt32(TotalDuration * KeysPerSecond), 1) + 1;
	TArray<double> KeyTimes;
	TArray<float> KeyPositions;
	KeyTimes.Reserve(NumSamples + 2);
	KeyPositions.Reserve(NumSamples + 2);
	double PreviousFraction = 0.0;
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		const double Time = TotalDuration * static_cast<double>(SampleIndex) / static_cast<double>(NumSamples - 1);
		const double Fraction = Profile.GetDistance(Time - StartTurnDuration) / PathLength;
		const double NextTime = TotalDuration * static_cast<double>(FMath::Min(SampleIndex + 1, NumSamples - 1)) / static_cast<double>(NumSamples - 1);
		const double NextFraction = Profile.GetDistance(NextTime - StartTurnDuration) / PathLength;
		const bool bIsEndKey = SampleIndex == 0 || SampleIndex == NumSamples - 1;
		if (bIsEndKey || !FMath::IsNearlyEqual(Fraction - PreviousFraction, NextFraction - Fraction, RailKeyTolerance))
		{
			KeyTimes.Add(Time);
			KeyPositions.Add(static_cast<float>(Fraction));
		}
		PreviousFraction = Fraction;
	}

	// A turn on the spot ends when the character sets off and starts when it arrived. A key at each of those times keeps
	// the character still while it turns, where the keys above would let it move for a part of a step.
	if (StartTurnDuration > 0.0 || EndTurnDuration > 0.0)
	{
		const double BoundaryTimes[] = {StartTurnDuration, StartTurnDuration + Profile.GetMoveDuration()};
		for (const double BoundaryTime : BoundaryTimes)
		{
			if (BoundaryTime < MinRailKeySpacing || BoundaryTime > TotalDuration - MinRailKeySpacing)
			{
				continue;
			}
			const float BoundaryPosition = static_cast<float>(Profile.GetDistance(BoundaryTime - StartTurnDuration) / PathLength);
			const int32 KeyIndex = Algo::LowerBound(KeyTimes, BoundaryTime);
			if (KeyIndex < KeyTimes.Num() - 1 && KeyTimes[KeyIndex] - BoundaryTime < MinRailKeySpacing)
			{
				KeyTimes[KeyIndex] = BoundaryTime;
				KeyPositions[KeyIndex] = BoundaryPosition;
			}
			else if (KeyIndex > 1 && BoundaryTime - KeyTimes[KeyIndex - 1] < MinRailKeySpacing)
			{
				KeyTimes[KeyIndex - 1] = BoundaryTime;
				KeyPositions[KeyIndex - 1] = BoundaryPosition;
			}
			else
			{
				KeyTimes.Insert(BoundaryTime, KeyIndex);
				KeyPositions.Insert(BoundaryPosition, KeyIndex);
			}
		}
	}

	// The yaw the rail adds over time: turned back by the angle at the start until the turn brings it to the facing of the
	// path, and from the arrival on through the angle at the end.
	FTrajectoryFacingOffsetKeys FacingOffsetKeys;
	if (StartTurnDuration > 0.0 || EndTurnDuration > 0.0)
	{
		const double ArrivalTime = StartTurnDuration + Profile.GetMoveDuration();
		FacingOffsetKeys.AddKey(0.0, -TurnAngleAtStart);
		FacingOffsetKeys.AddKey(StartTurnDuration, 0.0);
		FacingOffsetKeys.AddKey(ArrivalTime, 0.0);
		FacingOffsetKeys.AddKey(ArrivalTime + EndTurnDuration, TurnAngleAtEnd);
		FacingOffsetKeys.AddKey(TotalDuration, TurnAngleAtEnd);
	}
	const bool bHasTurn = FacingOffsetKeys.HasTurn();
	if (bHasTurn && !CanRailTurn(SplineComponent))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"Waypoint trajectory generation failed. The spline actor is not a rail of this plugin, so it cannot turn the character on the spot.");
		return false;
	}

	// A locked section refuses its new range. That is found out here, before anything else is written.
	GeneratorSection.SetRange(SectionRange);
	if (GeneratorSection.GetRange() != SectionRange)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "Waypoint trajectory generation failed. The section could not be resized, it may be locked.");
		return false;
	}
	AttachSection.SetRange(SectionRange);
	CreateTrajectorySpline(SplineComponent, SplineTransforms, ESplinePointType::Linear);
	if (!CreateSplinePositionKeyframes(MovieScene, SectionRange, SplineComponent, KeyTimes, KeyPositions))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "Waypoint trajectory generation failed to create spline keyframes.");
		return false;
	}
	if (!CreateFacingOffsetKeyframes(MovieScene, SectionRange, SplineComponent,
		bHasTurn ? TConstArrayView<double>(FacingOffsetKeys.TimesInSeconds) : TConstArrayView<double>(),
		bHasTurn ? TConstArrayView<float>(FacingOffsetKeys.YawOffsets) : TConstArrayView<float>()))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "Waypoint trajectory generation failed to key the turn.");
		return false;
	}
	return true;
}

bool UAnimGenOfflineWaypointTrajectoryGenerator::IsReadyToGenerateTrajectory() const
{
	return Waypoints.Num() >= 2;
}

void UAnimGenOfflineWaypointTrajectoryGenerator::SetWaypoints(TConstArrayView<FVector> InWaypoints, bool bInWorldSpace)
{
	Waypoints = InWaypoints;
	bWorldSpace = bInWorldSpace;
}

void UAnimGenOfflineWaypointTrajectoryGenerator::SetSpeed(double InSpeed)
{
	Speed = FMath::Max(InSpeed, 0.0);
}

void UAnimGenOfflineWaypointTrajectoryGenerator::SetFacing(bool bInFaceAlongPath, double InActorRotationOffset)
{
	bFaceAlongPath = bInFaceAlongPath;
	ActorRotationOffset = InActorRotationOffset;
}

void UAnimGenOfflineWaypointTrajectoryGenerator::SetCornerRadius(double InCornerRadius)
{
	CornerRadius = FMath::Max(InCornerRadius, 0.0);
}

void UAnimGenOfflineWaypointTrajectoryGenerator::SetSpeedProfile(double InAccelerationDuration, double InDecelerationDuration, double InHoldDurationAtEnd)
{
	AccelerationDuration = FMath::Max(InAccelerationDuration, 0.0);
	DecelerationDuration = FMath::Max(InDecelerationDuration, 0.0);
	HoldDurationAtEnd = FMath::Max(InHoldDurationAtEnd, 0.0);
}

void UAnimGenOfflineWaypointTrajectoryGenerator::SetTurns(double InTurnAngleAtStart, double InTurnDurationAtStart, double InTurnAngleAtEnd,
	double InTurnDurationAtEnd)
{
	TurnAngleAtStart = InTurnAngleAtStart;
	TurnDurationAtStart = InTurnDurationAtStart;
	TurnAngleAtEnd = InTurnAngleAtEnd;
	TurnDurationAtEnd = InTurnDurationAtEnd;
}

double UAnimGenOfflineWaypointTrajectoryGenerator::CalcDuration() const
{
	using namespace UE::AnimGenOffline::WaypointTrajectory;

	FSpeedProfile Profile;
	if (!UsesSpeed()
		|| !MakeSpeedProfile(CalcPathLength(), Speed, 0.0, FMath::Max(AccelerationDuration, 0.0), FMath::Max(DecelerationDuration, 0.0), Profile))
	{
		return 0.0;
	}
	return UE::AnimGenOffline::GetTurnStandingTime(TurnAngleAtStart, TurnDurationAtStart) + Profile.GetMoveDuration()
		+ FMath::Max(HoldDurationAtEnd, 0.0) + UE::AnimGenOffline::GetTurnStandingTime(TurnAngleAtEnd, TurnDurationAtEnd);
}

bool UAnimGenOfflineWaypointTrajectoryGenerator::UsesSpeed() const
{
	return Speed > UE::AnimGenOffline::MinTrajectorySpeed;
}

bool UAnimGenOfflineWaypointTrajectoryGenerator::CheckLimits(double SectionDurationSeconds, FString& OutReason) const
{
	using namespace UE::AnimGenOffline;

	const double Numbers[] = {Speed, ActorRotationOffset, CornerRadius, AccelerationDuration, DecelerationDuration, HoldDurationAtEnd};
	for (const double Number : Numbers)
	{
		if (!FMath::IsFinite(Number))
		{
			OutReason = TEXT("Speed, ActorRotationOffset, CornerRadius, AccelerationDuration, DecelerationDuration and HoldDurationAtEnd must be finite numbers");
			return false;
		}
	}
	if (CornerRadius > MaxTrajectoryPathLength || AccelerationDuration > MaxTrajectoryDurationSeconds
		|| DecelerationDuration > MaxTrajectoryDurationSeconds || HoldDurationAtEnd > MaxTrajectoryDurationSeconds)
	{
		OutReason = FString::Printf(TEXT("The corner radius may be at most %.0f cm, and the times to speed up, to slow down and to hold at the end at most %.0f seconds each"),
			MaxTrajectoryPathLength, MaxTrajectoryDurationSeconds);
		return false;
	}
	for (int32 WaypointIndex = 0; WaypointIndex < Waypoints.Num(); ++WaypointIndex)
	{
		if (Waypoints[WaypointIndex].ContainsNaN() || Waypoints[WaypointIndex].GetAbsMax() > MaxTrajectoryCoordinate)
		{
			OutReason = FString::Printf(TEXT("Waypoint %d is not a usable location. Every coordinate must be a number between -%.0f and %.0f cm"),
				WaypointIndex, MaxTrajectoryCoordinate, MaxTrajectoryCoordinate);
			return false;
		}
	}

	if (!CheckTurn(TurnAngleAtStart, TurnDurationAtStart, TEXT("TurnAngleAtStart"), TEXT("TurnDurationAtStart"), OutReason)
		|| !CheckTurn(TurnAngleAtEnd, TurnDurationAtEnd, TEXT("TurnAngleAtEnd"), TEXT("TurnDurationAtEnd"), OutReason))
	{
		return false;
	}

	const double PathLength = CalcPathLength();
	const double DurationSeconds = UsesSpeed() ? CalcDuration() : SectionDurationSeconds;
	if (PathLength > MaxTrajectoryPathLength || !(DurationSeconds <= MaxTrajectoryDurationSeconds))
	{
		OutReason = FString::Printf(
			TEXT("The path is %.0f cm long and takes %.1f seconds. A path may be at most %.0f cm long and take at most %.0f seconds, so use a shorter path or a higher Speed"),
			PathLength, DurationSeconds, MaxTrajectoryPathLength, MaxTrajectoryDurationSeconds);
		return false;
	}
	return true;
}

double UAnimGenOfflineWaypointTrajectoryGenerator::CalcPathLength() const
{
	UE::AnimGenOffline::WaypointTrajectory::FPath Path;
	UE::AnimGenOffline::WaypointTrajectory::BuildPath(Waypoints, CornerRadius, Path);
	return Path.GetLength();
}
