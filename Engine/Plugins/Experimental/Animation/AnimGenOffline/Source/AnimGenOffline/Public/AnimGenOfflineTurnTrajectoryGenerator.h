// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineTrajectoryTurn.h"
#include "Containers/UnrealString.h"
#include "Math/Vector.h"
#include "Misc/FrameRate.h"
#include "AnimGenOfflineTurnTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINE_API

/** What decides how long a turn on the spot takes. */
UENUM()
enum class EAnimGenOfflineTurnTiming : uint8
{
	// The section keeps its length. The turn takes what the two holds leave of it.
	SectionLength,

	// The section is resized to Duration. The turn takes what the two holds leave of it.
	Duration
};

namespace UE::AnimGenOffline
{
	// A turn on the spot before it is written to Sequencer.
	struct FTrajectoryTurnOutput
	{
		// The yaw the rail adds over the time of the section. Without a turn every key is zero.
		FTrajectoryFacingOffsetKeys FacingOffsetKeys;

		// The duration of the section in seconds and whether the section is resized to it.
		double DurationSeconds = 0.0;
		bool bResizesSection = false;
	};
}

/**
 * Turns the character on the spot: it stands where the path actor is and turns through an angle at a constant rate.
 * With the defaults the character turns a quarter turn to the right over the length of the section.
 */
UCLASS(MinimalAPI, DisplayName="Turn In Place")
class UAnimGenOfflineTurnTrajectoryGenerator final : public UAnimGenOfflineTrajectoryGenerator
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

	// Builds the turn from the settings without changing anything, for a section of the given duration in a sequence with the
	// given display rate. Returns false with the reason when the settings give no turn.
	UE_API bool BuildTurn(double SectionDurationSeconds,
	                      FFrameRate DisplayRate,
	                      UE::AnimGenOffline::FTrajectoryTurnOutput& OutTurn,
	                      FString& OutError) const;

	UE_API void SetTurnAngle(double InTurnAngle);
	UE_API double GetTurnAngle() const;

	UE_API void SetMode(EAnimGenOfflineTurnTiming InMode);
	UE_API EAnimGenOfflineTurnTiming GetMode() const;

	UE_API void SetDuration(double InDuration);
	UE_API double GetDuration() const;

	UE_API void SetSnapToFrames(bool bInSnapToFrames);
	UE_API bool GetSnapToFrames() const;

	// How long the character stands before the turn and after it, in seconds.
	UE_API void SetHoldDurations(double InHoldDurationAtStart, double InHoldDurationAtEnd);
	UE_API double GetHoldDurationAtStart() const;
	UE_API double GetHoldDurationAtEnd() const;

	UE_API void SetFacingAngle(double InFacingAngle);
	UE_API double GetFacingAngle() const;

	UE_API void SetStartOffset(const FVector& InStartOffset);
	UE_API const FVector& GetStartOffset() const;

private:
	// The angle the character turns through, clockwise seen from above. 90 is a quarter turn to the right, -90 to the left
	// and 360 a full turn, which is the most.
	UPROPERTY(EditAnywhere, Category = "Turn", meta = (DisplayPriority = "1", ClampMin = "-360.0", ClampMax = "360.0", Units = "degrees"))
	double TurnAngle = 90.0;

	// Degrees the character is turned away from the forward of the path actor before it turns, clockwise seen from above.
	UPROPERTY(EditAnywhere, Category = "Turn", meta = (DisplayPriority = "2", ClampMin = "-360.0", ClampMax = "360.0", Units = "degrees"))
	double FacingAngle = 0.0;

	// Where the character stands, as an offset from the path actor in its own space. Zero stands on the path actor.
	UPROPERTY(EditAnywhere, Category = "Turn", meta = (DisplayPriority = "3", Units = "cm"))
	FVector StartOffset = FVector::ZeroVector;

	// Whether the section keeps its length or is resized to Duration. The turn takes the time the two holds leave.
	UPROPERTY(EditAnywhere, Category = "Timing")
	EAnimGenOfflineTurnTiming Mode = EAnimGenOfflineTurnTiming::SectionLength;

	// How long the section becomes, holds included. Snap To Frames can add less than one frame to it.
	UPROPERTY(EditAnywhere, Category = "Timing",
		meta = (ClampMin = "0.1", ForceUnits = "seconds", EditCondition = "Mode == EAnimGenOfflineTurnTiming::Duration", EditConditionHides))
	double Duration = 3.0;

	// Makes a resized section a whole number of frames long, counted from its start.
	// The character stands still for the part of a frame that adds.
	UPROPERTY(EditAnywhere, Category = "Timing", meta = (EditCondition = "Mode == EAnimGenOfflineTurnTiming::Duration", EditConditionHides))
	bool bSnapToFrames = true;

	// How long the character stands before it turns.
	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ClampMin = "0.0", ForceUnits = "seconds"))
	double HoldDurationAtStart = 0.0;

	// How long the character stands after it turned.
	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ClampMin = "0.0", ForceUnits = "seconds"))
	double HoldDurationAtEnd = 0.0;
};

#undef UE_API
