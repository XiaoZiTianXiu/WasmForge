// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/MovieSceneStitchMixerExtensions.h"

#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Sections/MovieSceneStitchAnimSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneStitchMixerExtensions)

UMovieSceneAnimMixerSectionAsyncResult* UMovieSceneStitchMixerExtensions::AddStitchSectionAsync(
	UMovieSceneAnimationMixerTrack* Track,
	int32 LayerIndex,
	int32 StartFrame,
	UPoseSearchDatabase* Database)
{
	using namespace UE::MovieSceneAnimMixerScripting;
	FFrameNumber StartTick;
	return AddToLayerAsync<UMovieSceneAnimMixerSectionAsyncResult, UMovieSceneSection>(TEXT("AddStitchSection"), Track, LayerIndex,
		EMixerLayerItem::Section, NSLOCTEXT("MovieSceneStitchMixerExtensions", "AddStitchSection", "Add Stitch Animation"),
		[Track, StartFrame, Database, &StartTick](FString& OutError)
		{
			return FindOwningBinding(Track, OutError).IsValid()
				&& CanReferenceAsset(Track, Database, OutError)
				&& DisplayFrameToTick(Track, StartFrame, UE::MovieScene::MixerStitchSectionDurationSeconds, StartTick, OutError);
		},
		[Track, LayerIndex, Database, &StartTick](FString& OutError) -> UMovieSceneSection*
		{
			UMovieSceneStitchAnimSection* Section = UE::MovieScene::MakeMixerStitchSection(*Track, *Database, StartTick);
			if (!Section)
			{
				OutError = TEXT("unable to create a Stitch section for the mixer track");
				return nullptr;
			}
			Section->SetRowIndex(LayerIndex);
			Track->UMovieSceneTrack::AddSection(*Section);
			return Section;
		});
}
