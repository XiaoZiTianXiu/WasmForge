// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineProceduralTrajectoryGenerator.h"

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTrajectoryLimits.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CineSplineComponent.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Tracks/MovieSceneFloatTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineProceduralTrajectoryGenerator)

namespace UE::AnimGenOffline::ProceduralTrajectory
{
	// The largest turn of the facing between two neighboring spline points, in degrees. The spline turns the short way around
	// between two points, so a step has to stay well below half a turn.
	constexpr double MaxFacingStepDegrees = 90.0;

	// The ranges the details panel keeps the angles in, in degrees. A value beyond them is refused.
	constexpr double MaxAngleDegrees = 360.0;
	constexpr double MaxEndFacingAngleDegrees = 3600.0;

	// A resized section that ends less than this fraction of a frame after a whole frame ends on that frame.
	constexpr double FrameSnapTolerance = 1.0e-6;

	// The angle of a direction preset in degrees, clockwise from forward seen from above.
	double GetDirectionAngle(EAnimGenOfflineTrajectoryDirection Direction)
	{
		switch (Direction)
		{
		case EAnimGenOfflineTrajectoryDirection::ForwardRight:
			return 45.0;
		case EAnimGenOfflineTrajectoryDirection::Right:
			return 90.0;
		case EAnimGenOfflineTrajectoryDirection::BackwardRight:
			return 135.0;
		case EAnimGenOfflineTrajectoryDirection::Backward:
			return 180.0;
		case EAnimGenOfflineTrajectoryDirection::BackwardLeft:
			return -135.0;
		case EAnimGenOfflineTrajectoryDirection::Left:
			return -90.0;
		case EAnimGenOfflineTrajectoryDirection::ForwardLeft:
			return -45.0;
		default:
			return 0.0;
		}
	}

	// What a build needs to know about a section. The model faces along an actor axis, so every direction relative to the
	// character is measured against the yaw of that axis.
	FTrajectoryBuildInput MakeBuildInput(const UMovieScene& MovieScene, const UAnimGenOfflineGeneratorSection& Section, double PathActorWorldYaw)
	{
		const UAnimGenOfflinePoseGenerator* PoseGenerator = Section.GetPoseGenerator();
		const FVector FacingAxis = PoseGenerator ? PoseGenerator->GetModelFacingAxis() : FVector::YAxisVector;
		FTrajectoryBuildInput Input;
		Input.SectionDurationSeconds = FAnimGenOfflineHelpers::GetSectionDurationSeconds(&MovieScene, Section);
		Input.DisplayRate = MovieScene.GetDisplayRate();
		Input.FacingAxisYaw = FMath::RadiansToDegrees(FMath::Atan2(FacingAxis.Y, FacingAxis.X));
		Input.PathActorWorldYaw = PathActorWorldYaw;
		return Input;
	}

	// The channel that keys the rail position of the spline binding over the given range, or null when the rail has none.
	FMovieSceneFloatChannel* FindRailPositionChannel(const UMovieScene* MovieScene, const FGuid& SplineBinding, const TRange<FFrameNumber>& Range)
	{
		const UMovieSceneFloatTrack* FloatTrack = FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, SplineBinding, TEXT("CurrentPositionOnRail"));
		if (!FloatTrack)
		{
			return nullptr;
		}
		UMovieSceneFloatSection* FloatSection = Cast<UMovieSceneFloatSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FloatTrack, Range.GetLowerBoundValue()));
		if (!FloatSection)
		{
			return nullptr;
		}
		return FloatSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
	}
}

