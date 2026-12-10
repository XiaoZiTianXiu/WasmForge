// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineTrajectorySpeedProfile.h"
#include "AnimGenOfflineTrajectoryTurn.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/FrameRate.h"
#include "AnimGenOfflineProceduralTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINE_API

/** The space the direction of a trajectory is given in. */
UENUM()
enum class EAnimGenOfflineTrajectorySpace : uint8
{
	// Relative to the path actor. Forward is where a character faces that stands on the path actor without a rotation of its own.
	Character,

	// Relative to the world. Forward is world X and Right is world Y.
	World
};

/** What the character faces while it follows a trajectory. */
UENUM()
enum class EAnimGenOfflineTrajectoryFacing : uint8
{
	// The character faces where it moves. The facing angle turns it away from that, 180 walks backward.
	AlongPath,

	// The character keeps one direction, measured from the forward of the path actor. With a facing angle of 0 a path to the side strafes.
	Character UMETA(DisplayName = "Fixed To Character"),

	// The character keeps one direction, and the facing angle is its world yaw: 0 faces world X and 90 faces world Y.
	World UMETA(DisplayName = "Fixed To World"),

	// The character faces the center of the circle it moves on. Only for paths that have a center.
	TowardCenter,

	// The character faces away from the center of the circle it moves on. Only for paths that have a center.
	AwayFromCenter
};

/** What a turn of the facing along a trajectory is spread over. */
UENUM()
enum class EAnimGenOfflineTrajectoryTurnBasis : uint8
{
	// The facing turns evenly with the distance the character covers, so it turns where it moves and faster where it moves faster.
	Distance,

	// The facing turns evenly with the time the character moves, so it also turns where it moves slowly.
	Time
};

namespace UE::AnimGenOffline
{
	// What a procedural trajectory needs to know about the section and the character it is built for.
	struct FTrajectoryBuildInput
	{
		// The duration of the section before the trajectory is generated, which the modes that keep the section fit the path into.
		double SectionDurationSeconds = 0.0;

		// The rate of the frames a resized section is a whole number of.
		FFrameRate DisplayRate = FFrameRate(30, 1);

		// The yaw of the axis the character model faces along on an unrotated actor, in degrees. 0 is X and 90 is Y.
		double FacingAxisYaw = 90.0;

		// The world yaw of the path actor, which world space directions are brought into the space of the path with.
		double PathActorWorldYaw = 0.0;
	};

	// A trajectory before it is written to Sequencer.
	struct FTrajectoryBuildOutput
	{
		// The spline points in the space of the path actor, evenly spaced along the path. Each rotation is the actor rotation there.
		TArray<FTransform> SplinePoints;

		// The speed along the path over the time of the section.
		FSolvedTrajectorySpeedProfile SpeedProfile;

		// The length of the path in cm and the duration of the section in seconds.
		double PathLength = 0.0;
		double DurationSeconds = 0.0;

		// Whether the section is resized to DurationSeconds.
		bool bResizesSection = false;

		// Things the settings ask for that the path does not do, such as a value that is not used. The generator logs them.
		TArray<FString> Notes;

		// The yaw the rail adds to the facing of the path over the time of the section: the turns on the spot and a turn by time.
		FTrajectoryFacingOffsetKeys FacingOffsetKeys;
	};
}

/**
 * Base class of the trajectory generators that build a path from a shape and a speed profile.
 * It owns the settings every such path has and writes the path to the spline and the rail position track. A subclass adds the shape.
 */
UCLASS(Abstract, MinimalAPI)
class UAnimGenOfflineProceduralTrajectoryGenerator : public UAnimGenOfflineTrajectoryGenerator
{
	GENERATED_BODY()

public:
	//~ Begin UAnimGenOfflineTrajectoryGenerator overrides.
	UE_API virtual bool GenerateTrajectorySpline(UMovieScene* MovieScene,
	                                             UCineSplineComponent& SplineComponent,
	                                             UAnimGenOfflineGeneratorSection& GeneratorSection,
	                                             UMovieScene3DAttachSection& AttachSection) override;
	UE_API virtual bool CheckLimits(double SectionDurationSeconds, FString& OutReason) const override;
	//~ End UAnimGenOfflineTrajectoryGenerator overrides.

	// Builds the trajectory from the settings without changing anything. Returns false with the reason when the settings give no path.
	UE_API bool BuildTrajectory(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
	                            UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
	                            FString& OutError) const;

	// The yaw in the space of the path actor the character moves along at the start of the path, in degrees.
	UE_API double CalcStartTravelYaw(const UE::AnimGenOffline::FTrajectoryBuildInput& Input) const;

	// The facing modes this generator cannot use, by name, which the details panel shows disabled in the Facing choices.
	UFUNCTION()
	UE_API TArray<FString> GetRestrictedFacingValues() const;

