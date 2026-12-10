// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Sections/MovieSceneFloatSection.h"
#include "CineSplineComponent.h"
#include "GameFramework/Actor.h"
#include "LevelSequence.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineTrajectoryGenerator)

#define LOCTEXT_NAMESPACE "AnimGenOfflineTrajectoryGenerator"

namespace UE::AnimGenOffline
{
	const FAnimGenOfflineReductionSettings ReductionSettingsEnabled = {.bReduceSplinePoints = true};
}

bool UAnimGenOfflineTrajectoryGenerator::GenerateTrajectorySpline(UMovieScene* MovieScene,
                                                                  UCineSplineComponent& SplineComponent,
                                                                  UAnimGenOfflineGeneratorSection& GeneratorSection,
                                                                  UMovieScene3DAttachSection& AttachSection)
{
	ensureMsgf(false, TEXT("Please override the UAnimGenOfflineTrajectoryGenerator::GenerateTrajectorySpline method."));
	return false;
}

bool UAnimGenOfflineTrajectoryGenerator::IsReadyToGenerateTrajectory() const
{
	return true;
}

bool UAnimGenOfflineTrajectoryGenerator::CheckLimits(double SectionDurationSeconds, FString& OutReason) const
{
	return true;
}

UMovieScene3DTransformSection* UAnimGenOfflineTrajectoryGenerator::CreateTransformSection(const TRange<FFrameNumber>& Range,
                                                                                          UMovieScene3DTransformTrack& TransformTrack)
{
	UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(TransformTrack.CreateNewSection());
	if (!Section)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "Transform track created a section that is not a UMovieScene3DTransformSection.");
		return nullptr;
	}
	Section->SetMask(FMovieSceneTransformMask(EMovieSceneTransformChannel::Translation | EMovieSceneTransformChannel::Rotation));
	Section->SetRange(Range);
	Section->SetUseQuaternionInterpolation(true);
	Section->InitialPlacement(TransformTrack.GetAllSections(), Range.GetLowerBoundValue(), Range.Size<FFrameNumber>().Value, true);
	Section->SetCompletionMode(EMovieSceneCompletionMode::KeepState);
	TransformTrack.UMovieSceneTrack::AddSection(*Section);
	return Section;
}

void UAnimGenOfflineTrajectoryGenerator::ClearKeyFrames(UMovieScene3DTransformTrack& TransformTrack)
{
	TransformTrack.Modify();
	TransformTrack.RemoveAllAnimationData();
}

void UAnimGenOfflineTrajectoryGenerator::CreateKeyFrame(const FFrameNumber& FrameNumber,
                                                        TArrayView<FMovieSceneDoubleChannel*> Channels,
                                                        FVector Position,
                                                        double Roll,
                                                        double Pitch,
                                                        double Yaw)
{
	Channels[0]->AddLinearKey(FrameNumber, Position.X);
	Channels[1]->AddLinearKey(FrameNumber, Position.Y);
	Channels[2]->AddLinearKey(FrameNumber, Position.Z);
	Channels[3]->AddLinearKey(FrameNumber, Roll);
	Channels[4]->AddLinearKey(FrameNumber, Pitch);
	Channels[5]->AddLinearKey(FrameNumber, Yaw);
}

FFrameNumber UAnimGenOfflineTrajectoryGenerator::SecondsToFrame(const UMovieScene* MovieScene, double TimeSeconds)
{
	return (TimeSeconds * MovieScene->GetTickResolution()).RoundToFrame();
}


void UAnimGenOfflineTrajectoryGenerator::CreateTrajectorySpline(UCineSplineComponent& SplineComponent,
                                                                const TArray<FTransform>& SampledRootTransforms,
                                                                ESplinePointType::Type PointType)
{
	SplineComponent.ClearSplinePoints(false);

	for (int32 PointIndex = 0; PointIndex < SampledRootTransforms.Num(); ++PointIndex)
	{
		const FTransform& RootTransform = SampledRootTransforms[PointIndex];
		SplineComponent.AddSplinePoint(RootTransform.GetTranslation(), ESplineCoordinateSpace::Local, false);
		SplineComponent.SetPointRotationAtSplinePoint(PointIndex, RootTransform.GetRotation());
		SplineComponent.SetSplinePointType(PointIndex, PointType, false);
		// CineSpline absolute position is 1-based by convention.
		SplineComponent.SetAbsolutePositionAtSplinePoint(PointIndex, static_cast<float>(PointIndex + 1));
	}
	SplineComponent.UpdateSpline();
}

