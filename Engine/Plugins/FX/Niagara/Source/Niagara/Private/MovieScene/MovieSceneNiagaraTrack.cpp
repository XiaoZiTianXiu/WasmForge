// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieScene/MovieSceneNiagaraTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneNiagaraTrack)

void UMovieSceneNiagaraTrack::AddSection(UMovieSceneSection& Section)
{
	Sections.Add(&Section);
}

const TArray<UMovieSceneSection*>& UMovieSceneNiagaraTrack::GetAllSections() const
{
	return Sections;
}

bool UMovieSceneNiagaraTrack::HasSection(const UMovieSceneSection& Section) const
{
	return Sections.Contains(&Section);
}

bool UMovieSceneNiagaraTrack::IsEmpty() const
{
	return Sections.Num() == 0;
}

void UMovieSceneNiagaraTrack::RemoveAllAnimationData()
{
	NotifyAllSectionsRemoved();
	Sections.Empty();
}

void UMovieSceneNiagaraTrack::RemoveSection(UMovieSceneSection& Section)
{
	Sections.Remove(&Section);
}

void UMovieSceneNiagaraTrack::RemoveSectionAt(int32 SectionIndex)
{
	Sections.RemoveAt(SectionIndex);
}

