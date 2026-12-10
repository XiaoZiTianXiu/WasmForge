// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCircularTrajectoryGenerator.h"

#include "AnimGenOfflineTrajectoryLimits.h"
#include "AnimGenOfflineVersion.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Serialization/Archive.h"
#include "UObject/PropertyPortFlags.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineCircularTrajectoryGenerator)

namespace UE::AnimGenOffline::CircularTrajectory
{
	// The smallest radius a circle can have and the range MaxPathError is kept in, in cm.
	constexpr double MinRadius = 1.0;
	constexpr double MinPathError = 0.001;
	constexpr double MaxPathErrorLimit = 10.0;

	// The largest part of the circle one straight piece of the path spans, in degrees, and the most pieces a path is made of.
	// Together they bound the angle a path can turn through, which is a little over 85 laps.
	constexpr double MaxStepDegrees = 15.0;
	constexpr int32 MaxNumSegments = 2048;
	constexpr double MaxArcDegrees = MaxStepDegrees * static_cast<double>(MaxNumSegments);

	// Data saved before TrajectorySpeedProfiles stores the speed in km per hour.
	constexpr double KilometersPerHourToCentimetersPerSecond = 100000.0 / 3600.0;
}

UAnimGenOfflineCircularTrajectoryGenerator::UAnimGenOfflineCircularTrajectoryGenerator()
{
	// A circle is asked for by its angle, so the speed and the angle decide how long the section becomes.
	Mode = EAnimGenOfflineTrajectoryMode::Distance;
}

void UAnimGenOfflineCircularTrajectoryGenerator::Serialize(FArchive& Ar)
{
	using namespace UE::AnimGenOffline;

	Super::Serialize(Ar);
	Ar.UsingCustomVersion(FAnimGenOfflineVersion::GUID);

	// Only data loaded from a saved asset can be older. Undo and duplication carry current data.
	const bool bIsLoadingSavedData = Ar.IsLoading() && Ar.IsPersistent() && !Ar.IsTransacting() && !(Ar.GetPortFlags() & PPF_Duplicate);
	if (bIsLoadingSavedData && Ar.CustomVer(FAnimGenOfflineVersion::GUID) < FAnimGenOfflineVersion::TrajectorySpeedProfiles)
	{
		ConvertLegacySettings();
	}
}

void UAnimGenOfflineCircularTrajectoryGenerator::SetRadius(double InRadius)
{
	Radius = InRadius;
}

double UAnimGenOfflineCircularTrajectoryGenerator::GetRadius() const
{
	return Radius;
}

void UAnimGenOfflineCircularTrajectoryGenerator::SetArcAngle(double InArcAngle)
{
	ArcAngle = InArcAngle;
}

double UAnimGenOfflineCircularTrajectoryGenerator::GetArcAngle() const
{
	return ArcAngle;
}

void UAnimGenOfflineCircularTrajectoryGenerator::SetTurnDirection(EAnimGenOfflineTrajectoryTurn InTurnDirection)
{
	TurnDirection = InTurnDirection;
}

EAnimGenOfflineTrajectoryTurn UAnimGenOfflineCircularTrajectoryGenerator::GetTurnDirection() const
{
	return TurnDirection;
}

void UAnimGenOfflineCircularTrajectoryGenerator::SetPlacement(EAnimGenOfflineTrajectoryCirclePlacement InPlacement)
{
	Placement = InPlacement;
}

EAnimGenOfflineTrajectoryCirclePlacement UAnimGenOfflineCircularTrajectoryGenerator::GetPlacement() const
{
	return Placement;
}

void UAnimGenOfflineCircularTrajectoryGenerator::SetMaxPathError(double InMaxPathError)
{
	MaxPathError = InMaxPathError;
}

double UAnimGenOfflineCircularTrajectoryGenerator::GetMaxPathError() const
{
	return MaxPathError;
}

double UAnimGenOfflineCircularTrajectoryGenerator::GetMaxArcAngle()
{
	return UE::AnimGenOffline::CircularTrajectory::MaxArcDegrees;
}