	// The direction of travel: a preset, degrees added to it clockwise seen from above, and the space both are in.
	UE_API void SetDirection(EAnimGenOfflineTrajectoryDirection InDirection,
	                         double InDirectionAngleOffset = 0.0,
	                         EAnimGenOfflineTrajectorySpace InDirectionSpace = EAnimGenOfflineTrajectorySpace::Character);
	UE_API EAnimGenOfflineTrajectoryDirection GetDirection() const;
	UE_API double GetDirectionAngleOffset() const;
	UE_API EAnimGenOfflineTrajectorySpace GetDirectionSpace() const;

	UE_API void SetStartOffset(const FVector& InStartOffset);
	UE_API const FVector& GetStartOffset() const;

	UE_API void SetMode(EAnimGenOfflineTrajectoryMode InMode);
	UE_API EAnimGenOfflineTrajectoryMode GetMode() const;

	UE_API void SetDuration(double InDuration);
	UE_API double GetDuration() const;

	UE_API void SetSnapToFrames(bool bInSnapToFrames);
	UE_API bool GetSnapToFrames() const;

	// The speed settings. The reference that can be written to is for changing single members in place.
	UE_API void SetSpeedProfile(const FAnimGenOfflineTrajectorySpeedProfile& InSpeedProfile);
	UE_API const FAnimGenOfflineTrajectorySpeedProfile& GetSpeedProfile() const;
	UE_API FAnimGenOfflineTrajectorySpeedProfile& GetSpeedProfile();

	// What the character faces and the angle it is turned away from that.
	UE_API void SetFacing(EAnimGenOfflineTrajectoryFacing InFacing, double InFacingAngle = 0.0);
	UE_API EAnimGenOfflineTrajectoryFacing GetFacing() const;
	UE_API double GetFacingAngle() const;

	// Whether the facing angle turns along the path, and the angle it has at the end of the path when it does.
	UE_API void SetTurnAlongPath(bool bInTurnAlongPath, double InEndFacingAngle = 0.0);
	UE_API bool GetTurnAlongPath() const;
	UE_API double GetEndFacingAngle() const;

	// What the turn along the path is spread over.
	UE_API void SetTurnBasis(EAnimGenOfflineTrajectoryTurnBasis InTurnBasis);
	UE_API EAnimGenOfflineTrajectoryTurnBasis GetTurnBasis() const;

	// The turns on the spot before the character sets off and after it arrived: the angle turned through, clockwise seen
	// from above, and the time the turn takes, which adds to the standing time.
	UE_API void SetTurnAtStart(double InTurnAngle, double InTurnDuration = 1.0);
	UE_API void SetTurnAtEnd(double InTurnAngle, double InTurnDuration = 1.0);
	UE_API double GetTurnAngleAtStart() const;
	UE_API double GetTurnDurationAtStart() const;
	UE_API double GetTurnAngleAtEnd() const;
	UE_API double GetTurnDurationAtEnd() const;

protected:
	// The length of the path the settings ask for, used by the modes that take a distance. Returns false with the reason when there is none.
	virtual bool TryGetRequestedPathLength(double& OutPathLength, FString& OutError) const
		PURE_VIRTUAL(UAnimGenOfflineProceduralTrajectoryGenerator::TryGetRequestedPathLength, return false;);

	// Fills the spline points of a path of the given length, evenly spaced by distance, with CalcPointYaw as the yaw of each point.
	// Notes of the trajectory may be added. Returns false with the reason when the shape cannot be built.
	virtual bool BuildSplinePoints(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
	                               double PathLength,
	                               UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
	                               FString& OutError) const
		PURE_VIRTUAL(UAnimGenOfflineProceduralTrajectoryGenerator::BuildSplinePoints, return false;);

	// Whether the path has a center the character can face.
	UE_API virtual bool HasCenter() const;

	// The yaw of the actor at a point of the path in the space of the path actor, in degrees. TravelYaw is the direction of the
	// path there, CenterYaw the direction to the center, PathAlpha the covered fraction of the path.
	UE_API double CalcPointYaw(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
	                           double TravelYaw,
	                           double CenterYaw,
	                           double PathAlpha) const;

	// The least number of spline segments that keeps the turn of the facing between two neighboring points well below half a turn,
	// which the spline needs to turn the character the right way around.
	UE_API int32 CalcNumFacingSegments() const;

	// The direction the character moves in. For a path that turns this is the direction at its start.
	// With the facing Fixed To Character the character keeps looking forward, so Left strafes and Backward walks backward.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "10"))
	EAnimGenOfflineTrajectoryDirection Direction = EAnimGenOfflineTrajectoryDirection::Forward;

