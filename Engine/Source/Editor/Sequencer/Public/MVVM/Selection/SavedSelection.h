// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CurveEditorSelection.h"
#include "Curves/KeyHandle.h"
#include "ESelectionTypeFlags.h"
#include "MVVM/Selection/ChannelOwnerIdentity.h"
#include "MVVM/Selection/SequencerOutlinerSelection.h"
#include "SequencerCoreFwd.h"
#include "UObject/WeakObjectPtr.h"

class FCurveEditor;
class UMovieSceneSection;

namespace UE::Sequencer
{

struct FKeySelection;
class FSequencerSelection;
struct FTrackAreaSelection;

/**
 * Holds selection state whose view model or curve was destroyed by an undo teardown, so it can be
 * given back once the rebuild recreates the outliner node, channel or curve.
 */
class FSavedSelection
{
public:
	/** Takes every key, section and outliner node whose model is gone or has left the tree out of the selection,
	 * saving what can come back */
	void SaveOrphaned(FSequencerSelection& OutSelection, const FViewModelPtr& InRootModel);

	/** Gives saved outliner nodes, keys and sections back on the rebuilt models under the given root */
	void RestoreSaved(FSequencerSelection& OutSelection, const FViewModelPtr& InRootModel);

	/** Drops the saved entries of the given kinds so a deliberate clear is not undone by the restore. The
	 * curve keys ride the KeySelection flag but can be kept, since their restore mirrors into the key
	 * selection over several ticks and must not forget its own remainder. */
	void ForgetSaved(const ESelectionTypeFlags InFlags, const bool bInIncludeCurveKeys = true);

	/** Records the section behind every selected section model so it outlives the model */
	void CacheTrackAreaSections(const FTrackAreaSelection& InTrackArea);

	/** Saves the curve-editor key selection for the identified channel's curve before it is destroyed */
	void SaveCurveKeys(const FChannelOwnerIdentity& InIdentity, const FKeyHandleSet& InKeys);

	/** Reselects saved curve-editor keys on recreated curves in the given curve editor. Expires any
	 * saved keys whose curve hasn't come back within a few frames. */
	void RestoreCurveKeys(FCurveEditor& InCurveEditor);

	/** Returns whether any curve-editor keys are waiting for their curve to be recreated */
	bool HasSavedCurveKeys() const;

	/** Records the path of every selected outliner node so it outlives the node's view model */
	void CacheOutlinerNodePaths(const FOutlinerSelection& InOutliner);

private:
	/** Stamps the frame an entry was saved on so it can expire if its model never comes back */
	struct FSavedEntry
	{
		FSavedEntry();

		bool IsExpired() const;

		uint64 SaveFrameNumber;
	};

	struct FSavedTrackAreaKey : FSavedEntry
	{
		FChannelOwnerIdentity Identity;
		FKeyHandle Key;
	};

	struct FSavedSection : FSavedEntry
	{
		TWeakObjectPtr<UMovieSceneSection> Section;
	};

	struct FSavedCurveKeys : FSavedEntry
	{
		FChannelOwnerIdentity Identity;
		FKeyHandleSet Keys;
	};

	/** An outliner node's path with its leaf identifier, compared first so non-matching rows skip the
	 * path string work */
	struct FOutlinerNodePath
	{
		FName LeafName;
		FString Path;
	};

	struct FSavedOutlinerPath : FSavedEntry
	{
		FOutlinerNodePath NodePath;
	};

	/** Removes keys whose channel model has gone away from the selection, saving the channel they were on */
	void SaveOrphanedTrackAreaKeys(FKeySelection& OutKeySelection, const FViewModelPtr& InRootModel);

	/** Reselects saved track-area keys on rebuilt channel models found under the given root. Expires any
	 * saved keys whose channel hasn't come back within a few frames. */
	void RestoreTrackAreaKeys(FKeySelection& OutKeySelection, const FViewModelPtr& InRootModel);

	/** Removes track-area items whose view model has gone away or left the tree, saving the section they showed so it can come back */
	void SaveOrphanedTrackAreaItems(FTrackAreaSelection& OutTrackArea, const FViewModelPtr& InRootModel);

	/** Reselects saved sections on rebuilt section models found under the given root. Expires any
	 * saved sections whose model hasn't come back within a few frames. */
	void RestoreTrackAreaSections(FTrackAreaSelection& OutTrackArea, const FViewModelPtr& InRootModel);

	/** Removes outliner nodes whose view model has gone away or left the tree, saving their path so they can come back */
	void SaveOrphanedOutlinerNodes(FOutlinerSelection& OutOutliner, const FViewModelPtr& InRootModel);

	/** Reselects any saved outliner node found under the given root once its view model has been rebuilt. Expires any
	 * saved paths whose node hasn't come back within a few frames. */
	void RestoreSavedOutlinerNodes(FOutlinerSelection& OutOutliner, const FViewModelPtr& InRootModel);

	/** Track-area keys taken out because their channel model was destroyed, expire if never restored */
	TArray<FSavedTrackAreaKey> SavedTrackAreaKeys;

	/** The section behind each selected section model, keyed by the model */
	TMap<FWeakViewModelPtr, TWeakObjectPtr<UMovieSceneSection>> TrackAreaSections;

	/** Sections taken out of the selection because their model was destroyed, expire if never restored */
	TArray<FSavedSection> SavedSections;

	/** Curve-editor key selections taken out because their curve was destroyed, expire if never restored */
	TArray<FSavedCurveKeys> SavedCurveKeys;

	/** The path of each selected outliner node, keyed by the node */
	TMap<TWeakViewModelPtr<IOutlinerExtension>, FOutlinerNodePath> OutlinerNodePaths;

	/** Outliner nodes taken out of the selection because their view model was destroyed, stored by path, expire if never restored */
	TArray<FSavedOutlinerPath> SavedOutlinerPaths;
};

} // namespace UE::Sequencer