bool UAnimGenOfflineTrajectoryGenerator::CreateSplineOffsetKeyframes(UMovieScene* MovieScene,
                                                                     const TRange<FFrameNumber> Range,
                                                                     const UCineSplineComponent& SplineComponent)
{
	using namespace UE::AnimGenOffline;

	if (!Range.HasLowerBound() || !Range.HasUpperBound())
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineTrajectoryGenerator::CreateSplineOffsetKeyframes() - Range must have lower and upper bounds.");
		return false;
	}

	// Find the spline actor binding based on the spline component.
	const FGuid SplineBinding = FAnimGenOfflineHelpers::FindSplineBinding(MovieScene, SplineComponent);
	if (!SplineBinding.IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflineTrajectoryGenerator::CreateSplineOffsetKeyframes() - Failed to find the spline");
		return false;
	}

	// Find, or create, the track that controls the spline offset.
	const FName SplinePropertyName = TEXT("CurrentPositionOnRail");
	UMovieSceneFloatTrack* FloatTrack = FAnimGenOfflineHelpers::FindOrCreateFloatTrack(MovieScene, SplineBinding, SplinePropertyName);
	check(FloatTrack);

	// Add a section to it if needed.
	UMovieSceneFloatSection* FloatSection = Cast<UMovieSceneFloatSection>(
		FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FloatTrack, Range.GetLowerBoundValue()));
	if (!FloatSection)
	{
		FloatSection = Cast<UMovieSceneFloatSection>(FloatTrack->CreateNewSection());
		if (!ensure(FloatSection))
		{
			return false;
		}
		FloatTrack->Modify();
		FloatTrack->UMovieSceneTrack::AddSection(*FloatSection);
	}

	// SetRange records the section only when the range changes, while the keys below change with the settings of the generator.
	FloatSection->Modify();
	FloatSection->SetRange(Range);

	// Add two keys, one at the start of the range and one at the end.
	FMovieSceneFloatChannel* FloatChannel = FloatSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
	if (FloatChannel)
	{
		FloatChannel->Reset();

		const FFrameNumber KeyTime1 = Range.GetLowerBoundValue();
		TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = FloatChannel->GetData();
		ChannelData.AddKey(KeyTime1, FMovieSceneFloatValue(0.0f));

		const FFrameNumber KeyTime2 = Range.GetUpperBoundValue();
		ChannelData.AddKey(KeyTime2, FMovieSceneFloatValue(1.0f));
	}

	return true;
}

bool UAnimGenOfflineTrajectoryGenerator::CreateSplinePositionKeyframes(UMovieScene* MovieScene,
                                                                       const TRange<FFrameNumber> Range,
                                                                       const UCineSplineComponent& SplineComponent,
                                                                       TConstArrayView<double> TimesInSeconds,
                                                                       TConstArrayView<float> Positions)
{
	using namespace UE::AnimGenOffline;

	if (TimesInSeconds.Num() < 2 || TimesInSeconds.Num() != Positions.Num())
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineTrajectoryGenerator::CreateSplinePositionKeyframes() - Needs one position per time and at least two of them.");
		return false;
	}

	// The start to end keys set up the track and its section, their keys are then replaced by the given ones.
	if (!CreateSplineOffsetKeyframes(MovieScene, Range, SplineComponent))
	{
		return false;
	}
	const FGuid SplineBinding = FAnimGenOfflineHelpers::FindSplineBinding(MovieScene, SplineComponent);
	const UMovieSceneFloatTrack* FloatTrack = FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, SplineBinding, TEXT("CurrentPositionOnRail"));
	UMovieSceneFloatSection* FloatSection = FloatTrack
		? Cast<UMovieSceneFloatSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FloatTrack, Range.GetLowerBoundValue()))
		: nullptr;
	FMovieSceneFloatChannel* FloatChannel = FloatSection ? FloatSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
	if (!FloatChannel)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineTrajectoryGenerator::CreateSplinePositionKeyframes() - Failed to find the rail position channel.");
		return false;
	}

	// The rail maps its position to the distance along the spline, so linear keys keep the speed between two keys constant.
	FloatChannel->Reset();
	const FFrameNumber FirstTick = Range.GetLowerBoundValue();
	const FFrameNumber LastTick = Range.GetUpperBoundValue();
	for (int32 KeyIndex = 0; KeyIndex < TimesInSeconds.Num(); ++KeyIndex)
	{
		const FFrameNumber KeyTick = FMath::Clamp(FirstTick + SecondsToFrame(MovieScene, TimesInSeconds[KeyIndex]), FirstTick, LastTick);
		FloatChannel->AddLinearKey(KeyTick, FMath::Clamp(Positions[KeyIndex], 0.0f, 1.0f));
	}
	return true;
}

