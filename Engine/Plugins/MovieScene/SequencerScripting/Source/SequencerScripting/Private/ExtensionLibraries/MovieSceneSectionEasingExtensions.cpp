// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionEasingExtensions.h"
#include "MovieSceneSection.h"
#include "SequencerScriptingAccess.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneSectionEasingExtensions)

int32 UMovieSceneSectionEasingExtensions::GetEaseInDuration(UMovieSceneSection* Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot get ease-in duration on a null section")))
	{
		return 0;
	}
	return Section->Easing.GetEaseInDuration();
}

int32 UMovieSceneSectionEasingExtensions::GetEaseOutDuration(UMovieSceneSection* Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot get ease-out duration on a null section")))
	{
		return 0;
	}
	return Section->Easing.GetEaseOutDuration();
}

void UMovieSceneSectionEasingExtensions::SetEaseInDuration(UMovieSceneSection* Section, int32 InDuration)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, true, TEXT("Cannot set ease-in duration on a null section")))
	{
		return;
	}
	if (InDuration < 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Ease-in duration must be non-negative"));
		return;
	}
	Section->Modify();
	Section->Easing.bManualEaseIn = true;
	Section->Easing.ManualEaseInDuration = InDuration;
}

void UMovieSceneSectionEasingExtensions::SetEaseOutDuration(UMovieSceneSection* Section, int32 InDuration)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, true, TEXT("Cannot set ease-out duration on a null section")))
	{
		return;
	}
	if (InDuration < 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Ease-out duration must be non-negative"));
		return;
	}
	Section->Modify();
	Section->Easing.bManualEaseOut = true;
	Section->Easing.ManualEaseOutDuration = InDuration;
}
