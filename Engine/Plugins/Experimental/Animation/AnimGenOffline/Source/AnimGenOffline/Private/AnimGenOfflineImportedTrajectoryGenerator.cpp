// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineImportedTrajectoryGenerator.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineSplineHelpers.h"
#include "AnimGenOfflineTrajectoryTurn.h"
#include "Animation/AnimSequence.h"
#include "CineSplineComponent.h"
#include "Math/Rotator.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "Sections/MovieScene3DAttachSection.h"

namespace UE::AnimGenOffline::ImportedTrajectory
{
	// The point type of an imported path. Linear points make the spline the line through the kept root samples, on which
	// the rail is exactly at the distance it is keyed to. Curve points need more table steps per segment for that.
	constexpr ESplinePointType::Type PathPointType = ESplinePointType::Linear;

	// A rail position key is left out when the line between its neighbors puts the character within this distance of it, in cm.
	// The rail position is a float, so on a path of more than 170 m one step of it is larger than this.
	constexpr double RailKeyTolerance = 0.001;

	// A root that travels less than this between its kept samples, in cm, counts as a root that stays in one place.
	constexpr double StandingRootTolerance = 0.01;

	// Kept root samples closer than this, in cm, lie at one place. The yaw the rail adds is keyed to at least this many degrees.
	constexpr double SamePlaceTolerance = UE_DOUBLE_KINDA_SMALL_NUMBER;
	constexpr double MinFacingOffsetTolerance = 0.01;
}

