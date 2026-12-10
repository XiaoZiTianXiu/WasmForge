// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineProceduralTrajectoryGenerator.h"
#include "AnimGenOfflineCircularTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINE_API

/** The way a circular trajectory turns, seen from above. */
UENUM()
enum class EAnimGenOfflineTrajectoryTurn : uint8
{
	// The path turns to the right, so the center of the circle is on the right of the direction of travel.
	Clockwise,

	// The path turns to the left, so the center of the circle is on the left of the direction of travel.
	CounterClockwise
};

/** Where the circle of a circular trajectory sits relative to the path actor. */
UENUM()
enum class EAnimGenOfflineTrajectoryCirclePlacement : uint8
{
	// The path starts at the path actor, which is where the character is attached at the first frame.
	StartAtPathActor,

	// The circle is centered on the path actor, so the path starts one radius away from it.
	CenterAtPathActor
};

/**
 * Moves the character along a circle or a part of one, with a speed profile and a choice of what it faces.
 * With the defaults the character walks one full circle of 2 m radius to the right at 5 km/h, starting at the path actor.
 */
UCLASS(MinimalAPI, DisplayName="Circular Trajectory")
class UAnimGenOfflineCircularTrajectoryGenerator final : public UAnimGenOfflineProceduralTrajectoryGenerator
{
	GENERATED_BODY()

public:
	UE_API UAnimGenOfflineCircularTrajectoryGenerator();

	//~ Begin UObject overrides.
	UE_API virtual void Serialize(FArchive& Ar) override;
	//~ End UObject overrides.

	UE_API void SetRadius(double InRadius);
	UE_API double GetRadius() const;

	UE_API void SetArcAngle(double InArcAngle);
	UE_API double GetArcAngle() const;

	UE_API void SetTurnDirection(EAnimGenOfflineTrajectoryTurn InTurnDirection);
	UE_API EAnimGenOfflineTrajectoryTurn GetTurnDirection() const;

	UE_API void SetPlacement(EAnimGenOfflineTrajectoryCirclePlacement InPlacement);
	UE_API EAnimGenOfflineTrajectoryCirclePlacement GetPlacement() const;

	UE_API void SetMaxPathError(double InMaxPathError);
	UE_API double GetMaxPathError() const;

	// The largest angle a circular path may turn through, in degrees. It is the most straight pieces a path has times the widest piece.
	UE_API static double GetMaxArcAngle();

protected:
	//~ Begin UAnimGenOfflineProceduralTrajectoryGenerator overrides.
	virtual bool TryGetRequestedPathLength(double& OutPathLength, FString& OutError) const override;
	virtual bool BuildSplinePoints(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
	                               double PathLength,
	                               UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
	                               FString& OutError) const override;
	virtual bool HasCenter() const override;
	//~ End UAnimGenOfflineProceduralTrajectoryGenerator overrides.

private:
	// Moves the settings of data saved before TrajectorySpeedProfiles into the current ones, so the path keeps its shape and timing.
	void ConvertLegacySettings();

	bool CheckRadius(FString& OutError) const;

	// The radius of the circle.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "1", ClampMin = "1.0", Units = "cm"))
	double Radius = 200.0;

	// How far the character goes around the circle. 180 is half a circle, 360 one lap and 720 two laps.
	// Used by the modes that take a distance, the other modes get the angle from the speed and the duration.
	UPROPERTY(EditAnywhere, Category = "Path",
		meta = (DisplayPriority = "2", ClampMin = "1.0", ClampMax = "30720.0", Units = "degrees", EditCondition = "Mode == EAnimGenOfflineTrajectoryMode::Distance || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndDuration || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength", EditConditionHides))
	double ArcAngle = 360.0;

	// Whether the path turns to the right or to the left of the direction it starts in.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "3"))
	EAnimGenOfflineTrajectoryTurn TurnDirection = EAnimGenOfflineTrajectoryTurn::Clockwise;

	// Whether the path starts at the path actor or the circle is centered on it. Start Offset moves either one.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "4"))
	EAnimGenOfflineTrajectoryCirclePlacement Placement = EAnimGenOfflineTrajectoryCirclePlacement::StartAtPathActor;

	// The largest distance between the path and the true circle. The path is made of straight pieces, a smaller value uses more of them.
	// A path of very many laps runs out of pieces. It then leaves the circle by more, and the log says by how much.
	UPROPERTY(EditAnywhere, Category = "Path", AdvancedDisplay, meta = (ClampMin = "0.001", ClampMax = "10.0", Units = "cm"))
	double MaxPathError = 0.1;

	// Settings that only data saved before TrajectorySpeedProfiles holds. They are read on load and never saved.
	UPROPERTY()
	float Degrees_DEPRECATED = 360.0f;

	UPROPERTY()
	float Velocity_DEPRECATED = 5.0f;

	UPROPERTY()
	float ActorRotationOffset_DEPRECATED = 90.0f;

	UPROPERTY()
	bool bAlignRotation_DEPRECATED = true;

	UPROPERTY()
	FAnimGenOfflineReductionSettings ReductionSettings_DEPRECATED = UE::AnimGenOffline::ReductionSettingsEnabled;
};

#undef UE_API
