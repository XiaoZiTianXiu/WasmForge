// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "Animation/AnimSequenceBase.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "MovieScene.h"
#include "Misc/FrameNumber.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneAnimMixerScriptingErrors.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerTrackExtensions)

namespace
{
	bool CheckOwnedSection(const UMovieSceneAnimationMixerTrack* Track, UMovieSceneSection* Section, const TCHAR* ArgumentName)
	{
		if (!Section)
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(FString::Printf(TEXT("Cannot access a null animation mixer section (%s)"), ArgumentName));
			return false;
		}
		if (!IsValid(Section))
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Invalid animation mixer section"));
			return false;
		}
		if (Section->GetOuter() != Track || !Track->GetAllSections().Contains(Section))
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The section does not belong to the animation mixer track"));
			return false;
		}
		return true;
	}

	bool CheckOwnedTransition(const UMovieSceneAnimationMixerTrack* Track, UMovieSceneAnimTransitionSectionBase* Transition)
	{
		return CheckOwnedSection(Track, Transition, TEXT("Transition"))
			&& CheckOwnedSection(Track, Transition->FromSection, TEXT("Transition.FromSection"))
			&& CheckOwnedSection(Track, Transition->ToSection, TEXT("Transition.ToSection"));
	}
}

TArray<UMovieSceneAnimationMixerLayer*> UMovieSceneAnimMixerTrackExtensions::GetLayers(UMovieSceneAnimationMixerTrack* Track)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, false) || !Track)
	{
		return TArray<UMovieSceneAnimationMixerLayer*>();
	}

	TArray<UMovieSceneAnimationMixerLayer*> Result;
	for (const TObjectPtr<UMovieSceneAnimationMixerLayer>& Layer : Track->GetLayers())
	{
		Result.Add(Layer);
	}
	return Result;
}

int32 UMovieSceneAnimMixerTrackExtensions::GetLayerCount(UMovieSceneAnimationMixerTrack* Track)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, false) || !Track)
	{
		return 0;
	}

	return Track->GetLayers().Num();
}

UMovieSceneAnimationMixerLayer* UMovieSceneAnimMixerTrackExtensions::AddLayer(UMovieSceneAnimationMixerTrack* Track)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, true) || !Track)
	{
		return nullptr;
	}

	Track->Modify();
	return Track->InsertLayer(Track->GetLayers().Num());
}

UMovieSceneAnimationMixerLayer* UMovieSceneAnimMixerTrackExtensions::InsertLayer(UMovieSceneAnimationMixerTrack* Track, int32 Index)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, true) || !Track)
	{
		return nullptr;
	}
	if (Index < 0)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Layer insertion index must be nonnegative"));
		return nullptr;
	}

	Track->Modify();
	return Track->InsertLayer(Index);
}

void UMovieSceneAnimMixerTrackExtensions::RemoveLayer(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, true) || !Track)
	{
		return;
	}
	if (!Track->GetLayers().IsValidIndex(LayerIndex))
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Layer index must be between zero and the layer count minus one"));
		return;
	}

	FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerTrackExtensions", "RemoveLayer", "Remove Animation Mixer Layer"));
	Track->RemoveLayer(LayerIndex);
}

UAsyncFunctionResultVoid* UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(UMovieSceneAnimationMixerTrack* Track, int32 FromIndex, int32 ToIndex)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (FString AccessError; !IsTrackAccessible(Track, true, AccessError) || !Track)
	{
		Result->SetError(AccessError);
		return Result;
	}
	if (!Track->GetLayers().IsValidIndex(FromIndex) || !Track->GetLayers().IsValidIndex(ToIndex))
	{
		Result->SetError(TEXT("MoveLayer: both layer indices must be between zero and the layer count minus one"));
		return Result;
	}

	if (FromIndex != ToIndex)
	{
		FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerTrackExtensions", "MoveLayer", "Move Animation Mixer Layer"));
		Track->MoveLayer(FromIndex, ToIndex);
	}
	UE::MovieSceneAnimMixerScripting::CompleteAfterEditorTick(Result);
	return Result;
}