bool UAnimGenOfflineImportedTrajectoryGenerator::GenerateTrajectorySpline(UMovieScene* MovieScene,
                                                                          UCineSplineComponent& SplineComponent,
                                                                          UAnimGenOfflineGeneratorSection& GeneratorSection,
                                                                          UMovieScene3DAttachSection& AttachSection)
{
	using namespace UE::AnimGenOffline;

	if (!MovieScene)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflineImportedTrajectoryGenerator needs a movie scene to generate a trajectory.");
		return false;
	}

	// Try to load the referenced anim sequence.
	UAnimSequence* SourceAnimSequence = AnimSequence.LoadSynchronous();
	if (!SourceAnimSequence)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflineImportedTrajectoryGenerator failed to load animation sequence {AnimSequence}",
			AnimSequence.ToSoftObjectPath().ToString());
		return false;
	}
	SourceAnimSequence->WaitOnExistingCompression();

	// Sample the root transforms in the source animation sequence.
	TArray<FTransform> SampledTransforms;
	double SampleSpacing = 0.0;
	double Duration = 0.0;
	constexpr double MaxDuration = -1.0; // -1 will make it imports the full anim.
	if (!SampleRootTransforms(*SourceAnimSequence, SampledTransforms, MaxDuration, SampleSpacing, Duration))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineImportedTrajectoryGenerator failed to extract root trajectory from animation sequence {AnimSequence}",
			AnimSequence.ToSoftObjectPath().ToString());
		return false;
	}

	// What cannot become a path is found out here, before the section or the spline is changed.
	const int32 NumSamples = SampledTransforms.Num();
	const int32 DurationInTicks = MovieScene->GetTickResolution().AsFrameTime(Duration).FloorToFrame().Value;
	const TCHAR* Obstacle = nullptr;
	if (NumSamples < 2 || DurationInTicks <= 0)
	{
		Obstacle = TEXT("The animation is too short to make a path");
	}
	else if (!GeneratorSection.HasStartFrame())
	{
		Obstacle = TEXT("The section has no start");
	}
	else if (!FAnimGenOfflineHelpers::FindSplineBinding(MovieScene, SplineComponent).IsValid())
	{
		Obstacle = TEXT("The spline actor is not bound in the sequence");
	}
	else if (SplineComponent.IsClosedLoop())
	{
		Obstacle = TEXT("The spline is a closed loop and an imported path needs an open spline");
	}

	// The reduction drops samples, so where the root is at each sample is taken before it.
	TArray<FVector> SampleLocations;
	TArray<double> SampleYaws;
	SampleLocations.SetNumUninitialized(NumSamples);
	SampleYaws.SetNumUninitialized(NumSamples);
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		SampleLocations[SampleIndex] = SampledTransforms[SampleIndex].GetLocation();
		SampleYaws[SampleIndex] = SampledTransforms[SampleIndex].Rotator().Yaw;
		if (!Obstacle && SampleLocations[SampleIndex].ContainsNaN())
		{
			Obstacle = TEXT("The root of the animation has a location that is not a number");
		}
	}
	if (Obstacle)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflineImportedTrajectoryGenerator cannot make a path from anim sequence {AnimSequence}. {Reason}.",
			AnimSequence.ToSoftObjectPath().ToString(), FString(Obstacle));
		return false;
	}

	// Make the size of our generator section the same as the transform section. A locked section refuses its new range,
	// which is found out here, before anything else is written.
	const FFrameNumber StartTick = GeneratorSection.GetInclusiveStartFrame();
	GeneratorSection.SetDurationInSeconds(Duration);
	if (!GeneratorSection.HasStartFrame() || !GeneratorSection.HasEndFrame() || GeneratorSection.GetInclusiveStartFrame() != StartTick
		|| GeneratorSection.GetExclusiveEndFrame() != StartTick + DurationInTicks)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineImportedTrajectoryGenerator cannot make a path from anim sequence {AnimSequence}. The section could not take the duration of the animation, it may be locked.",
			AnimSequence.ToSoftObjectPath().ToString());
		return false;
	}
	AttachSection.SetRange(GeneratorSection.GetRange());

	// Perform the point reduction, which keeps every sample when ReductionSettings.bReduceSplinePoints is set to false.
	// The index each kept sample had ties the spline points back to the sample times.
	TArray<int32> SplinePointSampleIndices;
	FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(SampledTransforms, ReductionSettings, &SplinePointSampleIndices);

	// Root samples that turn at one place become one spline point. Their turn goes into the yaw the rail adds over time.
	MergeSplinePointsAtOnePlace(SampledTransforms, SplinePointSampleIndices, NumSamples);

	// Create the spline from the sampled transforms.
	CreateTrajectorySpline(SplineComponent, SampledTransforms, ImportedTrajectory::PathPointType);

	// The rail moves the character by distance along the spline, so the timing of the root goes into the rail position keys:
	// at the time of each sample the rail is where that sample lies on the spline.
	const int32 NumSplinePoints = SplineComponent.GetNumberOfSplinePoints();
	const double SplineLength = SplineComponent.GetSplineLength();
	TArray<double> SplinePointDistances;
	SplinePointDistances.SetNumUninitialized(NumSplinePoints);
	for (int32 PointIndex = 0; PointIndex < NumSplinePoints; ++PointIndex)
	{
		SplinePointDistances[PointIndex] = SplineComponent.GetDistanceAlongSplineAtSplinePoint(PointIndex);
	}
	TArray<double> KeyTimes;
	TArray<float> KeyPositions;
	FString KeyError;
	if (!BuildRailKeys(SampleLocations, SplinePointSampleIndices, SplinePointDistances, SplineLength, SampleSpacing, KeyTimes, KeyPositions, KeyError))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineImportedTrajectoryGenerator failed to time the path of anim sequence {AnimSequence}. {Reason}.",
			AnimSequence.ToSoftObjectPath().ToString(), KeyError);
		return false;
	}
	if (!CreateSplinePositionKeyframes(MovieScene, GeneratorSection.GetRange(), SplineComponent, KeyTimes, KeyPositions))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineImportedTrajectoryGenerator failed to create spline keyframes for spline for anim sequence {AnimSequence}",
			AnimSequence.ToSoftObjectPath().ToString());
		return false;
	}
	// The rail gives the character the rotation of the path at the place it is. Where the root turns while it stands, or faster
	// than it travels, the difference to the yaw of the root is keyed as the yaw the rail adds over time.
	TArray<double> RailYaws;
	RailYaws.SetNumUninitialized(NumSamples);
	int32 KeyIndex = 1;
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		const double SampleTime = SampleSpacing * static_cast<double>(SampleIndex);
		while (KeyIndex < KeyTimes.Num() - 1 && SampleTime > KeyTimes[KeyIndex])
		{
			++KeyIndex;
		}
		double RailPosition = KeyPositions.IsEmpty() ? 0.0 : static_cast<double>(KeyPositions[0]);
		if (KeyTimes.IsValidIndex(KeyIndex) && KeyPositions.IsValidIndex(KeyIndex))
		{
			const double KeySpacing = KeyTimes[KeyIndex] - KeyTimes[KeyIndex - 1];
			const double KeyAlpha = KeySpacing > 0.0 ? FMath::Clamp((SampleTime - KeyTimes[KeyIndex - 1]) / KeySpacing, 0.0, 1.0) : 1.0;
			RailPosition = FMath::Lerp(static_cast<double>(KeyPositions[KeyIndex - 1]), static_cast<double>(KeyPositions[KeyIndex]), KeyAlpha);
		}
		const float InputKey = SplineComponent.GetInputKeyValueAtDistanceAlongSpline(static_cast<float>(FMath::Clamp(RailPosition, 0.0, 1.0) * SplineLength));
		RailYaws[SampleIndex] = SplineComponent.GetPointRotationAtSplineInputKey(InputKey).Rotator().Yaw;
	}
	const double FacingOffsetTolerance = FMath::Max(ReductionSettings.MaxRotationError, ImportedTrajectory::MinFacingOffsetTolerance);
	TArray<double> FacingOffsets;
	CalcFacingOffsets(SampleYaws, RailYaws, FacingOffsetTolerance, FacingOffsets);
	FTrajectoryFacingOffsetKeys FacingOffsetKeys;
	if (!FacingOffsets.IsEmpty() && CanRailTurn(SplineComponent))
	{
		ReduceFacingOffsetSamples(FacingOffsets, SampleSpacing, FacingOffsetTolerance, FacingOffsetKeys);
	}
	else if (!FacingOffsets.IsEmpty())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"UAnimGenOfflineImportedTrajectoryGenerator: the root of anim sequence {AnimSequence} turns on the spot, which the spline actor cannot follow as it is not a rail of this plugin.",
			AnimSequence.ToSoftObjectPath().ToString());
	}
	if (!CreateFacingOffsetKeyframes(MovieScene, GeneratorSection.GetRange(), SplineComponent, FacingOffsetKeys.TimesInSeconds, FacingOffsetKeys.YawOffsets))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineImportedTrajectoryGenerator failed to key the turn of anim sequence {AnimSequence}",
			AnimSequence.ToSoftObjectPath().ToString());
		return false;
	}
	if (SplineLength <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		UE_LOGFMT(LogAnimGenOffline, Display,
			"UAnimGenOfflineImportedTrajectoryGenerator: the root of anim sequence {AnimSequence} stays in one place, so its path has no length.",
			AnimSequence.ToSoftObjectPath().ToString());
	}

	return true;
}

