// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneMixedControlRigEditorLibrary.h"

#include "ControlRigAssetReference.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneMixedControlRigEditorLibrary)


UMovieSceneTrack* UMovieSceneMixedControlRigEditorLibrary::FindOrCreateControlRigTrackInMixerLayer(
	ULevelSequence* LevelSequence,
	const UClass* ControlRigClass,
	const FMovieSceneBindingProxy& InBinding,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	int32 LayerIndex,
	bool bIsLayeredControlRig)
{
	if (!MixerTrack)
	{
		FFrame::KismetExecutionMessage(TEXT("FindOrCreateControlRigTrackInMixerLayer: MixerTrack is null."), ELogVerbosity::Error);
		return nullptr;
	}
	// Bounded at both ends. LayerIndex flows to GetOrCreateLayer, which does
	// Layers.SetNum(RowIndex + 1) for any index past the end - so an arbitrary
	// script-supplied value either allocates proportionally to that value (a
	// billion entries is ~8GB of TObjectPtr) or, at MAX_int32, overflows the +1 to
	// INT_MIN and drives SetNum negative. Allowing at most one past the current
	// count means the index either names an existing layer or appends a single one,
	// which is the only sane meaning here and also avoids leaving null gaps behind.
	const int32 LayerCount = MixerTrack->GetLayers().Num();
	if (LayerIndex < 0 || LayerIndex > LayerCount)
	{
		FFrame::KismetExecutionMessage(
			*FString::Printf(
				TEXT("FindOrCreateControlRigTrackInMixerLayer: LayerIndex %d is out of range - must be 0..%d (an existing layer, or %d to append one)."),
				LayerIndex, LayerCount, LayerCount),
			ELogVerbosity::Error);
		return nullptr;
	}
	// Validated here so the caller gets a diagnostic. AddControlRigToBinding also
	// rejects a bad class, but does so silently - every other rejection in this
	// function logs, and a null return with no log line is the hardest kind to debug.
	if (!ControlRigClass || !ControlRigClass->IsChildOf(UControlRig::StaticClass()))
	{
		FFrame::KismetExecutionMessage(
			TEXT("FindOrCreateControlRigTrackInMixerLayer: ControlRigClass is null or is not a UControlRig subclass."),
			ELogVerbosity::Error);
		return nullptr;
	}
	UMovieScene* MovieScene = InBinding.Sequence ? InBinding.Sequence->GetMovieScene() : nullptr;
	if (!LevelSequence || !MovieScene || !InBinding.BindingID.IsValid())
	{
		FFrame::KismetExecutionMessage(
			TEXT("FindOrCreateControlRigTrackInMixerLayer: LevelSequence is null, InBinding.Sequence has no MovieScene, or InBinding.BindingID is invalid."),
			ELogVerbosity::Error);
		return nullptr;
	}
	// The binding is validated against InBinding.Sequence, but everything downstream
	// (AddControlRigToBinding) mutates LevelSequence. If those differ, the validation
	// below says nothing about the sequence actually being modified - reject rather
	// than create the rig against an unvalidated movie scene.
	if (InBinding.Sequence != LevelSequence)
	{
		FFrame::KismetExecutionMessage(
			TEXT("FindOrCreateControlRigTrackInMixerLayer: InBinding.Sequence must be the same sequence as LevelSequence."),
			ELogVerbosity::Error);
		return nullptr;
	}
	const FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID);
	if (!Binding)
	{
		FFrame::KismetExecutionMessage(
			TEXT("FindOrCreateControlRigTrackInMixerLayer: InBinding.BindingID was not found in the sequence's MovieScene."),
			ELogVerbosity::Error);
		return nullptr;
	}

	// MixerTrack must belong to the binding we're adding under, otherwise the CR child
	// track gets registered under InBinding.BindingID while being parented to a mixer
	// track owned by an unrelated binding.
	if (!Binding->GetTracks().Contains(MixerTrack))
	{
		FFrame::KismetExecutionMessage(
			TEXT("FindOrCreateControlRigTrackInMixerLayer: MixerTrack does not belong to InBinding."),
			ELogVerbosity::Error);
		return nullptr;
	}

	// Resolve the rig identity once, the same way the creation path below does, and match
	// against that. Comparing the raw ControlRigClass instead would risk the find step
	// never recognising the track this function itself created - if the reference resolves
	// to a different UClass than the one passed in, every call would add another duplicate.
	FControlRigAssetStrongReference RigRef(const_cast<UClass*>(ControlRigClass));
	const UClass* ResolvedRigClass = RigRef.GetRigClass();
	if (!ResolvedRigClass)
	{
		FFrame::KismetExecutionMessage(
			TEXT("FindOrCreateControlRigTrackInMixerLayer: could not resolve a Control Rig class from ControlRigClass."),
			ELogVerbosity::Error);
		return nullptr;
	}

	// Return an existing rig instead of creating a duplicate, but only when it matches on
	// all three axes that identify it: class, layer, and binding.
	//  - layer: GetAllChildTracks spans every layer, so matching on class alone hands back
	//    a rig from layer 0 when the caller asked for layer 3.
	//  - binding: AddChildTrack registers each child under an ObjectBinding GUID, so a
	//    same-class rig on the right layer can belong to a different binding entirely;
	//    returning it would leave the requested binding with no rig at all.
	{
		TArray<TObjectPtr<UMovieSceneTrack>> ChildTracks;
		MixerTrack->GetAllChildTracks(ChildTracks);
		for (UMovieSceneTrack* Child : ChildTracks)
		{
			UMovieSceneControlRigParameterTrack* ChildRigTrack = Cast<UMovieSceneControlRigParameterTrack>(Child);
			if (ChildRigTrack && ChildRigTrack->GetControlRig() && ChildRigTrack->GetControlRig()->GetClass() == ResolvedRigClass
				&& MixerTrack->GetChildTrackRow(ChildRigTrack) == LayerIndex
				&& Binding->GetTracks().Contains(ChildRigTrack))
			{
				// This path returns before AddControlRigToBinding runs, so the additive
				// validation that normally enforces bIsLayeredControlRig never happens.
				// Returning a rig whose layered state contradicts what the caller asked
				// for would report success for a setup they didn't request, so check it
				// here instead of silently ignoring the flag.
				const bool bExistingIsLayered =
					UControlRigSequencerEditorLibrary::IsLayeredControlRig(ChildRigTrack->GetControlRig());
				if (bExistingIsLayered != bIsLayeredControlRig)
				{
					FFrame::KismetExecutionMessage(
						*FString::Printf(
							TEXT("FindOrCreateControlRigTrackInMixerLayer: a Control Rig of this class already exists on layer %d, but its layered/additive state (%s) does not match the requested bIsLayeredControlRig (%s). Remove it first, or request the matching mode."),
							LayerIndex,
							bExistingIsLayered ? TEXT("true") : TEXT("false"),
							bIsLayeredControlRig ? TEXT("true") : TEXT("false")),
						ELogVerbosity::Error);
					return nullptr;
				}
				return ChildRigTrack;
			}
		}
	}

	// Refuse to overwrite a layer that already holds something else. AddChildTrack ends
	// up in UMovieSceneAnimationMixerLayer::SetChildTrack, which does Sections.Empty()
	// and reassigns ChildTrack - but only detaches that content from the LAYER. The
	// displaced sections/track stay registered on the mixer track and in the MovieScene
	// binding, so the caller would silently lose the layer's animation while orphaned
	// objects remained in the sequence. A CR matching this request was already returned
	// by the find step above, so anything still here is genuinely different content.
	if (const UMovieSceneAnimationMixerLayer* ExistingLayer = MixerTrack->GetLayer(LayerIndex))
	{
		if (!ExistingLayer->IsEmpty())
		{
			FFrame::KismetExecutionMessage(
				*FString::Printf(
					TEXT("FindOrCreateControlRigTrackInMixerLayer: layer %d already holds other content (%d section(s), child track: %s). Clear it or choose an empty layer - adding here would detach that content from the layer while leaving it in the sequence."),
					LayerIndex,
					ExistingLayer->GetSections().Num(),
					ExistingLayer->GetChildTrack() ? TEXT("yes") : TEXT("no")),
				ELogVerbosity::Error);
			return nullptr;
		}
	}

	// Redirect track creation from the default "add as a peer track on the binding" path
	// to "add as a mixer-layer child." AddControlRigToBinding owns CR instantiation,
	// additive-flag application, section creation, edit-mode activation, and selection -
	// re-implementing any of that here would just duplicate ControlRigEditor logic.
	TFunction<UMovieSceneControlRigParameterTrack*(FGuid)> Callback =
		[MixerTrack, LayerIndex](FGuid ObjectBinding) -> UMovieSceneControlRigParameterTrack*
	{
		MixerTrack->Modify();
		return Cast<UMovieSceneControlRigParameterTrack>(
			MixerTrack->AddChildTrack(ObjectBinding, UMovieSceneControlRigParameterTrack::StaticClass(), LayerIndex));
	};

	// RigRef was built above so the find step matches on the same resolved identity.
	return UControlRigSequencerEditorLibrary::AddControlRigToBinding(
		LevelSequence, RigRef, InBinding.BindingID, nullptr, bIsLayeredControlRig, MoveTemp(Callback));
}