UMovieSceneAnimMixerSectionAsyncResult* UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(
	UMovieSceneAnimationMixerTrack* Track,
	int32 LayerIndex,
	int32 StartFrame,
	UAnimSequenceBase* AnimSequence)
{
	using namespace UE::MovieSceneAnimMixerScripting;
	FFrameNumber StartTick;
	return AddToLayerAsync<UMovieSceneAnimMixerSectionAsyncResult, UMovieSceneSection>(TEXT("AddSkeletalAnimationSection"), Track, LayerIndex,
		EMixerLayerItem::Section, NSLOCTEXT("MovieSceneAnimMixerTrackExtensions", "AddAnimation", "Add Animation"),
		[Track, StartFrame, AnimSequence, &StartTick](FString& OutError)
		{
			return FindOwningBinding(Track, OutError).IsValid()
				&& CanReferenceAsset(Track, AnimSequence, OutError)
				&& DisplayFrameToTick(Track, StartFrame, AnimSequence->GetPlayLength(), StartTick, OutError);
		},
		[Track, LayerIndex, AnimSequence, &StartTick](FString& OutError) -> UMovieSceneSection*
		{
			UMovieSceneSection* Section = Track->AddNewAnimationOnRow(StartTick, AnimSequence, LayerIndex);
			if (!IsValid(Section))
			{
				OutError = TEXT("unable to add an animation section to the mixer track");
				return nullptr;
			}
			return Section;
		});
}

UMovieSceneAnimMixerTrackAsyncResult* UMovieSceneAnimMixerTrackExtensions::AddChildMixerTrackAsync(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex)
{
	using namespace UE::MovieSceneAnimMixerScripting;
	FGuid Binding;
	return AddToLayerAsync<UMovieSceneAnimMixerTrackAsyncResult, UMovieSceneTrack>(TEXT("AddChildMixerTrack"), Track, LayerIndex,
		EMixerLayerItem::ChildTrack, NSLOCTEXT("MovieSceneAnimMixerTrackExtensions", "AddChildMixerTrack", "Add Animation Mixer Child Track"),
		[Track, &Binding](FString& OutError)
		{
			Binding = FindOwningBinding(Track, OutError);
			return Binding.IsValid();
		},
		[Track, LayerIndex, &Binding](FString& OutError) -> UMovieSceneTrack*
		{
			UMovieSceneTrack* ChildTrack = Track->AddChildTrack(Binding, UMovieSceneAnimationMixerTrack::StaticClass(), LayerIndex);
			if (!IsValid(ChildTrack))
			{
				OutError = TEXT("unable to add an animation mixer child track to the layer");
				return nullptr;
			}
			return ChildTrack;
		});
}

TArray<UMovieSceneAnimTransitionSectionBase*> UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(UMovieSceneAnimationMixerTrack* Track, UMovieSceneSection* Section)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, false) || !Track
		|| !CheckOwnedSection(Track, Section, TEXT("Section")))
	{
		return {};
	}

	TArray<UMovieSceneAnimTransitionSectionBase*> Transitions = Track->FindTransitionsForSection(Section);
	for (UMovieSceneAnimTransitionSectionBase* Transition : Transitions)
	{
		if (!CheckOwnedTransition(Track, Transition))
		{
			return {};
		}
	}
	return Transitions;
}

UMovieSceneAnimTransitionSectionBase* UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(UMovieSceneAnimationMixerTrack* Track, UMovieSceneSection* FromSection, UMovieSceneSection* ToSection)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, false) || !Track
		|| !CheckOwnedSection(Track, FromSection, TEXT("FromSection"))
		|| !CheckOwnedSection(Track, ToSection, TEXT("ToSection")))
	{
		return nullptr;
	}

	UMovieSceneAnimTransitionSectionBase* Transition = Track->FindTransitionForPair(FromSection, ToSection);
	if (Transition && !CheckOwnedTransition(Track, Transition))
	{
		return nullptr;
	}
	return Transition;
}

