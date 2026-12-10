// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerTransitionExtensions.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerTransitionExtensions)

namespace
{
	// bAllowDetached accepts a transition the track has already dropped, as happens when its sections stop
	// overlapping; the track must still be its outer.
	bool CheckTransitionAccess(UMovieSceneAnimTransitionSectionBase* Transition, bool bRequireWritable, bool bAllowDetached = false)
	{
		if (!Transition)
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Cannot access a null animation mixer transition"));
			return false;
		}
		if (!IsValid(Transition))
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Invalid animation mixer transition"));
			return false;
		}

		UMovieSceneAnimationMixerTrack* Track = Cast<UMovieSceneAnimationMixerTrack>(Transition->GetOuter());
		if (!Track || !IsValid(Track) || (!bAllowDetached && !Track->GetAllSections().Contains(Transition)))
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The transition does not belong to a live animation mixer track"));
			return false;
		}
		if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, bRequireWritable))
		{
			return false;
		}
		if (bRequireWritable && Transition->IsReadOnly())
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The transition is read-only"));
			return false;
		}
		return true;
	}

	bool CheckTransitionEndpoint(const UMovieSceneAnimTransitionSectionBase* Transition, UMovieSceneSection* Endpoint)
	{
		const UMovieSceneAnimationMixerTrack* Track = CastChecked<UMovieSceneAnimationMixerTrack>(Transition->GetOuter());
		if (!Endpoint || !IsValid(Endpoint) || Endpoint->GetOuter() != Track || !Track->GetAllSections().Contains(Endpoint))
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The transition endpoint does not belong to its animation mixer track"));
			return false;
		}
		return true;
	}
}

FText UMovieSceneAnimMixerTransitionExtensions::GetTransitionDisplayName(UMovieSceneAnimTransitionSectionBase* Transition)
{
	if (!CheckTransitionAccess(Transition, false) || !Transition)
	{
		return FText::GetEmpty();
	}

	return Transition->GetTransitionDisplayName();
}

bool UMovieSceneAnimMixerTransitionExtensions::IsTransitionValid(UMovieSceneAnimTransitionSectionBase* Transition)
{
	if (!CheckTransitionAccess(Transition, false) || !Transition)
	{
		return false;
	}

	return Transition->IsValid();
}

UMovieSceneSection* UMovieSceneAnimMixerTransitionExtensions::GetFromSection(UMovieSceneAnimTransitionSectionBase* Transition)
{
	if (!CheckTransitionAccess(Transition, false) || !Transition)
	{
		return nullptr;
	}
	if (!CheckTransitionEndpoint(Transition, Transition->FromSection))
	{
		return nullptr;
	}

	return Transition->FromSection;
}

UMovieSceneSection* UMovieSceneAnimMixerTransitionExtensions::GetToSection(UMovieSceneAnimTransitionSectionBase* Transition)
{
	if (!CheckTransitionAccess(Transition, false) || !Transition)
	{
		return nullptr;
	}
	if (!CheckTransitionEndpoint(Transition, Transition->ToSection))
	{
		return nullptr;
	}

	return Transition->ToSection;
}

UMovieSceneAnimTransitionSectionBase* UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(
	UMovieSceneAnimTransitionSectionBase* Transition,
	TSubclassOf<UMovieSceneAnimTransitionSectionBase> NewTransitionClass)
{
	if (!CheckTransitionAccess(Transition, true, true) || !Transition)
	{
		return nullptr;
	}

	if (!NewTransitionClass)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("ChangeTransitionType: NewTransitionClass is a null class"));
		return nullptr;
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::IsClassVisible(NewTransitionClass.Get()))
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The transition class is not visible in this editor"));
		return nullptr;
	}
	if (NewTransitionClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The transition class must be nonabstract"));
		return nullptr;
	}

	// No change needed if already the requested type
	if (Transition->GetClass() == NewTransitionClass)
	{
		return Transition;
	}

	UMovieSceneAnimationMixerTrack* MixerTrack = CastChecked<UMovieSceneAnimationMixerTrack>(Transition->GetOuter());
	if (!Transition->FromSection || !Transition->ToSection
		|| Transition->FromSection->GetOuter() != MixerTrack
		|| Transition->ToSection->GetOuter() != MixerTrack
		|| !MixerTrack->GetAllSections().Contains(Transition->FromSection)
		|| !MixerTrack->GetAllSections().Contains(Transition->ToSection))
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("ChangeTransitionType requires a valid transition between sections on its mixer track"));
		return nullptr;
	}

	// A detached transition is only acted on while the track holds no other transition for its sections.
	const bool bDetached = !MixerTrack->GetAllSections().Contains(Transition);
	if (bDetached && MixerTrack->FindTransitionForPair(Transition->FromSection, Transition->ToSection))
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The transition does not belong to a live animation mixer track"));
		return nullptr;
	}

	// Preserve data from the old transition before removal
	UMovieSceneSection* FromSection = Transition->FromSection;
	UMovieSceneSection* ToSection = Transition->ToSection;

	// Copy blend channel data before RemoveSection potentially invalidates it
	TOptional<FMovieSceneFloatChannel> CopiedBlendChannel;
	if (const FMovieSceneFloatChannel* OldBlendChannel = Transition->GetBlendWeightChannel())
	{
		CopiedBlendChannel = *OldBlendChannel;
	}

	// One undo step covers the removal and the replacement. A failed replacement puts the original back, and
	// cancels the transaction only when this call opened it.
	const bool bOwnsTransaction = !GEditor || !GEditor->IsTransactionActive();
	FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerTransitionExtensions", "ChangeTransitionType", "Change Transition Type"));

	// Remove the old transition from the track
	MixerTrack->Modify();
	if (!bDetached)
	{
		MixerTrack->UMovieSceneTrack::RemoveSection(*Transition);
	}

	// Create the replacement transition
	UMovieSceneAnimTransitionSectionBase* NewTransition = MixerTrack->CreateTransitionSectionOfType(FromSection, ToSection, NewTransitionClass);
	if (!NewTransition)
	{
		// The original transition goes back so a failed change leaves the sections' transition intact.
		MixerTrack->UMovieSceneTrack::AddSection(*Transition);
		if (bOwnsTransaction)
		{
			Transaction.Cancel();
		}
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("ChangeTransitionType: failed to create new transition (sections may no longer overlap)"));
		return nullptr;
	}

	// Copy saved blend weight channel data to the new transition
	const FMovieSceneFloatChannel* NewBlendChannel = NewTransition->GetBlendWeightChannel();
	if (CopiedBlendChannel.IsSet() && NewBlendChannel)
	{
		FMovieSceneFloatChannel* MutableNewChannel = const_cast<FMovieSceneFloatChannel*>(NewBlendChannel);
		*MutableNewChannel = CopiedBlendChannel.GetValue();
	}
	else
	{
		NewTransition->InitializeDefaultCurve();
	}

	return NewTransition;
}