UMovieSceneAnimMixerTrackAsyncResult* UMovieSceneMixedControlRigEditorLibrary::AddControlRigToLayerAsync(
	UMovieSceneAnimationMixerTrack* Track,
	int32 LayerIndex,
	TSubclassOf<UControlRig> ControlRigClass,
	bool bIsLayeredControlRig)
{
	using namespace UE::MovieSceneAnimMixerScripting;
	ULevelSequence* LevelSequence = nullptr;
	FGuid Binding;
	return AddToLayerAsync<UMovieSceneAnimMixerTrackAsyncResult, UMovieSceneTrack>(TEXT("AddControlRigToLayer"), Track, LayerIndex,
		EMixerLayerItem::ChildTrack, NSLOCTEXT("MovieSceneMixedControlRigEditorLibrary", "AddControlRigToLayer", "Add Control Rig to Animation Mixer Layer"),
		[Track, ControlRigClass, &LevelSequence, &Binding](FString& OutError)
		{
			const UClass* RigClass = ControlRigClass.Get();
			if (!RigClass || RigClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				OutError = TEXT("the Control Rig class must be a nonabstract Control Rig");
				return false;
			}
			LevelSequence = Track->GetTypedOuter<ULevelSequence>();
			if (!LevelSequence)
			{
				OutError = TEXT("the animation mixer track is not in a level sequence");
				return false;
			}
			// The rig reference check AddControlRigToBinding makes.
			if (!UControlRigSequencerEditorLibrary::IsControlRigReferenceAllowed(LevelSequence, FControlRigAssetStrongReference(const_cast<UClass*>(RigClass)), OutError))
			{
				return false;
			}
			Binding = FindOwningBinding(Track, OutError);
			return Binding.IsValid();
		},
		[Track, LayerIndex, ControlRigClass, bIsLayeredControlRig, &LevelSequence, &Binding](FString& OutError) -> UMovieSceneTrack*
		{
			UMovieSceneTrack* RigTrack = FindOrCreateControlRigTrackInMixerLayer(LevelSequence, ControlRigClass.Get(),
				FMovieSceneBindingProxy(Binding, LevelSequence), Track, LayerIndex, bIsLayeredControlRig);
			if (!RigTrack)
			{
				OutError = TEXT("unable to add the Control Rig to the layer; the log has the reason");
			}
			return RigTrack;
		});
}
