// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MVVM/ViewModelPtr.h"

class UMovieSceneSection;
class UMovieSceneTrack;
class ISequencerTrackEditor;
struct FGuid;

namespace UE::Sequencer
{
	class FSectionModel;
	class FViewModel;
	class FSectionModelStorageExtension;
	class IOutlinerExtension;
	struct FViewModelChildren;
}

namespace UE::Sequencer::AnimationMixerHelpers
{
	/**
	 * Lays out sections for the given track: handles both single and multiple section cases
	 */
	void LayoutSections(
		const TArray<UMovieSceneSection*>& Sections,
		UMovieSceneTrack* TrackForSections,
		TSharedPtr<FViewModel> Owner,
		FViewModelChildren& OutlinerChildren,
		FViewModelChildren& SectionChildren,
		FSectionModelStorageExtension* SectionStorage,
		TSharedPtr<ISequencerTrackEditor> TrackEditor,
		const FGuid& ObjectBinding,
		bool bCreateSectionOutliners,
		bool& bOutChildrenNeedLayout,
		TOptional<int32> PreviousLayoutNumSections = TOptional<int32>());

} // namespace UE::Sequencer::AnimationMixerHelpers
