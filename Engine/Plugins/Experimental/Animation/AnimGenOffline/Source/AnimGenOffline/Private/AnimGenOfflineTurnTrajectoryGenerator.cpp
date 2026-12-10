// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTurnTrajectoryGenerator.h"

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineTrajectoryLimits.h"
#include "CineSplineComponent.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "Sections/MovieScene3DAttachSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineTurnTrajectoryGenerator)

namespace UE::AnimGenOffline::TurnTrajectory
{
	// The range the details panel keeps the facing angle in, in degrees. A value beyond it is refused.
	constexpr double MaxFacingAngleDegrees = 360.0;

	// A resized section that ends less than this fraction of a frame after a whole frame ends on that frame.
	constexpr double FrameSnapTolerance = 1.0e-6;
}

bool UAnimGenOfflineTurnTrajectoryGenerator::GenerateTrajectorySpline(UMovieScene* MovieScene,
                                                                      UCineSplineComponent& SplineComponent,
                                                                      UAnimGenOfflineGeneratorSection& GeneratorSection,
                                                                      UMovieScene3DAttachSection& AttachSection)
{
	using namespace UE::AnimGenOffline;

	if (!MovieScene)
	{
		return false;
	}
	if (!GeneratorSection.HasStartFrame() || !GeneratorSection.HasEndFrame())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. The section has no closed range.", GetClass()->GetName());
		return false;
	}

	// The rail is keyed on the binding of the spline actor, so a spline that is not bound in the sequence cannot be driven.
	const FGuid SplineBinding = FAnimGenOfflineHelpers::FindSplineBinding(MovieScene, SplineComponent);
	if (!SplineBinding.IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. The spline actor is not bound in the sequence.", GetClass()->GetName());
		return false;
	}

	// Everything is built and checked before the first change, so a refused turn leaves the section and the spline as they were.
	FTrajectoryTurnOutput Turn;
	FString Error;
	if (!BuildTurn(FAnimGenOfflineHelpers::GetSectionDurationSeconds(MovieScene, GeneratorSection), MovieScene->GetDisplayRate(), Turn, Error))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. {Reason}.", GetClass()->GetName(), Error);
		return false;
	}
	if (Turn.FacingOffsetKeys.HasTurn() && !CanRailTurn(SplineComponent))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"{Generator} could not generate a trajectory. The spline actor is not a rail of this plugin, so it cannot turn the character on the spot.",
			GetClass()->GetName());
		return false;
	}

	TRange<FFrameNumber> SectionRange = GeneratorSection.GetRange();
	if (Turn.bResizesSection)
	{
		SectionRange = FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, GeneratorSection.GetInclusiveStartFrame(), Turn.DurationSeconds);
	}
	if (!SectionRange.HasLowerBound() || !SectionRange.HasUpperBound() || SectionRange.IsEmpty() || SectionRange.IsDegenerate())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. The section range would be empty.", GetClass()->GetName());
		return false;
	}

	// A locked section refuses its new range. That is found out here, before anything else is written.
	if (Turn.bResizesSection)
	{
		GeneratorSection.SetRange(SectionRange);
		if (GeneratorSection.GetRange() != SectionRange)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. The section could not be resized, it may be locked.",
				GetClass()->GetName());
			return false;
		}
	}
	AttachSection.SetRange(SectionRange);

	// The path is one place: two spline points on it, with the facing the character has before it turns.
	TArray<FTransform> SplinePoints;
	SplinePoints.Init(FTransform(FRotator(0.0, FacingAngle, 0.0), StartOffset), 2);
	CreateTrajectorySpline(SplineComponent, SplinePoints, ESplinePointType::Linear);

	// The rail stays at the start of its spline for the whole section. The turn is in the yaw the rail adds over time.
	const double RailKeyTimes[] = {0.0, Turn.DurationSeconds};
	const float RailKeyPositions[] = {0.0f, 0.0f};
	if (!CreateSplinePositionKeyframes(MovieScene, SectionRange, SplineComponent, RailKeyTimes, RailKeyPositions))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "{Generator} failed to key the rail position.", GetClass()->GetName());
		return false;
	}
	const bool bHasTurn = Turn.FacingOffsetKeys.HasTurn();
	if (!CreateFacingOffsetKeyframes(MovieScene, SectionRange, SplineComponent,
		bHasTurn ? TConstArrayView<double>(Turn.FacingOffsetKeys.TimesInSeconds) : TConstArrayView<double>(),
		bHasTurn ? TConstArrayView<float>(Turn.FacingOffsetKeys.YawOffsets) : TConstArrayView<float>()))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "{Generator} failed to key the turn.", GetClass()->GetName());
		return false;
	}
	return true;
}

bool UAnimGenOfflineTurnTrajectoryGenerator::CheckLimits(double SectionDurationSeconds, FString& OutReason) const
{
	// The duration of the section decides whether the settings make a turn. The frame rate only rounds the new end of the section.
	UE::AnimGenOffline::FTrajectoryTurnOutput Turn;
	return BuildTurn(SectionDurationSeconds, FFrameRate(30, 1), Turn, OutReason);
}

