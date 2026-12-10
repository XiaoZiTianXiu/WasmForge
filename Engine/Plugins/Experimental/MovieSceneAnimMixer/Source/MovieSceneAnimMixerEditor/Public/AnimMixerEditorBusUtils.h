// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "MovieSceneMixedAnimationTarget.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"

class FText;
class ISequencer;
class UMovieSceneAnimBusSection;
class UMovieSceneAnimationMixerTrack;
class UObject;

// Editor-side bus utilities that require ISequencer for binding resolution.
namespace AnimMixerEditorBusUtils
{
	// Gather all mixer tracks across the sequence hierarchy that are bound to
	// the same object as the given track. Resolves the track's binding through
	// the compiled hierarchy (not just the focused sequence) so this works
	// correctly for tracks in any sub-sequence.
	MOVIESCENEANIMMIXEREDITOR_API TArray<UMovieSceneAnimationMixerTrack*> GatherMixerTracksForSameObject(
		UMovieSceneAnimationMixerTrack* Track, ISequencer& Sequencer);

	// Gather the mixer tracks bus checks consider together with Track: those bound to the same object across the
	// hierarchy of a Sequencer showing Track's sequence, or, with no such Sequencer, the mixer tracks of Track's own
	// binding. Track itself is always included.
	MOVIESCENEANIMMIXEREDITOR_API TArray<UMovieSceneAnimationMixerTrack*> GatherMixerTracksForSameObject(
		UMovieSceneAnimationMixerTrack* Track, ISequencer* Sequencer);

	// Gather all mixer tracks bound to the given object across the sequence
	// hierarchy. Use when no track exists yet to resolve a binding from.
	MOVIESCENEANIMMIXEREDITOR_API TArray<UMovieSceneAnimationMixerTrack*> GatherMixerTracksForBoundObject(
		UObject* BoundObject, ISequencer& Sequencer);

	// Gather the bus names (targets and sections) referenced by the given mixer
	// tracks, sorted. Buses are scoped per bound object, so pass the tracks for a
	// single character (see GatherMixerTracksForSameObject) to get the buses
	// relevant to that character rather than every bus in the sequence.
	MOVIESCENEANIMMIXEREDITOR_API TArray<FName> GatherBusNamesFromTracks(TArrayView<UMovieSceneAnimationMixerTrack* const> MixerTracks);

	// Add a bus section reading BusName to Track on RowIndex, or on the next free row for INDEX_NONE, as the layer's
	// add menu does. When Sequencer has evaluated a bus with root motion, the section gets Root Motion Settings in
	// world space. Returns null, adding nothing, when the read would create a bus cycle; OutError then says why.
	// The caller owns the transaction.
	MOVIESCENEANIMMIXEREDITOR_API UMovieSceneAnimBusSection* AddBusSection(
		UMovieSceneAnimationMixerTrack* Track,
		int32 RowIndex,
		FName BusName,
		ISequencer* Sequencer,
		FText* OutError = nullptr);

	// Make a bus section read BusName. Returns false, changing nothing, when that would create a bus cycle; OutError
	// then says why. The caller owns the transaction.
	MOVIESCENEANIMMIXEREDITOR_API bool SetBusSectionBus(
		UMovieSceneAnimBusSection& Section,
		FName BusName,
		ISequencer* Sequencer,
		FText* OutError = nullptr);

	// Set Track's animation target. Returns false, restoring the previous target, when the change leaves the bus
	// topology of Track's object invalid; OutError then has the first problem found. The caller owns the transaction.
	MOVIESCENEANIMMIXEREDITOR_API bool SetMixedAnimationTarget(
		UMovieSceneAnimationMixerTrack& Track,
		TInstancedStruct<FMovieSceneMixedAnimationTarget> Target,
		ISequencer* Sequencer,
		FText* OutError = nullptr);
}
