// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneVectorTrackExtensions.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "SequencerScriptingAccess.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneVectorTrackExtensions)

void UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(UMovieSceneFloatVectorTrack* Track, int32 InNumChannelsUsed)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetNumChannelsUsed on a null track")))
	{
		return;
	}
	if (InNumChannelsUsed < 2 || InNumChannelsUsed > 4)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A vector track uses 2, 3 or 4 channels"));
		return;
	}

	Track->Modify();

	Track->SetNumChannelsUsed(InNumChannelsUsed);
}


int32 UMovieSceneFloatVectorTrackExtensions::GetNumChannelsUsed(UMovieSceneFloatVectorTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetNumChannelsUsed on a null track")))
	{
		return -1;
	}

	return Track->GetNumChannelsUsed();
}

void UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(UMovieSceneDoubleVectorTrack* Track, int32 InNumChannelsUsed)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetNumChannelsUsed on a null track")))
	{
		return;
	}
	if (InNumChannelsUsed < 2 || InNumChannelsUsed > 4)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A vector track uses 2, 3 or 4 channels"));
		return;
	}

	Track->Modify();

	Track->SetNumChannelsUsed(InNumChannelsUsed);
}


int32 UMovieSceneDoubleVectorTrackExtensions::GetNumChannelsUsed(UMovieSceneDoubleVectorTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetNumChannelsUsed on a null track")))
	{
		return -1;
	}

	return Track->GetNumChannelsUsed();
}


