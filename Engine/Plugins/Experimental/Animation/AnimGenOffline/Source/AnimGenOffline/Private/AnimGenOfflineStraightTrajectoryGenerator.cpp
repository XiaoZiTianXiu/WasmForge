// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineStraightTrajectoryGenerator.h"

#include "AnimGenOfflineTrajectoryLimits.h"
#include "AnimGenOfflineVersion.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Serialization/Archive.h"
#include "UObject/PropertyPortFlags.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineStraightTrajectoryGenerator)

UAnimGenOfflineStraightTrajectoryGenerator::UAnimGenOfflineStraightTrajectoryGenerator()
{
	// The character keeps looking forward whatever direction the line goes in, so a direction to the side strafes
	// and Backward walks backward.
	Facing = EAnimGenOfflineTrajectoryFacing::Character;
}

void UAnimGenOfflineStraightTrajectoryGenerator::Serialize(FArchive& Ar)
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

void UAnimGenOfflineStraightTrajectoryGenerator::SetDistance(double InDistance)
{
	Distance = InDistance;
}

double UAnimGenOfflineStraightTrajectoryGenerator::GetDistance() const
{
	return Distance;
}

void UAnimGenOfflineStraightTrajectoryGenerator::ConvertLegacySettings()
{
	// Data saved before TrajectorySpeedProfiles has the mode Duration as its default, which is not saved,
	// so every mode but a saved Distance stands for Duration.
	if (Mode != EAnimGenOfflineTrajectoryMode::Distance)
	{
		Mode = EAnimGenOfflineTrajectoryMode::Duration;
	}
	const bool bUsesDistance = Mode == EAnimGenOfflineTrajectoryMode::Distance;

	// That data stores the rotation of the character and a section that ends where the path does. Its directions count from +Y,
	// which Direction in Character space matches only for a model that faces +Y.
	Facing = EAnimGenOfflineTrajectoryFacing::Character;
	bTurnAlongPath = false;
	bSnapToFrames = false;

	// A whole turn faces the same way, so an angle beyond the range FacingAngle allows keeps its facing within it.
	FacingAngle = FMath::IsFinite(ActorRotationOffset_DEPRECATED) ? FMath::Fmod(ActorRotationOffset_DEPRECATED, 360.0) : ActorRotationOffset_DEPRECATED;

	SpeedProfile = FAnimGenOfflineTrajectorySpeedProfile();
	SpeedProfile.RampUnit = bUsesDistance ? EAnimGenOfflineTrajectoryRampUnit::Distance : EAnimGenOfflineTrajectoryRampUnit::Time;
	if (StartSpeed_DEPRECATED > UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		// The start speed holds up to the transition point, a percentage of the path, and then changes evenly to the target speed
		// until the end. That is a path at the start speed with a closing ramp over the rest.
		const double RampFraction = 1.0 - FMath::Clamp(TransitionPoint_DEPRECATED / 100.0, 0.0, 1.0);
		SpeedProfile.Speed = StartSpeed_DEPRECATED;
		if (RampFraction > UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			SpeedProfile.EndSpeed = TargetSpeed_DEPRECATED;
			if (bUsesDistance)
			{
				SpeedProfile.DecelerationDistance = Distance * RampFraction;
			}
			else
			{
				SpeedProfile.DecelerationDuration = Duration * RampFraction;
			}
		}
	}
	else
	{
		// A start speed of zero is only valid with a transition point of zero: the speed rises evenly from standing still to the
		// target speed over the whole path.
		SpeedProfile.StartSpeed = 0.0;
		SpeedProfile.Speed = TargetSpeed_DEPRECATED;
		if (bUsesDistance)
		{
			SpeedProfile.AccelerationDistance = Distance;
		}
		else
		{
			SpeedProfile.AccelerationDuration = Duration;
		}
	}
}

bool UAnimGenOfflineStraightTrajectoryGenerator::TryGetRequestedPathLength(double& OutPathLength, FString& OutError) const
{
	if (!FMath::IsFinite(Distance) || Distance <= UE_DOUBLE_KINDA_SMALL_NUMBER || Distance > UE::AnimGenOffline::MaxTrajectoryPathLength)
	{
		OutError = FString::Printf(TEXT("Distance must be a number above zero and at most %.0f cm"), UE::AnimGenOffline::MaxTrajectoryPathLength);
		return false;
	}
	OutPathLength = Distance;
	return true;
}

bool UAnimGenOfflineStraightTrajectoryGenerator::BuildSplinePoints(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
                                                                   double PathLength,
                                                                   UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
                                                                   FString& OutError) const
{
	if (!FMath::IsFinite(PathLength) || PathLength <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		OutError = TEXT("The path needs a length above zero");
		return false;
	}

	// A line needs its two ends. A facing that turns along the path adds points so the turn between two points stays small.
	const double TravelYaw = CalcStartTravelYaw(Input);
	const double TravelRadians = FMath::DegreesToRadians(TravelYaw);
	const FVector TravelDirection(FMath::Cos(TravelRadians), FMath::Sin(TravelRadians), 0.0);
	const int32 NumSegments = CalcNumFacingSegments();
	OutTrajectory.SplinePoints.SetNum(NumSegments + 1);
	for (int32 PointIndex = 0; PointIndex <= NumSegments; ++PointIndex)
	{
		const double PathAlpha = static_cast<double>(PointIndex) / static_cast<double>(NumSegments);
		const double Yaw = CalcPointYaw(Input, TravelYaw, TravelYaw, PathAlpha);
		OutTrajectory.SplinePoints[PointIndex] = FTransform(FRotator(0.0, Yaw, 0.0), StartOffset + TravelDirection * (PathLength * PathAlpha));
	}
	return true;
}
