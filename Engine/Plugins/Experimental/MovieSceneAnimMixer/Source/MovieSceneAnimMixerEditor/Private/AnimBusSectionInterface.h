// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencerSection.h"
#include "Templates/SharedPointer.h"

class UMovieSceneAnimBusSection;
class UMovieSceneAnimationMixerTrack;
class FMenuBuilder;
class ISequencer;

namespace UE::Sequencer
{

// Section interface for bus sections in Animation Mixer tracks.
// Inherits from FSequencerSection for proper background rendering,
// and adds bus-specific title and context menu.
class FAnimBusSectionInterface
	: public FSequencerSection
	, public TSharedFromThis<FAnimBusSectionInterface>
{
public:
	FAnimBusSectionInterface(UMovieSceneSection& InSection, UMovieSceneTrack& InTrack, FGuid InObjectBinding, TWeakPtr<ISequencer> InSequencer);

	virtual const FSlateBrush* GetIconBrush() const override;
	virtual FText GetSectionTitle() const override;
	virtual FText GetSectionToolTip() const override;
	virtual bool SectionIsResizable() const override { return true; }
	virtual bool IsDeletable() const override { return true; }
	virtual void BuildSectionContextMenu(FMenuBuilder& MenuBuilder, const FGuid& ObjectBinding) override;

private:
	void PopulateChangeBusMenu(FMenuBuilder& MenuBuilder);
	/** Returns false, after notifying the user, when the bus cannot be read without a dependency cycle. */
	bool ChangeBusName(FName NewBusName);

	UMovieSceneAnimBusSection* GetBusSection() const;
	UMovieSceneAnimationMixerTrack* GetMixerTrack() const;

	TWeakObjectPtr<UMovieSceneTrack> WeakTrack;
	TWeakPtr<ISequencer> WeakSequencer;
	FGuid ObjectBindingId;
};

} // namespace UE::Sequencer