bool UAnimGenOfflineTurnTrajectoryGenerator::BuildTurn(double SectionDurationSeconds,
                                                       FFrameRate DisplayRate,
                                                       UE::AnimGenOffline::FTrajectoryTurnOutput& OutTurn,
                                                       FString& OutError) const
{
	using namespace UE::AnimGenOffline;

	OutTurn = FTrajectoryTurnOutput();

	if (!FMath::IsFinite(FacingAngle) || FMath::Abs(FacingAngle) > TurnTrajectory::MaxFacingAngleDegrees)
	{
		OutError = FString::Printf(TEXT("FacingAngle must be a number between -%.0f and %.0f degrees"),
			TurnTrajectory::MaxFacingAngleDegrees, TurnTrajectory::MaxFacingAngleDegrees);
		return false;
	}
	if (StartOffset.ContainsNaN() || StartOffset.GetAbsMax() > MaxTrajectoryCoordinate)
	{
		OutError = FString::Printf(TEXT("StartOffset is not a usable location. Every coordinate must be a number between -%.0f and %.0f cm"),
			MaxTrajectoryCoordinate, MaxTrajectoryCoordinate);
		return false;
	}
	if (!FMath::IsFinite(HoldDurationAtStart) || !FMath::IsFinite(HoldDurationAtEnd) || HoldDurationAtStart < 0.0 || HoldDurationAtEnd < 0.0)
	{
		OutError = TEXT("HoldDurationAtStart and HoldDurationAtEnd must be numbers of seconds that are not negative");
		return false;
	}

	// The section keeps its length or takes Duration. The turn has what the two holds leave of that.
	const bool bResizesSection = Mode == EAnimGenOfflineTurnTiming::Duration;
	double DurationSeconds = bResizesSection ? Duration : SectionDurationSeconds;
	if (!FMath::IsFinite(DurationSeconds) || DurationSeconds <= UE_DOUBLE_KINDA_SMALL_NUMBER || DurationSeconds > MaxTrajectoryDurationSeconds)
	{
		OutError = bResizesSection
			? FString::Printf(TEXT("Duration must be above zero and at most %.0f seconds"), MaxTrajectoryDurationSeconds)
			: FString::Printf(TEXT("The section has to be longer than nothing and at most %.0f seconds long to turn in"), MaxTrajectoryDurationSeconds);
		return false;
	}
	const double TurnDuration = DurationSeconds - HoldDurationAtStart - HoldDurationAtEnd;
	if (TurnAngle != 0.0 && TurnDuration <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		OutError = FString::Printf(
			TEXT("HoldDurationAtStart and HoldDurationAtEnd take %.3f seconds, which leaves no time to turn in a duration of %.3f seconds. Shorten the holds or use a longer duration"),
			HoldDurationAtStart + HoldDurationAtEnd, DurationSeconds);
		return false;
	}
	if (!CheckTurn(TurnAngle, TurnDuration, TEXT("TurnAngle"), TEXT("duration without the holds"), OutError))
	{
		return false;
	}

	// A resized section is a whole number of frames long. The character stands for the part of a frame that adds.
	const double TurnEndTime = HoldDurationAtStart + FMath::Max(TurnDuration, 0.0);
	const double FramesPerSecond = DisplayRate.AsDecimal();
	if (bResizesSection && bSnapToFrames && FramesPerSecond > 0.0)
	{
		const double SnappedDuration = FMath::CeilToDouble(DurationSeconds * FramesPerSecond - TurnTrajectory::FrameSnapTolerance) / FramesPerSecond;
		DurationSeconds = FMath::Max(SnappedDuration, DurationSeconds);
	}

	// The offset is zero until the turn starts, grows evenly to the angle and keeps it to the end of the section.
	OutTurn.FacingOffsetKeys.AddKey(0.0, 0.0);
	OutTurn.FacingOffsetKeys.AddKey(HoldDurationAtStart, 0.0);
	OutTurn.FacingOffsetKeys.AddKey(TurnEndTime, TurnAngle);
	OutTurn.FacingOffsetKeys.AddKey(DurationSeconds, TurnAngle);
	OutTurn.DurationSeconds = DurationSeconds;
	OutTurn.bResizesSection = bResizesSection;
	return true;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetTurnAngle(double InTurnAngle)
{
	TurnAngle = InTurnAngle;
}

double UAnimGenOfflineTurnTrajectoryGenerator::GetTurnAngle() const
{
	return TurnAngle;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetMode(EAnimGenOfflineTurnTiming InMode)
{
	Mode = InMode;
}

EAnimGenOfflineTurnTiming UAnimGenOfflineTurnTrajectoryGenerator::GetMode() const
{
	return Mode;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetDuration(double InDuration)
{
	Duration = InDuration;
}

double UAnimGenOfflineTurnTrajectoryGenerator::GetDuration() const
{
	return Duration;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetSnapToFrames(bool bInSnapToFrames)
{
	bSnapToFrames = bInSnapToFrames;
}

bool UAnimGenOfflineTurnTrajectoryGenerator::GetSnapToFrames() const
{
	return bSnapToFrames;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetHoldDurations(double InHoldDurationAtStart, double InHoldDurationAtEnd)
{
	HoldDurationAtStart = InHoldDurationAtStart;
	HoldDurationAtEnd = InHoldDurationAtEnd;
}

double UAnimGenOfflineTurnTrajectoryGenerator::GetHoldDurationAtStart() const
{
	return HoldDurationAtStart;
}

double UAnimGenOfflineTurnTrajectoryGenerator::GetHoldDurationAtEnd() const
{
	return HoldDurationAtEnd;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetFacingAngle(double InFacingAngle)
{
	FacingAngle = InFacingAngle;
}

double UAnimGenOfflineTurnTrajectoryGenerator::GetFacingAngle() const
{
	return FacingAngle;
}

void UAnimGenOfflineTurnTrajectoryGenerator::SetStartOffset(const FVector& InStartOffset)
{
	StartOffset = InStartOffset;
}

const FVector& UAnimGenOfflineTurnTrajectoryGenerator::GetStartOffset() const
{
	return StartOffset;
}