bool UAnimGenOfflineProceduralTrajectoryGenerator::GenerateTrajectorySpline(UMovieScene* MovieScene,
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

	// The rail position is keyed on the binding of the spline actor, so a spline that is not bound in the sequence cannot be driven.
	const FGuid SplineBinding = FAnimGenOfflineHelpers::FindSplineBinding(MovieScene, SplineComponent);
	if (!SplineBinding.IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. The spline actor is not bound in the sequence.", GetClass()->GetName());
		return false;
	}

	// Everything is built and checked before the first change, so a refused trajectory leaves the section and the spline as they were.
	const double PathActorWorldYaw = SplineComponent.GetComponentTransform().Rotator().Yaw;
	const FTrajectoryBuildInput Input = ProceduralTrajectory::MakeBuildInput(*MovieScene, GeneratorSection, PathActorWorldYaw);
	FTrajectoryBuildOutput Trajectory;
	FString Error;
	if (!BuildTrajectory(Input, Trajectory, Error))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. {Reason}.", GetClass()->GetName(), Error);
		return false;
	}

	const bool bHasTurn = Trajectory.FacingOffsetKeys.HasTurn();
	if (bHasTurn && !CanRailTurn(SplineComponent))
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"{Generator} could not generate a trajectory. The spline actor is not a rail of this plugin, so it cannot turn the character on the spot.",
			GetClass()->GetName());
		return false;
	}

	TRange<FFrameNumber> SectionRange = GeneratorSection.GetRange();
	if (Trajectory.bResizesSection)
	{
		SectionRange = FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, GeneratorSection.GetInclusiveStartFrame(), Trajectory.DurationSeconds);
	}
	if (!SectionRange.HasLowerBound() || !SectionRange.HasUpperBound() || SectionRange.IsEmpty() || SectionRange.IsDegenerate())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "{Generator} could not generate a trajectory. The section range would be empty.", GetClass()->GetName());
		return false;
	}

	// A locked section refuses its new range. That is found out here, before anything else is written.
	if (Trajectory.bResizesSection)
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
	CreateTrajectorySpline(SplineComponent, Trajectory.SplinePoints, ESplinePointType::Linear);

	// The start to end keys set up the rail position track and its section. Their keys are then replaced by the speed profile.
	if (!CreateSplineOffsetKeyframes(MovieScene, SectionRange, SplineComponent))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "{Generator} failed to create the rail position track.", GetClass()->GetName());
		return false;
	}
	FMovieSceneFloatChannel* RailChannel = ProceduralTrajectory::FindRailPositionChannel(MovieScene, SplineBinding, SectionRange);
	if (!RailChannel || !Trajectory.SpeedProfile.WriteRailKeys(*RailChannel, SectionRange.GetLowerBoundValue(), SectionRange.GetUpperBoundValue(),
		MovieScene->GetTickResolution()))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "{Generator} failed to key the rail position.", GetClass()->GetName());
		return false;
	}
	if (!CreateFacingOffsetKeyframes(MovieScene, SectionRange, SplineComponent,
		bHasTurn ? TConstArrayView<double>(Trajectory.FacingOffsetKeys.TimesInSeconds) : TConstArrayView<double>(),
		bHasTurn ? TConstArrayView<float>(Trajectory.FacingOffsetKeys.YawOffsets) : TConstArrayView<float>()))
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "{Generator} failed to key the turn.", GetClass()->GetName());
		return false;
	}
	for (const FString& Note : Trajectory.Notes)
	{
		UE_LOGFMT(LogAnimGenOffline, Display, "{Generator}: {Note}.", GetClass()->GetName(), Note);
	}
	return true;
}

bool UAnimGenOfflineProceduralTrajectoryGenerator::CheckLimits(double SectionDurationSeconds, FString& OutReason) const
{
	using namespace UE::AnimGenOffline;

	// The duration of the section decides whether the settings make a path. The frame rate, the facing axis and the yaw of
	// the path actor shape that path, and a path that only fails with them is refused when it is generated.
	FTrajectoryBuildInput Input;
	Input.SectionDurationSeconds = SectionDurationSeconds;
	FTrajectoryBuildOutput Trajectory;
	return BuildTrajectory(Input, Trajectory, OutReason);
}