void UAnimGenOfflineCircularTrajectoryGenerator::ConvertLegacySettings()
{
	using namespace UE::AnimGenOffline;

	// Older data describes a circle around the path actor from its X axis toward Y at one speed, in a section that ends with the path.
	// Forward in Character space gives that start only for a model that faces +Y.
	Mode = EAnimGenOfflineTrajectoryMode::Distance;
	Placement = EAnimGenOfflineTrajectoryCirclePlacement::CenterAtPathActor;
	TurnDirection = EAnimGenOfflineTrajectoryTurn::Clockwise;
	Direction = EAnimGenOfflineTrajectoryDirection::Forward;
	DirectionAngleOffset = 0.0;
	DirectionSpace = EAnimGenOfflineTrajectorySpace::Character;
	StartOffset = FVector::ZeroVector;
	bSnapToFrames = false;
	SpeedProfile = FAnimGenOfflineTrajectorySpeedProfile();
	SpeedProfile.Speed = Velocity_DEPRECATED * CircularTrajectory::KilometersPerHourToCentimetersPerSecond;

	// An angle beyond the largest the generator builds is cut to it, so the converted path can still be generated.
	const double SavedArcAngle = Degrees_DEPRECATED;
	ArcAngle = FMath::IsFinite(SavedArcAngle) ? FMath::Min(SavedArcAngle, GetMaxArcAngle()) : SavedArcAngle;

	// With alignment the saved rotation offset counts from a quarter turn to the left of the path, so 90 faces along it.
	// Without alignment it is the rotation of the character itself.
	bTurnAlongPath = false;
	if (bAlignRotation_DEPRECATED)
	{
		Facing = EAnimGenOfflineTrajectoryFacing::AlongPath;
		FacingAngle = ActorRotationOffset_DEPRECATED - 90.0;
	}
	else
	{
		Facing = EAnimGenOfflineTrajectoryFacing::Character;
		FacingAngle = ActorRotationOffset_DEPRECATED;
	}

	// A whole turn faces the same way, so an angle beyond the range FacingAngle allows keeps its facing within it.
	if (FMath::IsFinite(FacingAngle))
	{
		FacingAngle = FMath::Fmod(FacingAngle, 360.0);
	}

	// The saved point reduction keeps the path within its position error. With the reduction off the path is as fine as it gets.
	MaxPathError = ReductionSettings_DEPRECATED.bReduceSplinePoints
		? FMath::Clamp(ReductionSettings_DEPRECATED.MaxPositionError, CircularTrajectory::MinPathError, CircularTrajectory::MaxPathErrorLimit)
		: CircularTrajectory::MinPathError;
}

bool UAnimGenOfflineCircularTrajectoryGenerator::CheckRadius(FString& OutError) const
{
	using namespace UE::AnimGenOffline;

	if (!FMath::IsFinite(Radius) || Radius < CircularTrajectory::MinRadius || Radius > MaxTrajectoryCoordinate)
	{
		OutError = FString::Printf(TEXT("Radius must be a number between %.0f and %.0f cm"), CircularTrajectory::MinRadius, MaxTrajectoryCoordinate);
		return false;
	}
	return true;
}

bool UAnimGenOfflineCircularTrajectoryGenerator::TryGetRequestedPathLength(double& OutPathLength, FString& OutError) const
{
	using namespace UE::AnimGenOffline;

	if (!CheckRadius(OutError))
	{
		return false;
	}
	if (!FMath::IsFinite(ArcAngle) || ArcAngle <= UE_DOUBLE_KINDA_SMALL_NUMBER || ArcAngle > CircularTrajectory::MaxArcDegrees)
	{
		OutError = FString::Printf(TEXT("ArcAngle must be a number above zero and at most %.0f degrees, which is %.0f laps"),
			CircularTrajectory::MaxArcDegrees, FMath::FloorToDouble(CircularTrajectory::MaxArcDegrees / 360.0));
		return false;
	}
	OutPathLength = Radius * FMath::DegreesToRadians(ArcAngle);
	if (OutPathLength > MaxTrajectoryPathLength)
	{
		OutError = FString::Printf(TEXT("The arc is %.0f cm long. A path may be at most %.0f cm long, so use a smaller Radius or ArcAngle"),
			OutPathLength, MaxTrajectoryPathLength);
		return false;
	}
	return true;
}

