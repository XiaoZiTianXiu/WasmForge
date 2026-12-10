// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/SparseArray.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "SequencerCoreFwd.h"
#include "Misc/FrameNumber.h"
#include "SequencerKeyParams.h"
#include "Templates/SharedPointer.h"

#define UE_API SEQUENCER_API

class IKeyArea;
class ISequencer;
class ISequencerSection;
class ISequencerDecorationEditor;
class ISequencerTrackEditor;
class UMovieSceneSection;
class UMovieSceneTrack;
struct FFrameNumber;
struct FSequencerFilterData;

namespace UE::Sequencer
{
	class FChannelModel;
	struct FKeyOperation;
}

namespace UE
{
namespace Sequencer
{

class FChannelGroupModel;
class FViewModel;
class ITrackExtension;
class ISectionOwnerExtension;
class IOutlinerExtension;

/**
 * Temporary structure used for consistent add-key behavior for a set of display nodes
 * Ultimately the operation will call ISequencerTrackEditor::ProcessKeyOperation for each track editor that needs to add keys.
 */
struct FAddKeyOperation
{
	/**
	 * Construct an operation from any set of display nodes. Each node in the set will receive keys for all decendant key areas.
	 *
	 * @param InModels A set of all the models to key
	 */
	static UE_API FAddKeyOperation FromNodes(const TSet<TWeakViewModelPtr<IOutlinerExtension>>& InModels);

	/**
	 * Construct an operation using explicit filter data to determine which descendant key areas are keyable.
	 *
	 * @param InModels A set of all the models to key
	 * @param InFilterData The filter data that decides which descendant key areas are keyable
	 */
	static UE_API FAddKeyOperation FromNodes(const TSet<TWeakViewModelPtr<IOutlinerExtension>>& InModels, const FSequencerFilterData& InFilterData);


	/**
	 * Construct an operation from a single display node. Every key area underneath this node will receive keys.
	 */
	static UE_API FAddKeyOperation FromNode(TWeakPtr<FViewModel> InModel);

	/**
	 * Construct an operation from a single display node using explicit filter data.
	 *
	 * @param InModel The display node to key
	 * @param InFilterData The filter data that decides which descendant key areas are keyable
	 */
	static UE_API FAddKeyOperation FromNode(TWeakPtr<FViewModel> InModel, const FSequencerFilterData& InFilterData);


	/**
	 * Construct an operation from some key areas on a track.
	 */
	static UE_API FAddKeyOperation FromKeyAreas(ISequencerTrackEditor* TrackEditor, const TArrayView<TSharedRef<IKeyArea>> InKeyAreas);


	/**
	 * Construct an operation from a set of channel models. Each channel model's key area will receive a key.
	 */
	static UE_API FAddKeyOperation FromChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels);


	/**
	 * Commit this operation by choosing the section(s) to key for each key area, and adding a key at the specified time
	 *
	 * @param InKeyTime     The time to add keys at
	 * @param InSequencer   The sequencer instance that is performing this operations
	 * &param OutResults    The key handles that were added with this operation
	 */
	UE_API void Commit(FFrameNumber InKeyTime, ISequencer& InSequencer, TArray<FAddKeyResult> *OutResults = nullptr);

private:

	/**
	 * Add a set of nodes to this operation that have already had child nodes removed (ie only parent nodes should exist in the set)
	 *
	 * @param InNodes     A set of nodes to add to this operation that contains no child nodes
	 */
	void AddPreFilteredNodes(TArrayView<const TWeakPtr<FViewModel>> InNodes);


	/**
	 * Add any keyable areas to the list of potential things to key
	 *
	 * @param InSectionOwner        The section owner whose sections provide the keyable areas
	 * @param InKeyAnythingBeneath  A node to search within for key areas
	 */
	bool ConsiderKeyableAreas(TViewModelPtr<ISectionOwnerExtension> InSectionOwner, FViewModelPtr InKeyAnythingBeneath);


	/**
	 * Add key areas for a key area display node to this operation
	 *
	 * @param InTrackEditor        The track editor responsible for the key areas
	 * @param InChannelGroupModel  The channel group model to add key areas from
	 */
	bool ProcessKeyArea(ISequencerTrackEditor* InTrackEditor, TViewModelPtr<FChannelGroupModel> InChannelGroupModel);


	/**
	 * Add a key area to this operation
	 *
	 * @param InTrackEditor       The track editor responsible for the key area
	 * @param InKeyArea           The key area to add
	 */
	bool ProcessKeyArea(ISequencerTrackEditor* InTrackEditor, TSharedPtr<IKeyArea> InKeyArea);


	/**
	 * Retrieve the operation that relates to a specific track editor instance
	 */
	FKeyOperation& GetTrackOperation(ISequencerTrackEditor* TrackEditor);

private:

	FAddKeyOperation() {}

	/**
	 * Shared implementation for the public FromNodes overloads
	 *
	 * @param InModels A set of all the models to key
	 * @param InFilterData The filter data that decides which descendant key areas are keyable, or nullptr to use each node's cached filter state
	 */
	static FAddKeyOperation FromNodes(const TSet<TWeakViewModelPtr<IOutlinerExtension>>& InModels, const FSequencerFilterData* const InFilterData);

	/**
	 * Shared implementation for the public FromNode overloads.
	 *
	 * @param InModel The display node to key
	 * @param InFilterData The filter data that decides which descendant key areas are keyable, or nullptr to use each node's cached filter state
	 */
	static FAddKeyOperation FromNode(const TWeakPtr<FViewModel>& InModel, const FSequencerFilterData* const InFilterData);

	/**
	 * Returns whether the node is excluded from keying, using FilterData when set and the node's cached filter state otherwise.
	 * A null node is never excluded.
	 */
	bool IsNodeFilteredOut(const TViewModelPtr<IOutlinerExtension>& InNode) const;

	/** Filter data that decides which key areas are keyable, or null to use each node's cached filter state.
	 * Only read while a factory builds the operation and cleared before the factory returns. */
	const FSequencerFilterData* FilterData = nullptr;

	/** Map of key operations stored by their track editor. */
	TMap<ISequencerTrackEditor*, FKeyOperation> OperationsByTrackEditor;

	/** Pending decoration key operations collected during ProcessKeyArea. */
	struct FDecorationKeyOp
	{
		UMovieSceneSection* Section;
		FMovieSceneChannelHandle ChannelHandle;
	};
	TArray<FDecorationKeyOp> DecorationKeyOperations;
};

} // namespace Sequencer
} // namespace UE

#undef UE_API