bool UAnimGenOfflineImportedTrajectoryGenerator::IsReadyToGenerateTrajectory() const
{
	return !AnimSequence.IsNull();
}

void UAnimGenOfflineImportedTrajectoryGenerator::SetAnimSequence(const TSoftObjectPtr<UAnimSequence>& InAnimSequence)
{
	AnimSequence = InAnimSequence;
}

TSoftObjectPtr<UAnimSequence>& UAnimGenOfflineImportedTrajectoryGenerator::GetAnimSequence()
{
	return AnimSequence;
}

bool UAnimGenOfflineImportedTrajectoryGenerator::SampleRootTransforms(const UAnimSequence& SourceAnimSequence,
                                                                      TArray<FTransform>& OutTransforms,
                                                                      double MaxDuration,
                                                                      double& OutSampleSpacing,
                                                                      double& OutDuration)
{
	OutTransforms.Reset();

	// Make sure we have a valid skeleton.
	OutDuration = 0.0;
	if (!SourceAnimSequence.GetSkeleton())
	{
		OutSampleSpacing = 1.0 / 30.0;
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineImportedTrajectoryGenerator::SampleRootTransforms: Missing skeleton on anim sequence {SourceAnimSequence}",
			SourceAnimSequence.GetName());
		return false;
	}

	// Make sure we have more than one key in the animation, as otherwise we can't really sample it.
	const int32 NumKeys = SourceAnimSequence.GetNumberOfSampledKeys();
	if (NumKeys <= 1)
	{
		OutSampleSpacing = 1.0 / 30.0;
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"UAnimGenOfflineImportedTrajectoryGenerator::SampleRootTransforms: There is no animation data inside anim sequence {SourceAnimSequence}",
			SourceAnimSequence.GetName());
		return false;
	}

	// Calculate the sample duration and sample spacing.
	const double SequenceLength = SourceAnimSequence.GetPlayLength();
	const double SampleSpacing = SequenceLength / (NumKeys - 1);
	OutSampleSpacing = SampleSpacing;
	OutDuration = (MaxDuration > 0)
		? FMath::Min(SequenceLength, MaxDuration)
		: SequenceLength;

	// Now loop over the sample points, sample them from the anim sequence, and store the transforms.
	OutTransforms.Reserve(NumKeys);
	FTransform RootTransform;
	for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
	{
		const double Time = KeyIndex * SampleSpacing;
		if (MaxDuration > 0 && Time > MaxDuration)
		{
			break;
		}

		constexpr int32 RootBoneIndex = 0; // We assume the root is index 0.
		FAnimExtractContext Context(Time);
		SourceAnimSequence.GetBoneTransform(RootTransform, FSkeletonPoseBoneIndex(RootBoneIndex), Context, false);

		OutTransforms.Add(RootTransform);
	}

	return !OutTransforms.IsEmpty();
}