bool UAnimGenOfflineTrajectoryGenerator::CreateFacingOffsetKeyframes(UMovieScene* MovieScene,
                                                                     const TRange<FFrameNumber> Range,
                                                                     const UCineSplineComponent& SplineComponent,
                                                                     TConstArrayView<double> TimesInSeconds,
                                                                     TConstArrayView<float> YawOffsets)
{
	using namespace UE::AnimGenOffline;

	if (!MovieScene || !Range.HasLowerBound() || !Range.HasUpperBound() || TimesInSeconds.Num() != YawOffsets.Num() || TimesInSeconds.Num() == 1)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineTrajectoryGenerator::CreateFacingOffsetKeyframes() - Needs a movie scene, a closed range and one yaw offset per time, none or at least two.");
		return false;
	}
	const FGuid SplineBinding = FAnimGenOfflineHelpers::FindSplineBinding(MovieScene, SplineComponent);
	if (!SplineBinding.IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflineTrajectoryGenerator::CreateFacingOffsetKeyframes() - Failed to find the spline");
		return false;
	}

	// The rail actor of this plugin has the property the keys drive. The track is found by the name of that property.
	const FName FacingOffsetPropertyName = TEXT("FacingYawOffset");
	UMovieSceneFloatTrack* FloatTrack = FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, SplineBinding, FacingOffsetPropertyName);
	const FFrameNumber FirstTick = Range.GetLowerBoundValue();
	const FFrameNumber LastTick = Range.GetUpperBoundValue();
	if (TimesInSeconds.IsEmpty())
	{
		// No turn. The keys of an earlier generation go, and the rail stops adding the yaw they left on it.
		if (FloatTrack)
		{
			UMovieSceneSection* StaleSection = FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FloatTrack, FirstTick);
			if (StaleSection)
			{
				FloatTrack->Modify();
				FloatTrack->RemoveSection(*StaleSection);
			}
			if (FloatTrack->GetAllSections().IsEmpty())
			{
				MovieScene->Modify();
				MovieScene->RemoveTrack(*FloatTrack);
			}
		}
		AActor* RailActor = SplineComponent.GetOwner();
		const FFloatProperty* FacingOffsetProperty = RailActor ? FindFProperty<FFloatProperty>(RailActor->GetClass(), FacingOffsetPropertyName) : nullptr;
		if (RailActor && FacingOffsetProperty && FacingOffsetProperty->GetPropertyValue_InContainer(RailActor) != 0.0f)
		{
			RailActor->Modify();
			FacingOffsetProperty->SetPropertyValue_InContainer(RailActor, 0.0f);
		}
		return true;
	}

	if (!FloatTrack)
	{
		FloatTrack = FAnimGenOfflineHelpers::FindOrCreateFloatTrack(MovieScene, SplineBinding, FacingOffsetPropertyName);
	}
	if (!FloatTrack)
	{
		return false;
	}
	UMovieSceneFloatSection* FloatSection = Cast<UMovieSceneFloatSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FloatTrack, FirstTick));
	if (!FloatSection)
	{
		FloatSection = Cast<UMovieSceneFloatSection>(FloatTrack->CreateNewSection());
		if (!FloatSection)
		{
			return false;
		}
		FloatTrack->Modify();
		FloatTrack->UMovieSceneTrack::AddSection(*FloatSection);
	}
	FloatSection->Modify();
	FloatSection->SetRange(Range);
	FMovieSceneFloatChannel* FloatChannel = FloatSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
	if (!FloatChannel)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineTrajectoryGenerator::CreateFacingOffsetKeyframes() - Failed to find the facing offset channel.");
		return false;
	}

	// A turn at a constant rate is a straight line in degrees over time, so linear keys give it at every time.
	FloatChannel->Reset();
	for (int32 KeyIndex = 0; KeyIndex < TimesInSeconds.Num(); ++KeyIndex)
	{
		const FFrameNumber KeyTick = FMath::Clamp(FirstTick + SecondsToFrame(MovieScene, TimesInSeconds[KeyIndex]), FirstTick, LastTick);
		FloatChannel->AddLinearKey(KeyTick, YawOffsets[KeyIndex]);
	}
	return true;
}

