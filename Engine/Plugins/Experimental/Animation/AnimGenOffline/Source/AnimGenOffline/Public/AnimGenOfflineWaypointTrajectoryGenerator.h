// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineTrajectoryGenerator.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Math/Vector.h"
#include "AnimGenOfflineWaypointTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINE_API

/** Moves the character through waypoints on straight segments with rounded corners at a constant speed, with optional speed up, slow down and hold.
 * Scripting only for now, so HideDropdown keeps it out of the class picker of the details panel. */
UCLASS(MinimalAPI, HideDropdown, DisplayName="Waypoint Trajectory")
class UAnimGenOfflineWaypointTrajectoryGenerator final : public UAnimGenOfflineTrajectoryGenerator
{
	GENERATED_BODY()

public:
	//~ Begin UAnimGenOfflineTrajectoryGenerator overrides.
	UE_API virtual bool GenerateTrajectorySpline(UMovieScene* MovieScene,
	                                             UCineSplineComponent& SplineComponent,
	                                             UAnimGenOfflineGeneratorSection& GeneratorSection,
	                                             UMovieScene3DAttachSection& AttachSection) override;
	UE_API virtual bool IsReadyToGenerateTrajectory() const override;
	UE_API virtual bool CheckLimits(double SectionDurationSeconds, FString& OutReason) const override;
	//~ End UAnimGenOfflineTrajectoryGenerator overrides.

	UE_API void SetWaypoints(TConstArrayView<FVector> InWaypoints, bool bInWorldSpace);
	UE_API void SetSpeed(double InSpeed);
	UE_API void SetFacing(bool bInFaceAlongPath, double InActorRotationOffset);
	UE_API void SetCornerRadius(double InCornerRadius);
	UE_API void SetSpeedProfile(double InAccelerationDuration, double InDecelerationDuration, double InHoldDurationAtEnd);

	// The turns on the spot before the character sets off and after it arrived: the angle turned through in degrees, clockwise
	// seen from above, and the seconds the turn takes. An angle of zero is no turn.
	UE_API void SetTurns(double InTurnAngleAtStart, double InTurnDurationAtStart, double InTurnAngleAtEnd, double InTurnDurationAtEnd);

	// The length of the path through the waypoints with its corners rounded, in the space the waypoints are given in.
	UE_API double CalcPathLength() const;

	// How long the section becomes when the trajectory is generated: the turns on the spot, the time the path takes at the speed and the hold.
	// Zero when the speed is zero, which keeps the duration the section has.
	UE_API double CalcDuration() const;

	// Whether the speed decides the duration of the section. A speed of zero keeps the duration the section has.
	UE_API bool UsesSpeed() const;

private:
	// The points the character moves through in cm, in order. The first point is where the character starts.
	UPROPERTY(EditAnywhere, Category = "")
	TArray<FVector> Waypoints;

	// Whether the waypoints are world space locations. When disabled they are relative to the spline actor.
	UPROPERTY(EditAnywhere, Category = "")
	bool bWorldSpace = false;

	// The speed along the path. The section is resized to the time the path takes at this speed.
	// Zero keeps the section duration and uses the speed that covers the path in that time.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.0", Units="cm/s"))
	double Speed = 138.889; // 5 km/h, which is normal walking speed.

	// Turn the character so it faces along the path. When disabled the character keeps one facing direction.
	UPROPERTY(EditAnywhere, Category = "")
	bool bFaceAlongPath = true;

	// Facing along the path: degrees added to the path direction, 90 or 270 strafe and 180 moves backward.
	// Otherwise the yaw the character faces in the space of the waypoints, where 0 faces X and 90 faces Y.
	UPROPERTY(EditAnywhere, Category = "", meta=(Units="degrees"))
	double ActorRotationOffset = 0.0;

	// The radius used to round the corners at the waypoints. Zero keeps the corners sharp.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.0", Units="cm"))
	double CornerRadius = 50.0;

	// The time it takes to speed up from standing still at the start of the path. Zero starts at full speed.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.0", ForceUnits="seconds"))
	double AccelerationDuration = 0.0;

	// The time it takes to slow down to standing still at the end of the path. Zero arrives at full speed.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.0", ForceUnits="seconds"))
	double DecelerationDuration = 0.0;

	// How long the character stays at the last waypoint after it arrived.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.0", ForceUnits="seconds"))
	double HoldDurationAtEnd = 0.0;

	// The angle the character turns through on the spot before it sets off, clockwise seen from above. It ends the turn
	// facing the way the path starts. Zero is no turn and a full turn is the most.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="-360.0", ClampMax="360.0", Units="degrees"))
	double TurnAngleAtStart = 0.0;

	// How long the turn before the character sets off takes. Only used when the angle is not zero.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.1", ForceUnits="seconds"))
	double TurnDurationAtStart = 1.0;

	// The angle the character turns through on the spot after it arrived, clockwise seen from above. Zero is no turn and
	// a full turn is the most.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="-360.0", ClampMax="360.0", Units="degrees"))
	double TurnAngleAtEnd = 0.0;

	// How long the turn after the character arrived takes, before the hold at the end. Only used when the angle is not zero.
	UPROPERTY(EditAnywhere, Category = "", meta=(ClampMin="0.1", ForceUnits="seconds"))
	double TurnDurationAtEnd = 1.0;
};

#undef UE_API