bool UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(TConstArrayView<FVector> SampleLocations,
                                                               TConstArrayView<int32> SplinePointSampleIndices,
                                                               TConstArrayView<double> SplinePointDistances,
                                                               double SplineLength,
                                                               double SampleSpacing,
                                                               TArray<double>& OutTimesInSeconds,
                                                               TArray<float>& OutPositions,
                                                               FString& OutError)
{
	using namespace UE::AnimGenOffline;

	OutTimesInSeconds.Reset();
	OutPositions.Reset();
	OutError.Reset();

	// Every spline point is one of the samples, in order, from the first sample to the last.
	const int32 NumSamples = SampleLocations.Num();
	const int32 NumSplinePoints = SplinePointSampleIndices.Num();
	if (NumSamples < 2 || !FMath::IsFinite(SampleSpacing) || SampleSpacing <= 0.0)
	{
		OutError = TEXT("A path needs at least two root samples and a time between them");
		return false;
	}
	if (NumSplinePoints < 2 || NumSplinePoints != SplinePointDistances.Num())
	{
		OutError = FString::Printf(TEXT("The spline has %d points with a distance for %d kept root samples"), SplinePointDistances.Num(), NumSplinePoints);
		return false;
	}
	if (SplinePointSampleIndices[0] != 0 || SplinePointSampleIndices[NumSplinePoints - 1] != NumSamples - 1)
	{
		OutError = TEXT("The spline points do not run from the first root sample to the last");
		return false;
	}
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		if (SampleLocations[SampleIndex].ContainsNaN())
		{
			OutError = FString::Printf(TEXT("Root sample %d has a location that is not a number"), SampleIndex);
			return false;
		}
	}

	// The distances are read from the spline. They start at zero, never go down and end at the length of the spline.
	// A spline that is a closed loop or was not updated breaks that, and its keys would move the character to wrong places.
	if (!FMath::IsFinite(SplinePointDistances[0]) || FMath::Abs(SplinePointDistances[0]) > UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		OutError = FString::Printf(TEXT("The first spline point is %.4f cm along the spline, where it has to be at its start"), SplinePointDistances[0]);
		return false;
	}
	double KeptTravel = 0.0;
	for (int32 PointIndex = 1; PointIndex < NumSplinePoints; ++PointIndex)
	{
		const int32 FirstSampleIndex = SplinePointSampleIndices[PointIndex - 1];
		const int32 LastSampleIndex = SplinePointSampleIndices[PointIndex];
		if (FirstSampleIndex < 0 || LastSampleIndex <= FirstSampleIndex || LastSampleIndex >= NumSamples)
		{
			OutError = FString::Printf(TEXT("Spline point %d does not follow the one before it in the root samples"), PointIndex);
			return false;
		}
		if (!FMath::IsFinite(SplinePointDistances[PointIndex]) || SplinePointDistances[PointIndex] < SplinePointDistances[PointIndex - 1])
		{
			OutError = FString::Printf(TEXT("Spline point %d is %.4f cm along the spline, which is before the point it follows at %.4f cm"),
				PointIndex, SplinePointDistances[PointIndex], SplinePointDistances[PointIndex - 1]);
			return false;
		}
		KeptTravel += FVector::Dist(SampleLocations[FirstSampleIndex], SampleLocations[LastSampleIndex]);
	}
	const double LastPointDistance = SplinePointDistances[NumSplinePoints - 1];
	if (!FMath::IsFinite(SplineLength) || FMath::Abs(SplineLength - LastPointDistance) > 1.0e-3 + 1.0e-6 * FMath::Abs(SplineLength))
	{
		OutError = FString::Printf(TEXT("The spline is %.4f cm long and its last point is %.4f cm along it. The spline may be a closed loop"),
			SplineLength, LastPointDistance);
		return false;
	}

	// A root that never leaves its place gives a spline without length. Every rail position is that one place then,
	// so the rail gets its plain start to end keys. A spline without length under a root that travels is refused.
	const double Duration = SampleSpacing * static_cast<double>(NumSamples - 1);
	if (SplineLength <= UE_DOUBLE_KINDA_SMALL_NUMBER)
	{
		if (KeptTravel > ImportedTrajectory::StandingRootTolerance)
		{
			OutError = FString::Printf(TEXT("The spline has no length while the root travels %.3f cm between its kept samples"), KeptTravel);
			return false;
		}
		OutTimesInSeconds.Add(0.0);
		OutTimesInSeconds.Add(Duration);
		OutPositions.Add(0.0f);
		OutPositions.Add(1.0f);
		return true;
	}

	// The rail position of each sample. A sample that is a spline point lies at the distance of that point. A sample between
	// two spline points lies where it projects onto the line between their samples, as the point reduction measures it.
	TArray<double> Fractions;
	Fractions.SetNumUninitialized(NumSamples);
	Fractions[0] = 0.0;
	for (int32 PointIndex = 1; PointIndex < NumSplinePoints; ++PointIndex)
	{
		const int32 FirstSampleIndex = SplinePointSampleIndices[PointIndex - 1];
		const int32 LastSampleIndex = SplinePointSampleIndices[PointIndex];
		const FVector& StretchStart = SampleLocations[FirstSampleIndex];
		const FVector StretchDirection = SampleLocations[LastSampleIndex] - StretchStart;
		const double StretchLengthSquared = StretchDirection.SizeSquared();
		const double StretchStartDistance = SplinePointDistances[PointIndex - 1];
		const double StretchDistance = SplinePointDistances[PointIndex] - StretchStartDistance;
		for (int32 SampleIndex = FirstSampleIndex + 1; SampleIndex < LastSampleIndex; ++SampleIndex)
		{
			// The projection is kept on the stretch, so a root that steps back along the line moves the character back with it.
			const double Alpha = StretchLengthSquared < UE_DOUBLE_SMALL_NUMBER
				? 0.0
				: FMath::Clamp(FVector::DotProduct(SampleLocations[SampleIndex] - StretchStart, StretchDirection) / StretchLengthSquared, 0.0, 1.0);
			Fractions[SampleIndex] = FMath::Clamp((StretchStartDistance + StretchDistance * Alpha) / SplineLength, 0.0, 1.0);
		}
		Fractions[LastSampleIndex] = FMath::Clamp(SplinePointDistances[PointIndex] / SplineLength, 0.0, 1.0);
	}

	// One linear key per sample follows the root exactly, as the root moves in a straight line between two samples.
	// A key is left out when the line between the keys around it stays within the tolerance of every sample it skips.
	const double Tolerance = ImportedTrajectory::RailKeyTolerance / SplineLength;
	OutTimesInSeconds.Reserve(NumSamples);
	OutPositions.Reserve(NumSamples);
	OutTimesInSeconds.Add(0.0);
	OutPositions.Add(static_cast<float>(Fractions[0]));
	int32 AnchorIndex = 0;
	double MinSlope = -UE_DOUBLE_BIG_NUMBER;
	double MaxSlope = UE_DOUBLE_BIG_NUMBER;
	for (int32 SampleIndex = 1; SampleIndex < NumSamples; ++SampleIndex)
	{
		// The slopes between MinSlope and MaxSlope are those of the lines from the anchor that pass every sample since within the tolerance.
		const double Slope = (Fractions[SampleIndex] - Fractions[AnchorIndex]) / static_cast<double>(SampleIndex - AnchorIndex);
		if (Slope < MinSlope || Slope > MaxSlope)
		{
			AnchorIndex = SampleIndex - 1;
			OutTimesInSeconds.Add(SampleSpacing * static_cast<double>(AnchorIndex));
			OutPositions.Add(static_cast<float>(Fractions[AnchorIndex]));
			MinSlope = -UE_DOUBLE_BIG_NUMBER;
			MaxSlope = UE_DOUBLE_BIG_NUMBER;
		}
		const double NumSteps = static_cast<double>(SampleIndex - AnchorIndex);
		const double Rise = Fractions[SampleIndex] - Fractions[AnchorIndex];
		MinSlope = FMath::Max(MinSlope, (Rise - Tolerance) / NumSteps);
		MaxSlope = FMath::Min(MaxSlope, (Rise + Tolerance) / NumSteps);
	}
	OutTimesInSeconds.Add(Duration);
	OutPositions.Add(static_cast<float>(Fractions[NumSamples - 1]));
	return true;
}