bool UAnimGenOfflineCircularTrajectoryGenerator::BuildSplinePoints(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
                                                                   double PathLength,
                                                                   UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
                                                                   FString& OutError) const
{
	using namespace UE::AnimGenOffline;

	if (!CheckRadius(OutError))
	{
		return false;
	}
	if (!FMath::IsFinite(PathLength) || PathLength <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		OutError = TEXT("The path needs a length above zero");
		return false;
	}
	if (!FMath::IsFinite(MaxPathError) || MaxPathError <= 0.0)
	{
		OutError = TEXT("MaxPathError must be a number above zero");
		return false;
	}

	// A path that turns further than the pieces can follow is refused, also when the speed and the duration ask for that turn.
	const double ArcRadians = PathLength / Radius;
	const double ArcDegrees = FMath::RadiansToDegrees(ArcRadians);
	if (ArcDegrees > CircularTrajectory::MaxArcDegrees)
	{
		OutError = FString::Printf(
			TEXT("The path turns %.0f degrees around the circle. A circular path may turn at most %.0f degrees, which is %.0f laps, so use a larger Radius, a lower speed or a shorter duration"),
			ArcDegrees, CircularTrajectory::MaxArcDegrees, FMath::FloorToDouble(CircularTrajectory::MaxArcDegrees / 360.0));
		return false;
	}

	// The spline is a chain of equal straight pieces with its points on the circle. A piece leaves the circle by at most
	// MaxPathError at its middle, which gives the angle one piece may span.
	const double PathErrorRatio = FMath::Clamp(MaxPathError / Radius, 0.0, 1.0);
	const double MaxStepRadians = FMath::Min(2.0 * FMath::Acos(1.0 - PathErrorRatio), FMath::DegreesToRadians(CircularTrajectory::MaxStepDegrees));
	const double NumWantedSegments = FMath::CeilToDouble(ArcRadians / FMath::Max(MaxStepRadians, UE_DOUBLE_SMALL_NUMBER));
	const int32 NumShapeSegments = static_cast<int32>(FMath::Clamp(NumWantedSegments, 1.0, static_cast<double>(CircularTrajectory::MaxNumSegments)));
	const int32 NumSegments = FMath::Max(NumShapeSegments, CalcNumFacingSegments());

	// With every piece in use the pieces are wider than MaxPathError allows. The path is still built, and the note says how far it is off.
	const double PathError = Radius * (1.0 - FMath::Cos(0.5 * ArcRadians / static_cast<double>(NumSegments)));
	if (NumWantedSegments > static_cast<double>(CircularTrajectory::MaxNumSegments) && PathError > MaxPathError)
	{
		OutTrajectory.Notes.Add(FString::Printf(
			TEXT("The path uses all %d pieces a path may have and leaves the circle by up to %.3f cm, where MaxPathError asks for %.3f cm. Use fewer laps or a larger MaxPathError"),
			CircularTrajectory::MaxNumSegments, PathError, MaxPathError));
	}

	// The center lies a quarter turn to the side of the direction of travel, on the side the path turns to.
	const double TurnSign = TurnDirection == EAnimGenOfflineTrajectoryTurn::Clockwise ? 1.0 : -1.0;
	const double StartTravelYaw = CalcStartTravelYaw(Input);
	const double StartCenterRadians = FMath::DegreesToRadians(StartTravelYaw + TurnSign * 90.0);
	const FVector StartToCenter(FMath::Cos(StartCenterRadians), FMath::Sin(StartCenterRadians), 0.0);
	const FVector Center = Placement == EAnimGenOfflineTrajectoryCirclePlacement::CenterAtPathActor
		? StartOffset
		: StartOffset + StartToCenter * Radius;

	OutTrajectory.SplinePoints.SetNum(NumSegments + 1);
	for (int32 PointIndex = 0; PointIndex <= NumSegments; ++PointIndex)
	{
		const double PathAlpha = static_cast<double>(PointIndex) / static_cast<double>(NumSegments);
		const double TravelYaw = StartTravelYaw + TurnSign * ArcDegrees * PathAlpha;
		const double CenterYaw = TravelYaw + TurnSign * 90.0;
		const double CenterRadians = FMath::DegreesToRadians(CenterYaw);
		const FVector PointToCenter(FMath::Cos(CenterRadians), FMath::Sin(CenterRadians), 0.0);
		const double Yaw = CalcPointYaw(Input, TravelYaw, CenterYaw, PathAlpha);
		OutTrajectory.SplinePoints[PointIndex] = FTransform(FRotator(0.0, Yaw, 0.0), Center - PointToCenter * Radius);
	}
	return true;
}

bool UAnimGenOfflineCircularTrajectoryGenerator::HasCenter() const
{
	return true;
}
