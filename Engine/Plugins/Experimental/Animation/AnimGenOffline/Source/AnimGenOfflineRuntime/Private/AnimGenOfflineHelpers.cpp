// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineLog.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneSpawnableAnnotation.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieScene3DPathTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Sections/MovieScene3DPathSection.h"
#include "Components/SplineComponent.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineHelpers"

namespace UE::AnimGenOffline
{
	UMovieSceneSection* FAnimGenOfflineHelpers::FindActiveSectionAtFrame(const UMovieSceneTrack* Track, const FFrameNumber& FrameNumber)
	{
		check(Track);

		// Reverse search, as we want the newest section first.
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		for (int32 Index = Sections.Num() - 1; Index >= 0; --Index)
		{
			UMovieSceneSection* Section = Sections[Index];
			if (Section && Section->IsTimeWithinSection(FrameNumber))
			{
				return Section;
			}
		}

		return nullptr;
	}

	bool FAnimGenOfflineHelpers::EvaluateTransformAtTime(const UMovieScene3DTransformTrack* TransformTrack,
	                                                     const FFrameNumber& FrameNumber,
	                                                     FTransform& OutTransform)
	{
		check(TransformTrack);

		// Find the section that our frame number falls into.
		const UMovieScene3DTransformSection* ActiveSection = Cast<UMovieScene3DTransformSection>(
			FindActiveSectionAtFrame(TransformTrack, FrameNumber));
		if (!ActiveSection)
		{
			return false;
		}

		// Get the channel data (translation, rotation, scale).
		const FMovieSceneChannelProxy& ChannelProxy = ActiveSection->GetChannelProxy();
		const TArrayView<FMovieSceneDoubleChannel*> Channels = ChannelProxy.GetChannels<FMovieSceneDoubleChannel>();
		if (Channels.Num() != 9) // (TX,TY,TZ), (RX,RY,RZ), (SX,SY,SZ).
		{
			return false;
		}

		// Validate that all channels we need are valid.
		for (int32 ChannelIndex = 0; ChannelIndex < 6; ++ChannelIndex)
		{
			if (!Channels[ChannelIndex])
			{
				return false;
			}
		}

		// Evaluate the translation and rotation channels.
		FVector Translation;
		double Roll;
		double Pitch;
		double Yaw;
		bool bSuccess = true;
		bSuccess &= Channels[0]->Evaluate(FrameNumber, Translation.X);
		bSuccess &= Channels[1]->Evaluate(FrameNumber, Translation.Y);
		bSuccess &= Channels[2]->Evaluate(FrameNumber, Translation.Z);
		bSuccess &= Channels[3]->Evaluate(FrameNumber, Roll);
		bSuccess &= Channels[4]->Evaluate(FrameNumber, Pitch);
		bSuccess &= Channels[5]->Evaluate(FrameNumber, Yaw);

		if (!bSuccess)
		{
			return false;
		}

		// Build a transform from the evaluated values.
		const FQuat RotationQuat(FRotator(Pitch, Yaw, Roll));
		OutTransform = FTransform(RotationQuat, Translation);
		return true;
	}

	TRange<FFrameNumber> FAnimGenOfflineHelpers::GetRangeForBinding(const UMovieScene* MovieScene, const FGuid& BindingGuid)
	{
		if (!MovieScene)
		{
			return TRange<FFrameNumber>::Empty();
		}

		const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
		if (!Binding)
		{
			return TRange<FFrameNumber>::Empty();
		}

		TRange<FFrameNumber> Out = TRange<FFrameNumber>::Empty();
		for (const UMovieSceneTrack* Track : Binding->GetTracks())
		{
			if (!Track)
			{
				continue;
			}

			for (const UMovieSceneSection* Section : Track->GetAllSections())
			{
				if (!Section)
				{
					continue;
				}

				// Effective range is what Sequencer uses for bounds calc
				const TRange<FFrameNumber> Range = Section->ComputeEffectiveRange();
				if (!Range.IsEmpty())
				{
					Out = Out.IsEmpty()
						? Range
						: TRange<FFrameNumber>::Hull(Out, Range);
				}
			}
		}

		return Out;
	}