void UAnimGenOfflineImportedTrajectoryGenerator::MergeSplinePointsAtOnePlace(TArray<FTransform>& InOutSplinePoints, TArray<int32>& InOutSampleIndices,
	int32 NumSamples)
{
	using namespace UE::AnimGenOffline;

	const int32 NumPoints = InOutSplinePoints.Num();
	if (NumPoints < 2 || NumPoints != InOutSampleIndices.Num())
	{
		return;
	}

	// The first point of a run stays and stands for the run. The points behind it at the same place are left out.
	int32 NumMergedPoints = 1;
	bool bLastPointWasMerged = false;
	for (int32 PointIndex = 1; PointIndex < NumPoints; ++PointIndex)
	{
		bLastPointWasMerged = InOutSplinePoints[PointIndex].GetLocation().Equals(InOutSplinePoints[NumMergedPoints - 1].GetLocation(),
			ImportedTrajectory::SamePlaceTolerance);
		if (bLastPointWasMerged)
		{
			continue;
		}
		InOutSplinePoints[NumMergedPoints] = InOutSplinePoints[PointIndex];
		InOutSampleIndices[NumMergedPoints] = InOutSampleIndices[PointIndex];
		++NumMergedPoints;
	}
	if (NumMergedPoints == NumPoints)
	{
		return;
	}

	// A path ends at its last root sample. A run that ends the path is tied to that sample, and a root that never leaves
	// its place keeps two points there, as a spline needs two.
	if (bLastPointWasMerged && NumMergedPoints == 1)
	{
		InOutSplinePoints[1] = InOutSplinePoints[0];
		InOutSampleIndices[1] = NumSamples - 1;
		NumMergedPoints = 2;
	}
	else if (bLastPointWasMerged)
	{
		InOutSampleIndices[NumMergedPoints - 1] = NumSamples - 1;
	}
	InOutSplinePoints.SetNum(NumMergedPoints);
	InOutSampleIndices.SetNum(NumMergedPoints);
}

void UAnimGenOfflineImportedTrajectoryGenerator::CalcFacingOffsets(TConstArrayView<double> SampleYaws,
                                                                   TConstArrayView<double> RailYaws,
                                                                   double Tolerance,
                                                                   TArray<double>& OutOffsets)
{
	OutOffsets.Reset();
	const int32 NumSamples = FMath::Min(SampleYaws.Num(), RailYaws.Num());
	if (NumSamples < 2)
	{
		return;
	}

	// Each offset is the one of the sample before plus the shortest turn to the offset this sample asks for, so a root
	// that spins is followed around and not turned back.
	OutOffsets.SetNumUninitialized(NumSamples);
	double PreviousOffset = 0.0;
	double LargestOffset = 0.0;
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		const double Offset = PreviousOffset + FRotator::NormalizeAxis(SampleYaws[SampleIndex] - RailYaws[SampleIndex] - PreviousOffset);
		OutOffsets[SampleIndex] = Offset;
		LargestOffset = FMath::Max(LargestOffset, FMath::Abs(Offset));
		PreviousOffset = Offset;
	}
	if (!(LargestOffset > 2.0 * Tolerance))
	{
		OutOffsets.Reset();
	}
}
