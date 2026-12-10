// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DaySequenceTrack.h"
#include "Sections/MovieSceneSubSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DaySequenceTrack)

#define LOCTEXT_NAMESPACE "DaySequenceTrack"

UDaySequenceTrack::UDaySequenceTrack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedBlendTypes.Add(EMovieSceneBlendType::Absolute);
#if WITH_EDITORONLY_DATA
	DisplayName = LOCTEXT("TrackName", "Subsequences");
#endif
}

UMovieSceneSection* UDaySequenceTrack::CreateNewSection()
{
	// Force all sections created to inherit object flags from its parent track.
	// TODO: Consider making an AddSequence interface with explicit ObjectFlags support for UMovieSceneSubTrack.
	return NewObject<UMovieSceneSubSection>(this, NAME_None, GetFlags());
}

#if WITH_EDITORONLY_DATA
FText UDaySequenceTrack::GetDisplayName() const
{
	return DisplayName;
}
#endif

#undef LOCTEXT_NAMESPACE