	void FAnimGenOfflineHelpers::SampleTrajectory(const UMovieScene3DTransformTrack* TransformTrack,
	                                              const TRange<FFrameNumber>& Range,
	                                              const FFrameRate& FrameRate,
	                                              TArray<FVector>& OutTranslations,
	                                              TArray<FQuat>& OutRotations)
	{
		if (!Range.HasLowerBound() || !Range.HasUpperBound() || Range.IsEmpty() || Range.IsDegenerate())
		{
			OutTranslations.Reset();
			OutRotations.Reset();
			return;
		}

		const UMovieScene* MovieScene = TransformTrack ? Cast<UMovieScene>(TransformTrack->GetOuter()) : nullptr;
		if (!MovieScene)
		{
			OutTranslations.Reset();
			OutRotations.Reset();
			return;
		}

		const FFrameRate TickRes = MovieScene->GetTickResolution();
		const FFrameNumber StartFrame = FFrameRate::TransformTime(Range.GetLowerBoundValue(), TickRes, FrameRate).FloorToFrame();
		const FFrameNumber EndFrame = FFrameRate::TransformTime(Range.GetUpperBoundValue(), TickRes, FrameRate).CeilToFrame();

		const int32 NumFrames = (EndFrame - StartFrame).Value;

		OutTranslations.SetNumUninitialized(NumFrames);
		OutRotations.SetNumUninitialized(NumFrames);

		// Sample all the frames.
		FTransform Transform;
		int32 SampledFrameNumber = 0;
		for (FFrameNumber Frame = StartFrame; Frame < EndFrame; ++Frame)
		{
			const FFrameTime EvalTime = FFrameRate::TransformTime(Frame, FrameRate, TickRes);
			if (!EvaluateTransformAtTime(TransformTrack, EvalTime.FrameNumber, Transform))
			{
				UE_LOGFMT(LogAnimGenOffline, Warning,
					"UE::AnimGenOffline::Helpers::SampleTrajectory() - The call to EvaluateTransformAtTime has failed.");
				OutTranslations.Reset();
				OutRotations.Reset();
				return;
			}

			OutTranslations[SampledFrameNumber] = Transform.GetTranslation();
			OutRotations[SampledFrameNumber] = Transform.GetRotation();

			SampledFrameNumber++;
		}
	}

	FString FAnimGenOfflineHelpers::FindNameForBinding(const UMovieScene* MovieScene, const FGuid& BindingGuid)
	{
		if (!ensure(MovieScene))
		{
			return FString();
		}

		const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
		if (!Binding)
		{
			return FString();
		}

		// FindSpawnable and FindPossessable have no const overloads, but these lookups never mutate.
		UMovieScene* MutableMovieScene = const_cast<UMovieScene*>(MovieScene);
		if (const FMovieSceneSpawnable* Spawnable = MutableMovieScene->FindSpawnable(BindingGuid))
		{
			return Spawnable->GetName();
		}

		if (const FMovieScenePossessable* Possessable = MutableMovieScene->FindPossessable(BindingGuid))
		{
			return Possessable->GetName();
		}

		return FString();
	}

	void FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(const UMovieScene* MovieScene, const UMovieSceneSection& Section,
	                                                               int32& OutStartFrame,
	                                                               int32& OutEndFrame)
	{
		if (!ensure(MovieScene))
		{
			OutStartFrame = 0;
			OutEndFrame = 0;
			return;
		}

		const FFrameRate TickRes = MovieScene->GetTickResolution();
		const FFrameTime StartTick = Section.GetInclusiveStartFrame();
		const FFrameTime EndTick = Section.GetExclusiveEndFrame();
		const FFrameRate DisplayRate = MovieScene->GetDisplayRate();

		const FFrameTime StartDispTime = FFrameRate::TransformTime(FFrameTime(StartTick), TickRes, DisplayRate);
		const FFrameTime EndDispTime = FFrameRate::TransformTime(FFrameTime(EndTick), TickRes, DisplayRate);

		OutStartFrame = StartDispTime.FloorToFrame().Value;
		OutEndFrame = EndDispTime.CeilToFrame().Value;
	}

	double FAnimGenOfflineHelpers::GetSectionDurationSeconds(const UMovieScene* MovieScene, const UMovieSceneSection& Section)
	{
		if (!ensure(MovieScene))
		{
			return 0.0;
		}

		if (!Section.HasStartFrame() || !Section.HasEndFrame())
		{
			return 0.0;
		}

		const FFrameRate TickRes = MovieScene->GetTickResolution();
		const FFrameNumber Start = Section.GetInclusiveStartFrame();
		const FFrameNumber End = Section.GetExclusiveEndFrame();
		const FFrameTime LengthFrames = End - Start;

		return TickRes.AsSeconds(LengthFrames);
	}

	TRange<FFrameNumber> FAnimGenOfflineHelpers::CalcSectionRange(const UMovieScene* MovieScene,
	                                                              const FFrameTime& FirstFrameTime,
	                                                              double NumSeconds)
	{
		if (!ensure(MovieScene))
		{
			return TRange<FFrameNumber>::Empty();
		}

		// Round to the nearest tick. Sub-tick precision is intentionally lost. Callers expect a frame-aligned range.
		const int32 NumTickResFrames = FMath::RoundToInt(NumSeconds * MovieScene->GetTickResolution().AsDecimal());
		const FFrameNumber StartFrame = FirstFrameTime.FrameNumber;
		const FFrameNumber EndFrame = StartFrame + NumTickResFrames;
		const TRange<FFrameNumber> SectionRange(StartFrame, EndFrame);
		return SectionRange;
	}

