// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioControlBusBaseTrackEditor.h"
#include "ISequencer.h"
#include "ISequencerTrackEditor.h"

#define UE_API AUDIOMODULATIONEDITOR_API

// Custom section interface for UMovieSceneAudioControlBusMixSection to let us disable deleting the section
// Control bus mix sections are infinite and have a 1:1 relationship to the track so users should delete the entire tracks if they need to
class FAudioControlBusMixSection : public FSequencerSection
{
public:
	explicit FAudioControlBusMixSection(UMovieSceneSection& InSection)
		: FSequencerSection(InSection)
	{
	}

	virtual bool IsDeletable() const override { return false; }
};

class FAudioControlBusMixTrackEditor
	: public FAudioControlBusBaseTrackEditor
{
public:
	/**
	* Constructor
	*
	* @param InSequencer The sequencer instance to be used by this tool
	*/
	UE_API FAudioControlBusMixTrackEditor(TSharedRef<ISequencer> InSequencer);

	/** Virtual destructor. */
	UE_API virtual ~FAudioControlBusMixTrackEditor();

	/**
	 * Creates an instance of this class.  Called by a sequencer
	 *
	 * @param OwningSequencer The sequencer instance to be used by this tool
	 * @return The new instance of this class
	 */
	static UE_API TSharedRef<ISequencerTrackEditor> CreateTrackEditor(TSharedRef<ISequencer> OwningSequencer);

	// ISequencerTrackEditor interface

	UE_API virtual FText GetDisplayName() const override;
	UE_API virtual void BuildAddTrackMenu(FMenuBuilder& MenuBuilder) override;
	UE_API virtual bool SupportsType(TSubclassOf<UMovieSceneTrack> Type) const override;
	UE_API virtual bool SupportsSequence(UMovieSceneSequence* InSequence) const override;
	UE_API virtual bool HandleAssetAdded(UObject* Asset, const FGuid& TargetObjectGuid) override;
	UE_API virtual const FSlateBrush* GetIconBrush() const override;
	UE_API virtual TSharedRef<ISequencerSection> MakeSectionInterface(UMovieSceneSection& SectionObject, UMovieSceneTrack& Track, FGuid ObjectBinding) override;

private:
	/** Add new control bus mix track to sequence */
	UE_API void AddControlBusAssetTrackToSequence(const FAssetData& InAssetData) override;

};

#undef UE_API