UMovieScene3DTransformSection* UAnimGenOfflineTrajectoryGenerator::CreateTrajectoryKeyframes(const UMovieScene* MovieScene,
                                                                                             UMovieScene3DTransformTrack& TransformTrack,
                                                                                             const TArray<FAnimGenOfflineTrajectoryKey>&
                                                                                             RootTransformKeys,
                                                                                             const TRange<FFrameNumber>& SectionRange,
                                                                                             bool bAutoDeleteExistingTransformSection)
{
	using namespace UE::AnimGenOffline;

	if (!MovieScene)
	{
		return nullptr;
	}

	if (SectionRange.IsDegenerate() || SectionRange.IsEmpty() || !SectionRange.HasLowerBound() || !SectionRange.HasUpperBound())
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineTrajectoryGenerator::CreateTrajectoryKeyframes failed because the generator section isn't valid. Please make sure it is not empty and has lower and upper bounds.");
		return nullptr;
	}

	if (RootTransformKeys.IsEmpty())
	{
		return nullptr;
	}

	// If there are other transform sections, delete the one is active at the start time of the new range.
	// That way we basically replace it.
	if (bAutoDeleteExistingTransformSection && !TransformTrack.GetAllSections().IsEmpty())
	{
		UMovieSceneSection* ActiveSection = FAnimGenOfflineHelpers::FindActiveSectionAtFrame(&TransformTrack, SectionRange.GetLowerBoundValue());
		if (ActiveSection)
		{
			TransformTrack.UMovieSceneTrack::RemoveSection(*ActiveSection);
		}
	}

	// Create a new section that we store the keyframes in.
	UMovieScene3DTransformSection* TransformSection = CreateTransformSection(SectionRange, TransformTrack);
	if (!TransformSection)
	{
		return nullptr;
	}

	// Get the channels, which should be 9 double channels (posXYZ, rotXYZ, scaleXYZ).
	const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	check(Channels.Num() == 9);

	const double SectionStartTimeInSeconds = MovieScene->GetTickResolution().AsSeconds(SectionRange.GetLowerBoundValue());

	const FRotator FirstRotation = RootTransformKeys[0].Rotation.GetNormalized().Rotator();
	double AccumulatedRoll = FirstRotation.Roll;
	double AccumulatedPitch = FirstRotation.Pitch;
	double AccumulatedYaw = FirstRotation.Yaw;

	CreateKeyFrame(
		SectionRange.GetLowerBoundValue(),
		Channels,
		RootTransformKeys[0].Position,
		AccumulatedRoll,
		AccumulatedPitch,
		AccumulatedYaw);

	for (int32 KeyFrameIndex = 1; KeyFrameIndex < RootTransformKeys.Num(); KeyFrameIndex++)
	{
		const FFrameNumber FrameNumber = SecondsToFrame(MovieScene, RootTransformKeys[KeyFrameIndex].TimeInSeconds + SectionStartTimeInSeconds);

		// Handle wrapping by accumulating per-axis shortest deltas into continuous euler angles.
		const FRotator KeyRotation = RootTransformKeys[KeyFrameIndex].Rotation.GetNormalized().Rotator();
		AccumulatedRoll += FMath::FindDeltaAngleDegrees(AccumulatedRoll, KeyRotation.Roll);
		AccumulatedPitch += FMath::FindDeltaAngleDegrees(AccumulatedPitch, KeyRotation.Pitch);
		AccumulatedYaw += FMath::FindDeltaAngleDegrees(AccumulatedYaw, KeyRotation.Yaw);

		CreateKeyFrame(
			FrameNumber,
			Channels,
			RootTransformKeys[KeyFrameIndex].Position,
			AccumulatedRoll,
			AccumulatedPitch,
			AccumulatedYaw);
	}

	// Re-assert the requested range, since InitialPlacement may have moved the section while it was created.
	TransformSection->SetRange(SectionRange);

	return TransformSection;
}

#undef LOCTEXT_NAMESPACE