	int32 FAnimGenOfflineHelpers::CalcNumFramesForRange(const UMovieScene* MovieScene,
	                                                    const TRange<FFrameNumber>& Range,
	                                                    FFrameRate TargetFrameRate)
	{
		check(Range.HasLowerBound() && Range.HasUpperBound());
		if (!ensure(MovieScene))
		{
			return 0;
		}

		const FFrameNumber Duration = Range.GetUpperBoundValue() - Range.GetLowerBoundValue();
		return FMath::Max(0, FFrameRate::TransformTime(FFrameTime(Duration),
			MovieScene->GetTickResolution(), TargetFrameRate).CeilToFrame().Value);
	}

	USplineComponent* FAnimGenOfflineHelpers::FindSplineComponentForPathTrack(const UMovieScene3DPathTrack* PathTrack, UWorld* World)
	{
		if (!PathTrack)
		{
			return nullptr;
		}

		const UMovieScene* MovieScene = PathTrack->GetTypedOuter<UMovieScene>();
		if (!MovieScene)
		{
			return nullptr;
		}

		const UMovieSceneSequence* Sequence = MovieScene->GetTypedOuter<UMovieSceneSequence>();
		if (!World || !Sequence)
		{
			return nullptr;
		}

		const TArray<UMovieSceneSection*>& AllSections = PathTrack->GetAllSections();
		if (AllSections.Num() == 0)
		{
			return nullptr;
		}

		const UMovieScene3DPathSection* PathSection = Cast<UMovieScene3DPathSection>(AllSections[0]);
		if (!PathSection)
		{
			return nullptr;
		}

		FMovieSceneObjectBindingID SplineBindingID = PathSection->GetConstraintBindingID();

		TArray<UObject*, TInlineAllocator<1>> BoundObjects;
		UE::UniversalObjectLocator::FResolveParams ResolveParams;
		ResolveParams.Context = World;
		Sequence->LocateBoundObjects(SplineBindingID.GetGuid(), ResolveParams, nullptr, BoundObjects);

		for (UObject* BoundObject : BoundObjects)
		{
			if (USplineComponent* BoundSplineComponent = Cast<USplineComponent>(BoundObject))
			{
				return BoundSplineComponent;
			}

			if (const AActor* SplineActor = Cast<AActor>(BoundObject))
			{
				if (USplineComponent* FoundSplineComponent = SplineActor->FindComponentByClass<USplineComponent>())
				{
					return FoundSplineComponent;
				}
			}
		}

		return nullptr;
	}

	void FAnimGenOfflineHelpers::GenerateFrameNumbers(const TRange<FFrameNumber>& Range,
	                                                  const FFrameRate& TargetRate,
	                                                  const FFrameRate& TickResolution,
	                                                  TArray<FFrameNumber>& OutFrameNumbers)
	{
		OutFrameNumbers.Reset();

		if (Range.IsEmpty())
		{
			return;
		}

		check(!Range.IsDegenerate());
		check(Range.HasLowerBound() && Range.HasUpperBound());

		// The grid starts at the section's first tick. Each offset uses exact frame-rate conversion.
		const FFrameNumber StartTick = Range.GetLowerBoundValue();
		const FFrameNumber EndTick = Range.GetUpperBoundValue();
		const int32 NumFrames = FMath::Max(0, FFrameRate::TransformTime(
			FFrameTime(EndTick - StartTick), TickResolution, TargetRate).CeilToFrame().Value);
		OutFrameNumbers.Reserve(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const FFrameNumber Offset = FFrameRate::TransformTime(FFrameTime(FrameIndex), TargetRate, TickResolution).RoundToFrame();
			OutFrameNumbers.Add(FMath::Min(StartTick + Offset, EndTick - 1));
		}
	}

	UMovieSceneFloatTrack* FAnimGenOfflineHelpers::FindFloatTrack(const UMovieScene* MovieScene, const FGuid& BindingGuid, const FName& PropertyName)
	{
		if (!MovieScene)
		{
			return nullptr;
		}

		for (UMovieSceneTrack* Track : MovieScene->FindTracks(UMovieSceneFloatTrack::StaticClass(), BindingGuid))
		{
			UMovieSceneFloatTrack* FloatTrack = Cast<UMovieSceneFloatTrack>(Track);
			if (FloatTrack && FloatTrack->GetPropertyName() == PropertyName)
			{
				return FloatTrack;
			}
		}

		return nullptr;
	}

