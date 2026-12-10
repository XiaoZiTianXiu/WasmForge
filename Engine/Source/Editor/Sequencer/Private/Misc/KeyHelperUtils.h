// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Curves/KeyHandle.h"
#include "Math/Range.h"
#include "MVVM/Selection/ChannelOwnerIdentity.h"
#include "MVVM/ViewModelPtr.h"
#include "ToolableTimeline/Caches/ToolableTimelineChannelCache.h"
#include "UObject/WeakObjectPtr.h"

class FSequencer;
class FSequencerNodeTree;
class ISequencer;
class UMovieSceneSection;
enum class EMovieSceneTransformChannel : uint32;
struct FFrameNumber;
struct FFrameRate;
struct FFrameTime;
struct FMovieSceneSectionGroup;
struct FSelectedKeysByChannel;
struct FSequencerSelectedKey;

namespace UE::Sequencer
{
	class FChannelModel;
	class IOutlinerExtension;
}

namespace UE::Sequencer::KeyHelperUtils
{

/**  */
bool HasKeysAtTime(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels, FFrameNumber InTime);

/**  */
bool DeleteKeysAtTime(ISequencer& InSequencer, const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels, FFrameNumber InTime);

/**
 * Determines if there are any keyable channel models in the provided set of channel models.
 *
 * @param InChannelModels The set of weak pointers to channel models to evaluate for keyability.
 *
 * @return True if at least one channel model in the set is keyable, otherwise false.
 */
bool HasKeyableChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels);

/**
 * Filters the provided set of channel models to those that match the specified transform channel mask.
 */
TSet<TWeakViewModelPtr<FChannelModel>> GetTransformChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels
	, EMovieSceneTransformChannel InChannel);

/**
 * Determines if any channel model in the provided set matches the specified transform channel mask.
 */
bool HasAnyTransformChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels
	, EMovieSceneTransformChannel InChannel);

/**
 * Gathers all keyable channel models underneath the specified outliner nodes.
 */
TSet<TWeakViewModelPtr<FChannelModel>> GetKeyableChannelModels(const TSet<TWeakViewModelPtr<IOutlinerExtension>>& InNodes);

/**
 * Collects sequencer keys within the specified time range from the given channel models
 * and adds them to the output set of selected keys.
 *
 * @param InWeakChannelModels The set of weak pointers to channel models from which keys will be collected.
 * @param InRange The range of time used to filter the keys for collection.
 * @param OutSelectedKeys The set where the collected keys will be stored.
 */
void CollectKeysRelativeToTime(const TSet<TWeakViewModelPtr<FChannelModel>>& InWeakChannelModels
	, const TRange<FFrameNumber>& InRange, TSet<FSequencerSelectedKey>& OutSelectedKeys);

/**
 * Finds the channel model the tree currently holds for the identified channel.
 *
 * @param InNodeTree The node tree the current channel models are looked up in.
 * @param InIdentity The section and channel name that identify the channel.
 *
 * @return The channel model, or null if the tree has no model for the section or no channel of that name under it.
 */
TViewModelPtr<FChannelModel> FindChannelModel(const FSequencerNodeTree& InNodeTree, const FChannelOwnerIdentity& InIdentity);

/**
 * Rebuilds the moving set of a mark range drag from the contents captured at drag start. Keys resolve to
 * the channel model the tree currently holds for their section, so a model rebuilt mid-drag keeps its
 * keys moving. Entries whose section has gone away since are dropped.
 *
 * @param InNodeTree The node tree the current channel models are looked up in.
 * @param InKeys The captured keys, each held as its channel's identity and key handle.
 * @param InWeakSections The captured sections.
 * @param OutKeys The set the resolved keys are added to, or null when the caller only wants sections.
 * @param OutSections The set the resolved sections are added to, or null when the caller only wants keys.
 */
void ResolveCapturedRangeContents(const FSequencerNodeTree& InNodeTree
	, TConstArrayView<TPair<FChannelOwnerIdentity, FKeyHandle>> InKeys
	, TConstArrayView<TWeakObjectPtr<UMovieSceneSection>> InWeakSections
	, TSet<FSequencerSelectedKey>* const OutKeys
	, TSet<UMovieSceneSection*>* const OutSections);

