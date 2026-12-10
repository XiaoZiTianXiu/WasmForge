// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Layout/Visibility.h"
#include "Templates/SharedPointer.h"

class ISequencer;
class UMovieSceneSection;
struct FMovieSceneChannel;
struct FToolMenuSection;
namespace UE::Sequencer { class FChannelModel; }

namespace UE::ControlRig::SimpleView
{

/**
 * Resolves the section a channel's track routes its keys to. A section owned channel keys onto its own
 * section whatever the track routes, so the result only says where keys land once IsSectionOwnedChannel
 * has ruled that out.
 */
UMovieSceneSection* ResolveSectionToKey(UMovieSceneSection& InChannelSection, const FMovieSceneChannel* const InChannel);

/**
 * @return true when the section owns the channel, so nothing routes its keys. Only the transform section's
 *         weight channel and a Control Rig channel with no control meta data qualify.
 */
bool IsSectionOwnedChannel(UMovieSceneSection& InChannelSection, const FMovieSceneChannel* const InChannel);

/** Registers the Control Rig extensions to the sequencer simple view, for the lifetime of the Control Rig editor module */
class FSequencerSimpleViewExtension
{
public:
	static void Register();
	static void Unregister();

private:
	static void AddSequencerToolbarMenuExtension();
	static void RemoveSequencerToolbarMenuExtension();

	static void AddAnimLayersComboBox(FToolMenuSection& InSection);

	static bool SupportsAnimLayerComboBox(const TWeakPtr<ISequencer> InWeakSequencer);
	static EVisibility GetAnimLayerComboBoxVisibility(const TWeakPtr<ISequencer> InWeakSequencer);

	static void AddSequencerSimpleViewChannelFilters();
	static void RemoveSequencerSimpleViewChannelFilters();

	static bool IsChannelVisibleForAnimLayers(ISequencer& InSequencer, const Sequencer::FChannelModel& InChannelModel);
	static bool IsChannelVisibleForAnimDetails(ISequencer& InSequencer, const Sequencer::FChannelModel& InChannelModel);

	static void OnAnimDetailsSelectionChanged();
	static void OnAnimDetailsOptionChanged(const FName InPropertyName);

	static void AddAdditionalSelectedViewModels();
	static void RemoveAdditionalSelectedViewModels();
};

} // namespace UE::ControlRig::SimpleView