bool UAnimGenOfflineProceduralTrajectoryGenerator::BuildTrajectory(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
                                                                   UE::AnimGenOffline::FTrajectoryBuildOutput& OutTrajectory,
                                                                   FString& OutError) const
{
	using namespace UE::AnimGenOffline;

	OutTrajectory = FTrajectoryBuildOutput();

	if (!FMath::IsFinite(Input.FacingAxisYaw) || !FMath::IsFinite(Input.PathActorWorldYaw))
	{
		OutError = TEXT("The facing axis of the model and the rotation of the path actor must be numbers");
		return false;
	}
	if (!FMath::IsFinite(DirectionAngleOffset) || !FMath::IsFinite(FacingAngle) || !FMath::IsFinite(EndFacingAngle)
		|| FMath::Abs(DirectionAngleOffset) > ProceduralTrajectory::MaxAngleDegrees || FMath::Abs(FacingAngle) > ProceduralTrajectory::MaxAngleDegrees
		|| FMath::Abs(EndFacingAngle) > ProceduralTrajectory::MaxEndFacingAngleDegrees)
	{
		OutError = FString::Printf(
			TEXT("DirectionAngleOffset and FacingAngle must be numbers between -%.0f and %.0f degrees, EndFacingAngle between -%.0f and %.0f"),
			ProceduralTrajectory::MaxAngleDegrees, ProceduralTrajectory::MaxAngleDegrees,
			ProceduralTrajectory::MaxEndFacingAngleDegrees, ProceduralTrajectory::MaxEndFacingAngleDegrees);
		return false;
	}
	if (StartOffset.ContainsNaN() || StartOffset.GetAbsMax() > MaxTrajectoryCoordinate)
	{
		OutError = FString::Printf(TEXT("StartOffset is not a usable location. Every coordinate must be a number between -%.0f and %.0f cm"),
			MaxTrajectoryCoordinate, MaxTrajectoryCoordinate);
		return false;
	}
	const bool bFacesCenter = Facing == EAnimGenOfflineTrajectoryFacing::TowardCenter || Facing == EAnimGenOfflineTrajectoryFacing::AwayFromCenter;
	if (bFacesCenter && !HasCenter())
	{
		OutError = TEXT("Facing cannot be TowardCenter or AwayFromCenter, because this path has no center. Use AlongPath, Character or World");
		return false;
	}

	// The mode names the two given values. The path length comes from the shape unless the speed and the duration decide it.
	const bool bKeepsSectionLength = Mode == EAnimGenOfflineTrajectoryMode::SectionLength || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength;
	const bool bSolvesSpeed = Mode == EAnimGenOfflineTrajectoryMode::DistanceAndDuration || Mode == EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength;
	const bool bSolvesDistance = Mode == EAnimGenOfflineTrajectoryMode::Duration || Mode == EAnimGenOfflineTrajectoryMode::SectionLength;
	const ETrajectorySpeedSolve Solve = bSolvesSpeed
		? ETrajectorySpeedSolve::Speed
		: (bSolvesDistance ? ETrajectorySpeedSolve::Distance : ETrajectorySpeedSolve::Duration);
	double RequestedPathLength = 0.0;
	if (!bSolvesDistance && !TryGetRequestedPathLength(RequestedPathLength, OutError))
	{
		return false;
	}
	if (bKeepsSectionLength && !(Input.SectionDurationSeconds > UE_DOUBLE_KINDA_SMALL_NUMBER))
	{
		OutError = TEXT("The section has no length to fit the path into");
		return false;
	}
	const double GivenDuration = Solve == ETrajectorySpeedSolve::Duration ? 0.0 : (bKeepsSectionLength ? Input.SectionDurationSeconds : Duration);

	// A turn on the spot is standing time: the one at the start follows the hold at the start, the one at the end comes
	// before the hold at the end. The speed profile is solved with both added to its holds.
	if (!CheckTurn(TurnAngleAtStart, TurnDurationAtStart, TEXT("TurnAngleAtStart"), TEXT("TurnDurationAtStart"), OutError)
		|| !CheckTurn(TurnAngleAtEnd, TurnDurationAtEnd, TEXT("TurnAngleAtEnd"), TEXT("TurnDurationAtEnd"), OutError))
	{
		return false;
	}
	const double StartTurnDuration = GetTurnStandingTime(TurnAngleAtStart, TurnDurationAtStart);
	const double EndTurnDuration = GetTurnStandingTime(TurnAngleAtEnd, TurnDurationAtEnd);
	FAnimGenOfflineTrajectorySpeedProfile StandingProfile = SpeedProfile;
	StandingProfile.HoldDurationAtStart += StartTurnDuration;
	StandingProfile.HoldDurationAtEnd += EndTurnDuration;

	// The solver sees the turns as holds, so turns that leave no time to move are named here.
	const double StandingTime = StandingProfile.HoldDurationAtStart + StandingProfile.HoldDurationAtEnd;
	if (Solve != ETrajectorySpeedSolve::Duration && (StartTurnDuration > 0.0 || EndTurnDuration > 0.0)
		&& GivenDuration - StandingTime <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		OutError = FString::Printf(
			TEXT("The holds and the turns on the spot take %.3f seconds, which leaves no time to move in a duration of %.3f seconds. Shorten the holds or the turn durations, or use a longer duration"),
			StandingTime, GivenDuration);
		return false;
	}
	FSolvedTrajectorySpeedProfile Profile;
	if (!SolveTrajectorySpeedProfile(StandingProfile, Solve, RequestedPathLength, GivenDuration, Profile, OutError))
	{
		return false;
	}

	// A resized section is a whole number of frames long. The character stands still for the part of a frame that adds,
	// so the speeds and the distance stay as solved.
	double DurationSeconds = bKeepsSectionLength ? Input.SectionDurationSeconds : Profile.GetDuration();
	const double FramesPerSecond = Input.DisplayRate.AsDecimal();
	if (!bKeepsSectionLength && bSnapToFrames && FramesPerSecond > 0.0)
	{
		const double SnappedDuration = FMath::CeilToDouble(DurationSeconds * FramesPerSecond - ProceduralTrajectory::FrameSnapTolerance) / FramesPerSecond;
		if (SnappedDuration > DurationSeconds)
		{
			Profile.Phases[FSolvedTrajectorySpeedProfile::HoldAtEndPhase].Duration += SnappedDuration - DurationSeconds;
			DurationSeconds = SnappedDuration;
		}
	}
	if (DurationSeconds > MaxTrajectoryDurationSeconds)
	{
		OutError = FString::Printf(TEXT("The path takes %.1f seconds. A path may take at most %.0f seconds"), DurationSeconds, MaxTrajectoryDurationSeconds);
		return false;
	}

	const double PathLength = bSolvesDistance ? Profile.GetDistance() : RequestedPathLength;
	if (!BuildSplinePoints(Input, PathLength, OutTrajectory, OutError))
	{
		OutTrajectory = FTrajectoryBuildOutput();
		return false;
	}
	if (OutTrajectory.SplinePoints.Num() < 2)
	{
		OutTrajectory = FTrajectoryBuildOutput();
		OutError = TEXT("The path has fewer than two points");
		return false;
	}
	for (const FTransform& SplinePoint : OutTrajectory.SplinePoints)
	{
		if (SplinePoint.GetLocation().ContainsNaN() || SplinePoint.GetLocation().GetAbsMax() > MaxTrajectoryCoordinate)
		{
			OutTrajectory = FTrajectoryBuildOutput();
			OutError = FString::Printf(
				TEXT("The path leaves the area a path may cover, which is %.0f cm from the path actor on every axis. Use a smaller StartOffset or a shorter path"),
				MaxTrajectoryCoordinate);
			return false;
		}
	}

	// A value that is set and has no effect on this path is named, so a path that ignores a value is not taken for one that used it.
	const bool bRampsByTime = SpeedProfile.RampUnit == EAnimGenOfflineTrajectoryRampUnit::Time;
	const bool bHasAcceleration = bRampsByTime ? SpeedProfile.AccelerationDuration > 0.0 : SpeedProfile.AccelerationDistance > 0.0;
	const bool bHasDeceleration = bRampsByTime ? SpeedProfile.DecelerationDuration > 0.0 : SpeedProfile.DecelerationDistance > 0.0;
	if (bRampsByTime && (SpeedProfile.AccelerationDistance > 0.0 || SpeedProfile.DecelerationDistance > 0.0))
	{
		OutTrajectory.Notes.Add(TEXT("AccelerationDistance and DecelerationDistance are not used while RampUnit is Time"));
	}
	if (!bRampsByTime && (SpeedProfile.AccelerationDuration > 0.0 || SpeedProfile.DecelerationDuration > 0.0))
	{
		OutTrajectory.Notes.Add(TEXT("AccelerationDuration and DecelerationDuration are not used while RampUnit is Distance"));
	}
	if (!bHasAcceleration && SpeedProfile.StartSpeed > 0.0)
	{
		OutTrajectory.Notes.Add(TEXT("StartSpeed is not used, because there is no speed up. The path starts at Speed"));
	}
	if (!bHasDeceleration && SpeedProfile.EndSpeed > 0.0)
	{
		OutTrajectory.Notes.Add(TEXT("EndSpeed is not used, because there is no slow down. The path ends at Speed"));
	}
	if (Profile.bRampsShortened)
	{
		OutTrajectory.Notes.Add(TEXT("The speed up and the slow down were shortened to fit the path"));
	}

	// The yaw the rail adds over time. The character moves between the standing time at the start and the standing time
	// at the end, which is where a turn by time takes place.
	const double MoveStartTime = Profile.Phases[FSolvedTrajectorySpeedProfile::HoldAtStartPhase].Duration;
	const double MoveDuration = Profile.Phases[FSolvedTrajectorySpeedProfile::AccelerationPhase].Duration
		+ Profile.Phases[FSolvedTrajectorySpeedProfile::CruisePhase].Duration + Profile.Phases[FSolvedTrajectorySpeedProfile::DecelerationPhase].Duration;
	const double MoveEndTime = MoveStartTime + MoveDuration;
	const double TimedTurnAngle = bTurnAlongPath && TurnBasis == EAnimGenOfflineTrajectoryTurnBasis::Time ? EndFacingAngle - FacingAngle : 0.0;
	if (FMath::Abs(TimedTurnAngle) > MaxTrajectoryTurnRate * MoveDuration * (1.0 + UE_DOUBLE_SMALL_NUMBER))
	{
		OutTrajectory = FTrajectoryBuildOutput();
		OutError = FString::Printf(
			TEXT("The turn from FacingAngle to EndFacingAngle is %.1f degrees in the %.3f seconds the character moves. A turn may be at most %.0f degrees per second, so use a smaller turn or the TurnBasis Distance"),
			TimedTurnAngle, MoveDuration, MaxTrajectoryTurnRate);
		return false;
	}
	if (TurnAngleAtStart != 0.0 || TurnAngleAtEnd != 0.0 || TimedTurnAngle != 0.0)
	{
		OutTrajectory.FacingOffsetKeys.AddKey(0.0, -TurnAngleAtStart);
		OutTrajectory.FacingOffsetKeys.AddKey(FMath::Max(MoveStartTime - StartTurnDuration, 0.0), -TurnAngleAtStart);
		OutTrajectory.FacingOffsetKeys.AddKey(MoveStartTime, 0.0);
		OutTrajectory.FacingOffsetKeys.AddKey(MoveEndTime, TimedTurnAngle);
		OutTrajectory.FacingOffsetKeys.AddKey(MoveEndTime + EndTurnDuration, TimedTurnAngle + TurnAngleAtEnd);
		OutTrajectory.FacingOffsetKeys.AddKey(DurationSeconds, TimedTurnAngle + TurnAngleAtEnd);
	}

	OutTrajectory.SpeedProfile = Profile;
	OutTrajectory.PathLength = PathLength;
	OutTrajectory.DurationSeconds = DurationSeconds;
	OutTrajectory.bResizesSection = !bKeepsSectionLength;
	return true;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::CalcStartTravelYaw(const UE::AnimGenOffline::FTrajectoryBuildInput& Input) const
{
	const double DirectionAngle = UE::AnimGenOffline::ProceduralTrajectory::GetDirectionAngle(Direction) + DirectionAngleOffset;
	return DirectionSpace == EAnimGenOfflineTrajectorySpace::World
		? DirectionAngle - Input.PathActorWorldYaw
		: Input.FacingAxisYaw + DirectionAngle;
}

TArray<FString> UAnimGenOfflineProceduralTrajectoryGenerator::GetRestrictedFacingValues() const
{
	TArray<FString> RestrictedValues;
	if (!HasCenter())
	{
		RestrictedValues.Add(TEXT("TowardCenter"));
		RestrictedValues.Add(TEXT("AwayFromCenter"));
	}
	return RestrictedValues;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetDirection(EAnimGenOfflineTrajectoryDirection InDirection,
                                                                double InDirectionAngleOffset,
                                                                EAnimGenOfflineTrajectorySpace InDirectionSpace)
{
	Direction = InDirection;
	DirectionAngleOffset = InDirectionAngleOffset;
	DirectionSpace = InDirectionSpace;
}

EAnimGenOfflineTrajectoryDirection UAnimGenOfflineProceduralTrajectoryGenerator::GetDirection() const
{
	return Direction;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetDirectionAngleOffset() const
{
	return DirectionAngleOffset;
}

EAnimGenOfflineTrajectorySpace UAnimGenOfflineProceduralTrajectoryGenerator::GetDirectionSpace() const
{
	return DirectionSpace;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetStartOffset(const FVector& InStartOffset)
{
	StartOffset = InStartOffset;
}

const FVector& UAnimGenOfflineProceduralTrajectoryGenerator::GetStartOffset() const
{
	return StartOffset;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetMode(EAnimGenOfflineTrajectoryMode InMode)
{
	Mode = InMode;
}

EAnimGenOfflineTrajectoryMode UAnimGenOfflineProceduralTrajectoryGenerator::GetMode() const
{
	return Mode;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetDuration(double InDuration)
{
	Duration = InDuration;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetDuration() const
{
	return Duration;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetSnapToFrames(bool bInSnapToFrames)
{
	bSnapToFrames = bInSnapToFrames;
}

bool UAnimGenOfflineProceduralTrajectoryGenerator::GetSnapToFrames() const
{
	return bSnapToFrames;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetSpeedProfile(const FAnimGenOfflineTrajectorySpeedProfile& InSpeedProfile)
{
	SpeedProfile = InSpeedProfile;
}

const FAnimGenOfflineTrajectorySpeedProfile& UAnimGenOfflineProceduralTrajectoryGenerator::GetSpeedProfile() const
{
	return SpeedProfile;
}

FAnimGenOfflineTrajectorySpeedProfile& UAnimGenOfflineProceduralTrajectoryGenerator::GetSpeedProfile()
{
	return SpeedProfile;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetFacing(EAnimGenOfflineTrajectoryFacing InFacing, double InFacingAngle)
{
	Facing = InFacing;
	FacingAngle = InFacingAngle;
}

EAnimGenOfflineTrajectoryFacing UAnimGenOfflineProceduralTrajectoryGenerator::GetFacing() const
{
	return Facing;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetFacingAngle() const
{
	return FacingAngle;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetTurnAlongPath(bool bInTurnAlongPath, double InEndFacingAngle)
{
	bTurnAlongPath = bInTurnAlongPath;
	EndFacingAngle = InEndFacingAngle;
}

bool UAnimGenOfflineProceduralTrajectoryGenerator::GetTurnAlongPath() const
{
	return bTurnAlongPath;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetEndFacingAngle() const
{
	return EndFacingAngle;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetTurnBasis(EAnimGenOfflineTrajectoryTurnBasis InTurnBasis)
{
	TurnBasis = InTurnBasis;
}

EAnimGenOfflineTrajectoryTurnBasis UAnimGenOfflineProceduralTrajectoryGenerator::GetTurnBasis() const
{
	return TurnBasis;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetTurnAtStart(double InTurnAngle, double InTurnDuration)
{
	TurnAngleAtStart = InTurnAngle;
	TurnDurationAtStart = InTurnDuration;
}

void UAnimGenOfflineProceduralTrajectoryGenerator::SetTurnAtEnd(double InTurnAngle, double InTurnDuration)
{
	TurnAngleAtEnd = InTurnAngle;
	TurnDurationAtEnd = InTurnDuration;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetTurnAngleAtStart() const
{
	return TurnAngleAtStart;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetTurnDurationAtStart() const
{
	return TurnDurationAtStart;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetTurnAngleAtEnd() const
{
	return TurnAngleAtEnd;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::GetTurnDurationAtEnd() const
{
	return TurnDurationAtEnd;
}

bool UAnimGenOfflineProceduralTrajectoryGenerator::HasCenter() const
{
	return false;
}

double UAnimGenOfflineProceduralTrajectoryGenerator::CalcPointYaw(const UE::AnimGenOffline::FTrajectoryBuildInput& Input,
                                                                  double TravelYaw,
                                                                  double CenterYaw,
                                                                  double PathAlpha) const
{
	// A turn that is spread over time is in the yaw the rail adds over time, so the points carry the facing angle alone then.
	const bool bTurnsByDistance = bTurnAlongPath && TurnBasis == EAnimGenOfflineTrajectoryTurnBasis::Distance;
	const double Angle = bTurnsByDistance ? FMath::Lerp(FacingAngle, EndFacingAngle, FMath::Clamp(PathAlpha, 0.0, 1.0)) : FacingAngle;
	double FacingYaw = Input.FacingAxisYaw + Angle;
	switch (Facing)
	{
	case EAnimGenOfflineTrajectoryFacing::AlongPath:
		FacingYaw = TravelYaw + Angle;
		break;
	case EAnimGenOfflineTrajectoryFacing::World:
		FacingYaw = Angle - Input.PathActorWorldYaw;
		break;
	case EAnimGenOfflineTrajectoryFacing::TowardCenter:
		FacingYaw = CenterYaw + Angle;
		break;
	case EAnimGenOfflineTrajectoryFacing::AwayFromCenter:
		FacingYaw = CenterYaw + 180.0 + Angle;
		break;
	default:
		break;
	}

	// The rail turns the actor, and the model faces along its facing axis on that actor.
	return FRotator::NormalizeAxis(FacingYaw - Input.FacingAxisYaw);
}

int32 UAnimGenOfflineProceduralTrajectoryGenerator::CalcNumFacingSegments() const
{
	if (!bTurnAlongPath || TurnBasis != EAnimGenOfflineTrajectoryTurnBasis::Distance)
	{
		return 1;
	}

	// BuildTrajectory keeps both angles in their ranges, so the turn is a few thousand degrees at most.
	const double TurnDegrees = FMath::Abs(EndFacingAngle - FacingAngle);
	return FMath::Max(FMath::CeilToInt32(TurnDegrees / UE::AnimGenOffline::ProceduralTrajectory::MaxFacingStepDegrees), 1);
}