/**
 * Transforms the selected keys by applying a time delta and an optional scaling factor.
 * Updates the affected sections' bounds and notifies the sequencer of changes.
 *
 * @param InSequencer The sequencer instance used to transform the keys.
 * @param InKeys The set of selected keys to transform.
 * @param InDeltaTime The time delta used for translating the keys.
 * @param InScale The scaling factor applied to the keys.
 * @param bInTransact Whether to create a transaction for the transform.
 *
 * @return True if any keys were changed, false otherwise.
 */
bool TransformKeySelection(ISequencer& InSequencer
	, const TSet<FSequencerSelectedKey>& InKeys
	, const FFrameTime& InDeltaTime
	, const float InScale
	, const bool bInTransact = true);

/**
 * Transforms either the selected keys or a relative set of keys based on a time delta and scaling factor.
 * If no selected keys are provided, keys relative to the specified time range will be collected and transformed.
 *
 * @param InSequencer The sequencer instance used to transform the keys.
 * @param InWeakChannels A set of weak pointers to channel models that define the scope for collecting keys.
 * @param InSelectedKeys A set of keys explicitly selected for transformation.
 * @param InDeltaTime The time delta used for translating the keys.
 * @param InScale The scaling factor applied to the keys.
 * @param bInTransact Whether to create a transaction for the transform.
 *
 * @return True if any keys were changed, false otherwise.
 */
bool TransformSelectedOrRelativeKeys(ISequencer& InSequencer
	, const TSet<TWeakViewModelPtr<FChannelModel>>& InWeakChannels
	, const TSet<FSequencerSelectedKey>& InSelectedKeys
	, const FFrameTime InDeltaTime
	, const float InScale
	, const bool bInTransact = true);

/** @return True when any section in the group is locked or read-only, in which case the group must not move */
bool ContainsImmovableSection(const FMovieSceneSectionGroup& InSectionGroup);

/** Expand a section selection to the full set that moves together, adding grouped partner sections and
 * dropping sections that cannot move. A group with any immovable member is skipped entirely, including
 * its selected sections, so the group's alignment is preserved. */
TSet<UMovieSceneSection*> GetMovableSectionSet(const TSet<UMovieSceneSection*>& InSections);

/**
 * Transforms the selected marked frames by applying a time delta and an optional scaling factor.
 * When any mark changed, sorts the marked frames, remaps the Sequencer's mark selection, and issues
 * a structural change notification when the sort reordered the marks (a track-value change
 * otherwise), so every index the caller holds, including InMarkedFrames, must be treated as stale
 * after the call.
 *
 * @param InSequencer The sequencer instance used to transform the marked frames.
 * @param InMarkedFrames The selected marked frame indices to transform.
 * @param InDeltaTime The time delta used for translating the marked frames.
 * @param InScale The scaling factor applied to the marked frames.
 *
 * @return True if any marked frames were changed, false otherwise.
 */
bool TransformMarkedFrameSelection(FSequencer& InSequencer
	, const TSet<int32>& InMarkedFrames
	, const FFrameTime InDeltaTime
	, const float InScale);

/**
 * Transforms the selected sections by applying a time delta and an optional scaling factor.
 *
 * @param InSequencer The sequencer instance used to transform the sections.
 * @param InSections The selected sections to transform.
 * @param InDeltaTime The time delta used for translating the sections.
 * @param InScale The scaling factor applied to the sections.
 * @param bInTransact Whether to create a transaction for the transform.
 *
 * @return True if any sections were changed, false otherwise.
 */
bool TransformSectionSelection(ISequencer& InSequencer
	, const TSet<UMovieSceneSection*>& InSections
	, const FFrameTime InDeltaTime
	, const float InScale
	, const bool bInTransact = true);

/**
 * Sets every key in the supplied per-channel selection to a single time, expanding each owning section
 * to fit. Shared by Sequencer full view and simple view so both apply Set Key Time / Rekey identically.
 * Read-only or unmodifiable sections are skipped. Does not create a transaction or notify - the caller
 * owns those.
 *
 * @return True if any key time was changed, false otherwise.
 */
bool SetKeyTimes(const FSelectedKeysByChannel& InKeysByChannel, const FFrameNumber InNewTime);

/**
 * Snaps every key in the supplied per-channel selection to the nearest display-rate frame. Read-only or
 * unmodifiable sections are skipped. Does not create a transaction or notify - the caller owns those.
 *
 * @return True if any key time was changed, false otherwise.
 */
bool SnapKeyTimes(const FSelectedKeysByChannel& InKeysByChannel, const FFrameRate& InTickResolution, const FFrameRate& InDisplayRate);

} // namespace UE::Sequencer::KeyHelperUtils