	UMovieSceneFloatTrack* FAnimGenOfflineHelpers::FindOrCreateFloatTrack(UMovieScene* MovieScene, const FGuid& BindingGuid,
	                                                                      const FName& PropertyName)
	{
		// Try to find it.
		UMovieSceneFloatTrack* FloatTrack = FindFloatTrack(MovieScene, BindingGuid, PropertyName);
		if (FloatTrack)
		{
			return FloatTrack;
		}

		if (!MovieScene)
		{
			return nullptr;
		}

		// We can't find it, so create it.
		UMovieSceneFloatTrack* NewTrack = MovieScene->AddTrack<UMovieSceneFloatTrack>(BindingGuid);
		NewTrack->SetPropertyNameAndPath(PropertyName, PropertyName.ToString());
		return NewTrack;
	}

	FGuid FAnimGenOfflineHelpers::FindGuidForActor(const ULevelSequence& LevelSequence, const AActor* Actor)
	{
		using namespace UE::MovieScene;

		if (!Actor)
		{
			return FGuid();
		}

		UMovieScene* MovieScene = LevelSequence.GetMovieScene();
		if (!MovieScene)
		{
			return FGuid();
		}

		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);

			TArray<UObject*, TInlineAllocator<1>> BoundObjects;
			UniversalObjectLocator::FResolveParams ResolveParams;
			ResolveParams.Context = Actor->GetWorld();
			LevelSequence.LocateBoundObjects(Possessable.GetGuid(), ResolveParams, nullptr, BoundObjects);
			if (BoundObjects.Num() > 0)
			{
				const AActor* FoundActor = Cast<AActor>(BoundObjects[0]);
				if (FoundActor == Actor)
				{
					return Possessable.GetGuid();
				}
			}
		}

		// Spawnable bindings aren't in BindingReferences, so LocateBoundObjects never matches them. Read
		// the spawn annotation instead, checking its originating sequence to avoid a stale GUID across sequences.
		const TOptional<FMovieSceneSpawnableAnnotation> Annotation = FMovieSceneSpawnableAnnotation::Find(const_cast<AActor*>(Actor));
		if (Annotation.IsSet() && Annotation->OriginatingSequence.Get() == &LevelSequence)
		{
			return Annotation->ObjectBindingID;
		}

		return FGuid();
	}

	UMovieScene3DTransformTrack* FAnimGenOfflineHelpers::CreateTransformTrack(UMovieScene* MovieScene, const FGuid& BindingGuid)
	{
		if (!MovieScene)
		{
			return nullptr;
		}

		UMovieScene3DTransformTrack* TransformTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(BindingGuid);
#if WITH_EDITORONLY_DATA
		TransformTrack->SetDisplayName(LOCTEXT("TransformTrackName", "Transform"));
#endif
		TransformTrack->SetPropertyNameAndPath(TEXT("Transform"), TEXT("Transform"));

		return TransformTrack;
	}

	int32 FAnimGenOfflineHelpers::FindGridFrameIndex(FFrameNumber Tick,
	                                                 FFrameNumber GridStartTick,
	                                                 int32 NumGridFrames,
	                                                 FFrameRate TickResolution,
	                                                 FFrameRate GridFrameRate)
	{
		if (NumGridFrames <= 0)
		{
			return INDEX_NONE;
		}

		const FFrameTime RelativeTime = FFrameTime(Tick) - FFrameTime(GridStartTick);
		int32 FrameIndex = FFrameRate::TransformTime(RelativeTime, TickResolution, GridFrameRate).RoundToFrame().Value;
		if (FrameIndex == NumGridFrames)
		{
			FrameIndex = NumGridFrames - 1;
		}

		return FrameIndex >= 0 && FrameIndex < NumGridFrames ? FrameIndex : INDEX_NONE;
	}

	FGuid FAnimGenOfflineHelpers::FindSplineBinding(const UMovieScene* MovieScene, const USplineComponent& SplineComponent)
	{
		if (!MovieScene)
		{
			return FGuid();
		}

		const AActor* SplineActor = SplineComponent.GetOwner();
		const ULevelSequence* LevelSequence = MovieScene->GetTypedOuter<ULevelSequence>();
		if (!ensure(LevelSequence))
		{
			return FGuid();
		}

		return FindGuidForActor(*LevelSequence, SplineActor);
	}

	FString FAnimGenOfflineHelpers::SecondsToTimeString(double InSeconds)
	{
		const int32 TotalSeconds = FMath::FloorToInt(InSeconds);
		const int32 Hours = TotalSeconds / 3600;
		const int32 Minutes = (TotalSeconds % 3600) / 60;
		const int32 Seconds = TotalSeconds % 60;
		return FString::Printf(TEXT("%02d:%02d:%02d"), Hours, Minutes, Seconds);
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