	// Degrees added to Direction, clockwise seen from above. Forward with 30 moves 30 degrees to the right of forward.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "11", ClampMin = "-360.0", ClampMax = "360.0", Units = "degrees"))
	double DirectionAngleOffset = 0.0;

	// Whether Direction is relative to the path actor, which is where the character faces at the start, or to the world.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "12"))
	EAnimGenOfflineTrajectorySpace DirectionSpace = EAnimGenOfflineTrajectorySpace::Character;

	// Where the path starts, as an offset from the path actor in its own space. Zero starts the path at the path actor.
	UPROPERTY(EditAnywhere, Category = "Path", meta = (DisplayPriority = "13", Units = "cm"))
	FVector StartOffset = FVector::ZeroVector;

	// Which two of speed, distance and duration are given. The third follows from them.
	// The modes that keep the section length never resize the section, the other modes resize it to the path.
	UPROPERTY(EditAnywhere, Category = "Timing")
	EAnimGenOfflineTrajectoryMode Mode = EAnimGenOfflineTrajectoryMode::SectionLength;

	// How long the section becomes, holds included. Snap To Frames can add less than one frame to it.
	UPROPERTY(EditAnywhere, Category = "Timing",
		meta = (ClampMin = "0.1", ForceUnits = "seconds", EditCondition = "Mode == EAnimGenOfflineTrajectoryMode::Duration || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndDuration", EditConditionHides))
	double Duration = 3.0;

	// Makes a resized section a whole number of frames long, counted from its start.
	// The character stands still for the part of a frame that adds.
	UPROPERTY(EditAnywhere, Category = "Timing",
		meta = (EditCondition = "Mode != EAnimGenOfflineTrajectoryMode::SectionLength && Mode != EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength", EditConditionHides))
	bool bSnapToFrames = true;

	// How fast the character moves along the path over time.
	UPROPERTY(EditAnywhere, Category = "Speed", meta = (ShowOnlyInnerProperties))
	FAnimGenOfflineTrajectorySpeedProfile SpeedProfile;

	// What the character faces while it moves.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (GetRestrictedEnumValues = "GetRestrictedFacingValues"))
	EAnimGenOfflineTrajectoryFacing Facing = EAnimGenOfflineTrajectoryFacing::AlongPath;

	// Degrees the character is turned away from what Facing gives, clockwise seen from above.
	// For Fixed To World it is not an offset but the world yaw itself.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (ClampMin = "-360.0", ClampMax = "360.0", Units = "degrees"))
	double FacingAngle = 0.0;

	// Turns the character from Facing Angle at the start of the path to End Facing Angle at its end.
	// Turn Basis spreads the turn over the distance or the time of the move, so the character turns while it moves and not while it stands.
	UPROPERTY(EditAnywhere, Category = "Facing")
	bool bTurnAlongPath = false;

	// The facing angle at the end of the path. A difference of more than 360 degrees makes the character spin.
	UPROPERTY(EditAnywhere, Category = "Facing",
		meta = (ClampMin = "-3600.0", ClampMax = "3600.0", Units = "degrees", EditCondition = "bTurnAlongPath", EditConditionHides))
	double EndFacingAngle = 0.0;

	// Whether the turn along the path is spread evenly over the distance or over the time the character moves.
	// By time the character also turns where it moves slowly.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (EditCondition = "bTurnAlongPath", EditConditionHides))
	EAnimGenOfflineTrajectoryTurnBasis TurnBasis = EAnimGenOfflineTrajectoryTurnBasis::Distance;

	// The angle the character turns through on the spot before it sets off, clockwise seen from above. It ends the turn
	// facing the way the path starts, so it begins turned back by this angle. Zero is no turn and a full turn is the most.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (ClampMin = "-360.0", ClampMax = "360.0", Units = "degrees"))
	double TurnAngleAtStart = 0.0;

	// How long the turn before the character sets off takes. It adds to the standing time: the hold at the start, then the turn.
	// Only used when Turn Angle At Start is not zero.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (ClampMin = "0.1", ForceUnits = "seconds"))
	double TurnDurationAtStart = 1.0;

	// The angle the character turns through on the spot after it arrived, clockwise seen from above, from the facing it
	// arrives with. Zero is no turn and a full turn is the most.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (ClampMin = "-360.0", ClampMax = "360.0", Units = "degrees"))
	double TurnAngleAtEnd = 0.0;

	// How long the turn after the character arrived takes. It adds to the standing time: the turn, then the hold at the end.
	// Only used when Turn Angle At End is not zero.
	UPROPERTY(EditAnywhere, Category = "Facing", meta = (ClampMin = "0.1", ForceUnits = "seconds"))
	double TurnDurationAtEnd = 1.0;
};

#undef UE_API
