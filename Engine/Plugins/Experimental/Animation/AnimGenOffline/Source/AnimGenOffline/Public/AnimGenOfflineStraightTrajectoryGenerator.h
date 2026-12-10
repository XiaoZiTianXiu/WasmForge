// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineProceduralTrajectoryGenerator.h"
#include "AnimGenOfflineStraightTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINE_API

/**
 * Moves the character along a straight line in any direction, with a speed profile and a choice of what it faces.
 * With the defaults the character walks forward at 5 km/h for the length of the section and keeps looking forward.
 */
UCLASS(MinimalAPI, DisplayName="Straight Trajectory")
class UAnimGenOfflineStraightTrajectoryGenerator final : public UAnimGenOfflineProceduralTrajectoryGenerator
{
	GENERATED_BODY()

public:
	UE_API UAnimGenOfflineStraightTrajectoryGenerator();

	//~ Begin UObject overrides.
	UE_API virtual void Serialize(FArchive& Ar) override;
	//~ End UObject overrides.

	UE_API void SetDistance(double InDistance);
	UE_API double GetDistance() const;

protected:
	//~ Begin UAnimGenOfflineProceduralTrajectoryGenerator overrides.
	virtual bool TryGetRequestedPathLength(double& OutPathLength, FString& OutError) const override;
	virtual bool BuildSplinePoints(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
	                               double PathLength,
	                               UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
	                               FString& OutError) const override;
	//~ End UAnimGenOfflineProceduralTrajectoryGenerator overrides.

private:
	// Moves the settings of data saved before TrajectorySpeedProfiles into the current ones, so the path keeps its shape and timing.
	void ConvertLegacySettings();

	// The length of the line. Used by the modes that take a distance, the other modes get the length from the speed and the duration.
	UPROPERTY(EditAnywhere, Category = "Path",
		meta = (DisplayPriority = "1", ClampMin = "0.1", Units = "cm", EditCondition = "Mode == EAnimGenOfflineTrajectoryMode::Distance || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndDuration || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength", EditConditionHides))
	double Distance = 500.0;

	// Settings that only data saved before TrajectorySpeedProfiles holds. They are read on load and never saved.
	UPROPERTY()
	double ActorRotationOffset_DEPRECATED = 0.0;

	UPROPERTY()
	double StartSpeed_DEPRECATED = 0.0;

	UPROPERTY()
	double TargetSpeed_DEPRECATED = 138.889;

	UPROPERTY()
	double TransitionPoint_DEPRECATED = 50.0;
};

#undef UE_API
