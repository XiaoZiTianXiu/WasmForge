// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameNumber.h"
#include "MovieScene.h"

class UMovieSceneSection;
class UMovieSceneTrack;
class UMovieScene3DTransformTrack;
class UMovieScene;
class AActor;
class UAnimGenOfflineGeneratorSection;
class ULevelSequence;
class UMovieSceneFloatTrack;
class UMovieScene3DPathTrack;
class USplineComponent;

#define UE_API ANIMGENOFFLINERUNTIME_API

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineHelpers
	{
	public:
		UE_API static UMovieSceneSection* FindActiveSectionAtFrame(const UMovieSceneTrack* Track,
		                                                           const FFrameNumber& FrameNumber);

		UE_API static bool EvaluateTransformAtTime(const UMovieScene3DTransformTrack* TransformTrack,
		                                           const FFrameNumber& FrameNumber,
		                                           FTransform& OutTransform);

		UE_API static TRange<FFrameNumber> GetRangeForBinding(const UMovieScene* MovieScene,
		                                                      const FGuid& BindingGuid);

		UE_API static void SampleTrajectory(const UMovieScene3DTransformTrack* TransformTrack,
		                                    const TRange<FFrameNumber>& Range,
		                                    const FFrameRate& FrameRate,
		                                    TArray<FVector>& OutTranslations,
		                                    TArray<FQuat>& OutRotations);

		UE_API static FString FindNameForBinding(const UMovieScene* MovieScene,
		                                         const FGuid& BindingGuid);

		UE_API static void GetSectionDisplayStartAndEndFrame(const UMovieScene* MovieScene,
		                                                     const UMovieSceneSection& Section,
		                                                     int32& OutStartFrame,
		                                                     int32& OutEndFrame);

		UE_API static double GetSectionDurationSeconds(const UMovieScene* MovieScene,
		                                               const UMovieSceneSection& Section);

		UE_API static TRange<FFrameNumber> CalcSectionRange(const UMovieScene* MovieScene,
		                                                    const FFrameTime& FirstFrameTime,
		                                                    double NumSeconds);

		UE_API static int32 CalcNumFramesForRange(const UMovieScene* MovieScene,
		                                          const TRange<FFrameNumber>& Range,
		                                          FFrameRate TargetFrameRate);

		UE_API static USplineComponent* FindSplineComponentForPathTrack(const UMovieScene3DPathTrack* PathTrack,
		                                                                UWorld* World);

		UE_API static void GenerateFrameNumbers(const TRange<FFrameNumber>& Range,
		                                        const FFrameRate& TargetRate,
		                                        const FFrameRate& TickResolution,
		                                        TArray<FFrameNumber>& OutFrameNumbers);

		UE_API static UMovieSceneFloatTrack* FindFloatTrack(const UMovieScene* MovieScene,
		                                                    const FGuid& BindingGuid,
		                                                    const FName& PropertyName);

		UE_API static UMovieSceneFloatTrack* FindOrCreateFloatTrack(UMovieScene* MovieScene,
		                                                            const FGuid& BindingGuid,
		                                                            const FName& PropertyName);

		UE_API static FGuid FindGuidForActor(const ULevelSequence& LevelSequence,
		                                     const AActor* Actor);

		UE_API static FString SecondsToTimeString(double InSeconds);

		UE_API static UMovieScene3DTransformTrack* CreateTransformTrack(UMovieScene* MovieScene,
		                                                                const FGuid& BindingGuid);

		// The grid frame a tick snaps to, relative to the grid start, or INDEX_NONE outside the grid. A tick on the exclusive
		// end snaps to the last frame.
		UE_API static int32 FindGridFrameIndex(FFrameNumber Tick,
		                                       FFrameNumber GridStartTick,
		                                       int32 NumGridFrames,
		                                       FFrameRate TickResolution,
		                                       FFrameRate GridFrameRate);

		UE_API static FGuid FindSplineBinding(const UMovieScene* MovieScene,
		                                      const USplineComponent& SplineComponent);

		template <typename T>
		static T* FindTrackForBinding(const UMovieScene* MovieScene, const FGuid& BindingGuid)
		{
			if (!ensure(MovieScene))
			{
				return nullptr;
			}

			const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
			if (!Binding)
			{
				return nullptr;
			}

			for (UMovieSceneTrack* Track : Binding->GetTracks())
			{
				if (T* TransformTrack = Cast<T>(Track))
				{
					return TransformTrack;
				}
			}

			return nullptr;
		}
	};
} // namespace UE::AnimGenOffline

#undef UE_API
