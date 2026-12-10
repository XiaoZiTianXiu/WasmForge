// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneSubAssemblyTrack.h"

#include "MovieSceneSubAssemblySection.h"

#define LOCTEXT_NAMESPACE "MovieSceneSubAssemblyTrack"

UMovieSceneSubAssemblyTrack::UMovieSceneSubAssemblyTrack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UMovieSceneSection* UMovieSceneSubAssemblyTrack::CreateNewSection()
{
	return NewObject<UMovieSceneSubAssemblySection>(this, NAME_None, RF_Transactional);
}

bool UMovieSceneSubAssemblyTrack::IsSubsequenceTrack() const
{
	return TrackType == ESubAssemblyTrackType::SubsequenceTrack;
}

bool UMovieSceneSubAssemblyTrack::IsCinematicShotTrack() const
{
	return TrackType == ESubAssemblyTrackType::CinematicShotTrack;
}

#if WITH_EDITOR
FText UMovieSceneSubAssemblyTrack::GetDefaultDisplayName() const
{
	return IsSubsequenceTrack() ? LOCTEXT("SubsequenceTrackName", "Subsequences") : LOCTEXT("ShotTrackName", "Shots");
}

FName UMovieSceneSubAssemblyTrack::GetTrackIconBrush() const
{
	return IsSubsequenceTrack() ? TEXT("Sequencer.Tracks.Sub") : TEXT("Sequencer.Tracks.CinematicShot");
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
