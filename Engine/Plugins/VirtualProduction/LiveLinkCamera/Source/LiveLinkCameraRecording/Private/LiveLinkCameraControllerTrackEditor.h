// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "KeyframeTrackEditor.h"
#include "MovieSceneLiveLinkCameraControllerTrack.h"

/** A property track editor for Live Link Camera Controller properties. */
class FLiveLinkCameraControllerTrackEditor : public FKeyframeTrackEditor<UMovieSceneLiveLinkCameraControllerTrack>
{
public:

	FLiveLinkCameraControllerTrackEditor(TSharedRef<ISequencer> InSequencer)
		: FKeyframeTrackEditor<UMovieSceneLiveLinkCameraControllerTrack>(InSequencer)
	{
	}

	/**
	* Creates an instance of this class.  Called by a sequencer
	*
	* @param OwningSequencer The sequencer instance to be used by this tool
	* @return The new instance of this class
	*/
	static TSharedRef<ISequencerTrackEditor> CreateTrackEditor(TSharedRef<ISequencer> OwningSequencer);

public:

	//~ Begin ISequencerTrackEditor interface
	virtual FText GetDisplayName() const override;
	virtual bool SupportsSequence(UMovieSceneSequence* InSequence) const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneTrack> Type) const override;
	//~ End ISequencerTrackEditor interface
};