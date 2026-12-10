// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Selection/Selection.h"
#include "MVVM/SharedViewModelData.h"
#include "MVVM/ViewModels/EditorViewModel.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/Extensions/IObjectBindingExtension.h"
#include "MVVM/Extensions/ITrackExtension.h"
#include "MVVM/Extensions/ISelectableExtension.h"
#include "MVVM/ViewModels/TrackRowModel.h"
#include "Channels/MovieSceneChannel.h"
#include "CoreGlobals.h"
#include "ISequencer.h"
#include "Misc/Change.h"
#include "Misc/ITransaction.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "SequencerCommonHelpers.h"

namespace UE::Sequencer
{

void FKeySelection::ReplaceWith(FKeySelection&& InOtherSelection)
{
	KeyToChannelIdentity = MoveTemp(InOtherSelection.KeyToChannelIdentity);
	InOtherSelection.KeyToChannelIdentity.Empty();

	TUniqueFragmentSelectionSet<FKeyHandle, FChannelModel>::ReplaceWith(MoveTemp(InOtherSelection));
}

void FKeySelection::Deselect(FKeyHandle InKey)
{
	SequencerHelpers::RemoveDuplicateKeys(*this, MakeArrayView(&InKey, 1));

	KeyToChannelIdentity.Remove(InKey);

	TUniqueFragmentSelectionSet<FKeyHandle, FChannelModel>::Deselect(InKey);
}

void FKeySelection::Empty()
{
	SequencerHelpers::RemoveDuplicateKeys(*this, MakeArrayView(GetSelected().Array()));

	KeyToChannelIdentity.Empty();

	TUniqueFragmentSelectionSet<FKeyHandle, FChannelModel>::Empty();
}

const FChannelOwnerIdentity* FKeySelection::FindChannelIdentity(const FKeyHandle InKey) const
{
	return KeyToChannelIdentity.Find(InKey);
}

bool FTrackAreaSelection::OnSelectItem(const FWeakViewModelPtr& WeakViewModel)
{
	if (TSharedPtr<FViewModel> ViewModel = WeakViewModel.Pin())
	{
		ISelectableExtension* Selectable = ViewModel->CastThis<ISelectableExtension>();
		if (Selectable && Selectable->IsSelectable() == ESelectionIntent::Never)
		{
			return false;
		}

		return true;
	}

	return false;
}

FSequencerSelection::FSequencerSelection()
{
	AddSelectionSet(&Outliner);
	AddSelectionSet(&TrackArea);
	AddSelectionSet(&KeySelection);
	AddSelectionSet(&MarkedFrames);
}

void FSequencerSelection::Initialize(TViewModelPtr<FEditorViewModel> InViewModel)
{
	FViewModelPtr RootModel = InViewModel->GetRootModel();
	if (RootModel)
	{
		WeakRootModel = RootModel;

		FSimpleMulticastDelegate& HierarchyChanged = RootModel->GetSharedData()->SubscribeToHierarchyChanged(RootModel);
		HierarchyChanged.AddSP(this, &FSequencerSelection::OnHierarchyChanged);
	}
}

void FSequencerSelection::Empty(ESelectionTypeFlags InFlags)
{
	FSelectionEventSuppressor EventSuppressor = SuppressEvents();

	SavedSelection.ForgetSaved(InFlags);

	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::Outliner))
	{
		Outliner.Empty();
	}
	
	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::TrackArea))
	{
		TrackArea.Empty();
	}
	
	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::KeySelection))
	{
		KeySelection.Empty();
	}
	
	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::MarkedFrames))
	{
		MarkedFrames.Empty();
	}
}

void FSequencerSelection::PreSelectionSetChangeEvent(FSelectionBase* InSelectionSet)
{
	// A save or restore pass reshaping the selection is not a user change, so it must neither clear
	// the selection it is preserving nor forget what it has saved
	if (bRestoringSavedSelection)
	{
		return;
	}

	// A selection change made outside the save/restore pass supersedes what the pass saved, so a
	// deliberate clear or new selection is not undone by a later restore. Mirrored external writes
	// carry no user intent and forget nothing, and the pending curve keys are kept because their
	// restore drains over several ticks and mirrors into the key selection.
	if (!bMirroringExternalSelection)
	{
		if (InSelectionSet == &Outliner)
		{
			SavedSelection.ForgetSaved(ESelectionTypeFlags::Outliner);
		}
		else if (InSelectionSet == &TrackArea)
		{
			SavedSelection.ForgetSaved(ESelectionTypeFlags::TrackArea);
		}
		else if (InSelectionSet == &KeySelection)
		{
			SavedSelection.ForgetSaved(ESelectionTypeFlags::KeySelection, /*bInIncludeCurveKeys=*/false);
		}
	}

	if (InSelectionSet == &Outliner)
	{
		// Empty the track area selection when selecting anything on the outliner
		if (!TrackArea.HasPendingChanges() && !KeySelection.HasPendingChanges())
		{
			TrackArea.Empty();
			KeySelection.Empty();
		}
	}
}

void FSequencerSelection::PreBroadcastChangeEvent()
{
	// Repopulate the nodes with keys or sections set

	// First off reset the selection states from the previous set
	for (TWeakViewModelPtr<IOutlinerExtension> WeakOldNode : NodesWithKeysOrSections)
	{
		TViewModelPtr<IOutlinerExtension> OldNode = WeakOldNode.Pin();
		if (OldNode)
		{
			OldNode->ToggleSelectionState(EOutlinerSelectionState::HasSelectedKeys | EOutlinerSelectionState::HasSelectedTrackAreaItems, false);

			OldNode = OldNode.AsModel()->FindAncestorOfType<IOutlinerExtension>();
			while (OldNode)
			{
				OldNode->ToggleSelectionState(EOutlinerSelectionState::DescendentHasSelectedTrackAreaItems | EOutlinerSelectionState::DescendentHasSelectedKeys, false);
				OldNode = OldNode.AsModel()->FindAncestorOfType<IOutlinerExtension>();
			}
		}
	}

	// Reset the selection set
	NodesWithKeysOrSections.Reset();

	// Gather selection states from selected track area items
	for (FViewModelPtr TrackAreaModel : TrackArea)
	{
		TViewModelPtr<IOutlinerExtension> ParentOutlinerNode = TrackAreaModel->FindAncestorOfType<IOutlinerExtension>();
		if (ParentOutlinerNode)
		{
			ParentOutlinerNode->ToggleSelectionState(EOutlinerSelectionState::HasSelectedTrackAreaItems, true);
			NodesWithKeysOrSections.Add(ParentOutlinerNode);

			ParentOutlinerNode = ParentOutlinerNode.AsModel()->FindAncestorOfType<IOutlinerExtension>();
			while (ParentOutlinerNode)
			{
				ParentOutlinerNode->ToggleSelectionState(EOutlinerSelectionState::DescendentHasSelectedTrackAreaItems, true);
				ParentOutlinerNode = ParentOutlinerNode.AsModel()->FindAncestorOfType<IOutlinerExtension>();
			}
		}

	}

	// Gather selection states from selected keys
	{
		TSet<TViewModelPtr<FChannelModel>> Channels;
		for (const FKeyHandle& Key : KeySelection)
		{
			if (TViewModelPtr<FChannelModel> Channel = KeySelection.GetModelForKey(Key))
			{
				Channels.Add(Channel);
			}
		}

		TSet<TViewModelPtr<IOutlinerExtension>> ParentOutlinerNodes;
		ParentOutlinerNodes.Reserve(Channels.Num());
		for (const TViewModelPtr<FChannelModel>& Channel : Channels)
		{
			if (TViewModelPtr<IOutlinerExtension> ParentOutlinerNode = Channel ? Channel->GetLinkedOutlinerItem() : nullptr)
			{
				ParentOutlinerNodes.Add(ParentOutlinerNode);			
			}
		}

		NodesWithKeysOrSections.Reserve(NodesWithKeysOrSections.Num() + ParentOutlinerNodes.Num());
		for (TViewModelPtr<IOutlinerExtension> ParentOutlinerNode: ParentOutlinerNodes)
		{
			ParentOutlinerNode->ToggleSelectionState(EOutlinerSelectionState::HasSelectedKeys, true);
			NodesWithKeysOrSections.Add(ParentOutlinerNode);

			ParentOutlinerNode = ParentOutlinerNode.AsModel()->FindAncestorOfType<IOutlinerExtension>();
			while (ParentOutlinerNode)
			{
				ParentOutlinerNode->ToggleSelectionState(EOutlinerSelectionState::DescendentHasSelectedKeys, true);
				ParentOutlinerNode = ParentOutlinerNode.AsModel()->FindAncestorOfType<IOutlinerExtension>();
			}
		}
	}

	FSelectionEventSuppressor EventSuppressor = SuppressEvents();
	FOutlinerSelection OutlinerCopy = Outliner;

	// Select any outliner nodes that don't have keys or sections selected
	for (TViewModelPtr<IOutlinerExtension> OutlinerItem : Outliner)
	{
		bool bFound = false;
		bool bAnyIndirectSelection = false;

		const TSet<TViewModelPtr<IObjectBindingExtension>> ObjectBindingAncestors = OutlinerItem.AsModel()->GetAncestorsOfType<IObjectBindingExtension>(true).Populate<TSet>();


		for (TViewModelPtr<IOutlinerExtension> IndirectItem : IterateIndirectOutlinerSelection())
		{
			bAnyIndirectSelection = true;

			if (IndirectItem == OutlinerItem)
			{
				bFound = true;
				break;
			}

			for (TViewModelPtr<IObjectBindingExtension> IndirectObjectBindingItem : IndirectItem.AsModel()->GetAncestorsOfType<IObjectBindingExtension>(true))
			{
				if (ObjectBindingAncestors.Contains(IndirectObjectBindingItem))
				{
					bFound = true;
					break;
				}
			}

			if (bFound)
			{
				break;
			}
		}

		if (bAnyIndirectSelection && !bFound)
		{
			OutlinerCopy.Deselect(OutlinerItem);
		}
	}

	Outliner = OutlinerCopy;

	SavedSelection.CacheOutlinerNodePaths(Outliner);
	SavedSelection.CacheTrackAreaSections(TrackArea);
}

FIndirectOutlinerSelectionIterator FSequencerSelection::IterateIndirectOutlinerSelection() const
{
	return FIndirectOutlinerSelectionIterator{ &NodesWithKeysOrSections };
}

TSet<FGuid> FSequencerSelection::GetBoundObjectsGuids()
{
	TSet<FGuid> OutGuids;

	for (const TWeakViewModelPtr<IOutlinerExtension>& WeakModel : NodesWithKeysOrSections)
	{
		FViewModelPtr Model = WeakModel.Pin();
		if (Model)
		{
			TSharedPtr<IObjectBindingExtension> ObjectBinding = Model->FindAncestorOfType<IObjectBindingExtension>(true);
			if (ObjectBinding)
			{
				OutGuids.Add(ObjectBinding->GetObjectGuid());
			}
		}
	}

	if (OutGuids.IsEmpty())
	{
		for (FViewModelPtr Model : Outliner)
		{
			TSharedPtr<IObjectBindingExtension> ObjectBinding = Model->FindAncestorOfType<IObjectBindingExtension>(true);
			if (ObjectBinding)
			{
				OutGuids.Add(ObjectBinding->GetObjectGuid());
			}
		}
	}

	return OutGuids;
}

TSet<UMovieSceneSection*> FSequencerSelection::GetSelectedSections() const
{
	TSet<UMovieSceneSection*> SelectedSections;
	SelectedSections.Reserve(TrackArea.Num());

	for (TViewModelPtr<FSectionModel> Model : TrackArea.Filter<FSectionModel>())
	{
		if (UMovieSceneSection* Section = Model->GetSection())
		{
			SelectedSections.Add(Section);
		}
	}

	return SelectedSections;
}

TSet<UMovieSceneTrack*> FSequencerSelection::GetSelectedTracks() const
{
	TSet<UMovieSceneTrack*> SelectedTracks;
	SelectedTracks.Reserve(TrackArea.Num());

	for (TViewModelPtr<ITrackExtension> TrackExtension : Outliner.Filter<ITrackExtension>())
	{
		if (UMovieSceneTrack* Track = TrackExtension->GetTrack())
		{
			SelectedTracks.Add(Track);
		}
	}

	for (TViewModelPtr<ITrackRowExtension> TrackRowExtension : Outliner.Filter<ITrackRowExtension>())
	{
		if (UMovieSceneTrack* Track = TrackRowExtension->GetParentTrack())
		{
			SelectedTracks.Add(Track);
		}
	}

	return SelectedTracks;
}

TSet<TPair<UMovieSceneTrack*, int32>> FSequencerSelection::GetSelectedTrackRows() const
{
	TSet<TPair<UMovieSceneTrack*, int32>> SelectedTrackRows;
	SelectedTrackRows.Reserve(TrackArea.Num());

	// Only add a 'track row' as selected if either we have a row-level model selected (FTrackRowModel or layer model),
	// or else we have a track selected and there's only a single track row, and the track allows multiple rows.
	for (TViewModelPtr<ITrackRowExtension> TrackRowExtension : Outliner.Filter<ITrackRowExtension>())
	{
		if (UMovieSceneTrack* Track = TrackRowExtension->GetParentTrack())
		{
			SelectedTrackRows.Add(TPair<UMovieSceneTrack*, int32>(Track, TrackRowExtension->GetRowIndex()));
		}
	}

	for (TViewModelPtr<ITrackExtension> TrackExtension : Outliner.Filter<ITrackExtension>())
	{
		if (UMovieSceneTrack* Track = TrackExtension->GetTrack())
		{
			if (Track->SupportsMultipleRows() && Track->GetMaxRowIndex() == 0)
			{
				SelectedTrackRows.Add(TPair<UMovieSceneTrack*, int32>(Track, 0));
			}
		}
	}

	TSet<UMovieSceneSection*> SelectedSections = GetSelectedSections();
	for (UMovieSceneSection* Section : SelectedSections)
	{
		if (UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>())
		{
			if (Track->SupportsMultipleRows())
			{
				SelectedTrackRows.Add(TPair<UMovieSceneTrack*, int32>(Track, Section->GetRowIndex()));
			}
		}
	}

	return SelectedTrackRows;
}


void FSequencerSelection::OnHierarchyChanged()
{
	// This is an esoteric hack that ensures we re-synchronize external (ie Actor)
	// selection when models are removed from the tree. Doing so ensures that
	// FSequencer::SynchronizeExternalSelectionWithSequencerSelection is called within
	// the scope of GIsTransacting being true, which prevents that function from creating new
	// transactions for the selection synchronization. This is important because otherwise
	// the undo/redo stack gets wiped by actor selections when undoing if the selection is
	// not identical
	RevalidateSelection();
}

void FSequencerSelection::RevalidateSelection()
{
	// Declared before the suppressor so the flag still holds when its destruction broadcasts the change
	TGuardValue<bool> RestoreGuard(bRestoringSavedSelection, true);
	FSelectionEventSuppressor EventSuppressor = SuppressEvents();

	const FViewModelPtr RootModel = WeakRootModel.Pin();

	SavedSelection.SaveOrphaned(*this, RootModel);
	SavedSelection.RestoreSaved(*this, RootModel);
}

bool FSequencerSelection::IsRestoringSavedSelection() const
{
	return bRestoringSavedSelection;
}

namespace SelectionPrivate
{

/** Swaps the editor's mark selection on undo and redo, so the selection follows the mark edit it was
 * recorded with. The selection indexes the marked frames array, which the transaction restores wholesale,
 * so without this the surviving indices name whichever marks sit at those positions afterwards. */
class FMarkedFrameSelectionChange final : public FSwapChange
{
public:
	FMarkedFrameSelectionChange(const TWeakPtr<ISequencer>& InWeakSequencer
		, const TWeakPtr<FSequencerSelection>& InWeakSelection, TArray<int32> InPreEditIndices)
		: WeakSequencer(InWeakSequencer), WeakSelection(InWeakSelection), PreEditIndices(MoveTemp(InPreEditIndices))
	{}

	//~ Begin FChange

	virtual bool HasExpired(UObject* const InObject) const override
	{
		// A dead sequencer or selection can never be restored, and Execute is not allowed to return no inverse
		return !WeakSequencer.IsValid() || !WeakSelection.IsValid();
	}

	virtual TUniquePtr<FChange> Execute(UObject* const InObject) override
	{
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		const TSharedPtr<FSequencerSelection> Selection = WeakSelection.Pin();

		// The selection indexes the focused scene's marks. When another sequence has been focused since
		// the record, the indices describe the anchor scene, so the apply is skipped instead of stomping
		// the focused scene's selection.
		if (Sequencer.IsValid() && Selection.IsValid() && IsAnchorSceneFocused(*Sequencer, InObject))
		{
			// The first undo learns the post-edit selection here, for redo to put back
			if (bRestoresPreEdit && !PostEditIndices.IsSet())
			{
				PostEditIndices = Selection->MarkedFrames.GetSelected().Array();
			}

			if (const TArray<int32>* const Indices = bRestoresPreEdit ? &PreEditIndices : PostEditIndices.GetPtrOrNull())
			{
				const FSelectionEventSuppressor EventSuppressor = Selection->SuppressEvents();

				Selection->MarkedFrames.Empty();
				for (const int32 Index : *Indices)
				{
					Selection->MarkedFrames.Select(Index);
				}
			}
		}

		// The inverse flips the side the next apply restores even when this apply was skipped, so the
		// payload stays in phase with the undo and redo direction
		TUniquePtr<FMarkedFrameSelectionChange> Inverse = MakeUnique<FMarkedFrameSelectionChange>(WeakSequencer, WeakSelection, MoveTemp(PreEditIndices));
		Inverse->PostEditIndices = MoveTemp(PostEditIndices);
		Inverse->bRestoresPreEdit = !bRestoresPreEdit;

		return Inverse;
	}

	virtual FString ToString() const override
	{
		return TEXT("Marked frame selection");
	}

	//~ End FChange

private:
	/** True when the anchor scene is the focused scene, whose marks the selection indexes */
	static bool IsAnchorSceneFocused(const ISequencer& InSequencer, const UObject* const InAnchorScene)
	{
		const UMovieSceneSequence* const FocusedSequence = InSequencer.GetFocusedMovieSceneSequence();
		const UMovieScene* const FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;

		return FocusedMovieScene == InAnchorScene;
	}

	TWeakPtr<ISequencer> WeakSequencer;
	TWeakPtr<FSequencerSelection> WeakSelection;

	/** The selection recorded before the edit, restored by undo */
	TArray<int32> PreEditIndices;

	/** The selection after the edit, learned on the first applied undo and restored by redo */
	TOptional<TArray<int32>> PostEditIndices;

	/** Which side the next apply restores, flipped every apply to stay in phase with undo and redo */
	bool bRestoresPreEdit = true;
};

} // namespace SelectionPrivate

void FSequencerSelection::TransactMarkSelection(ISequencer& InSequencer, UMovieScene& InMovieScene)
{
	if (GUndo)
	{
		GUndo->StoreUndo(&InMovieScene, MakeUnique<SelectionPrivate::FMarkedFrameSelectionChange>(InSequencer.AsShared(), SharedThis(this), MarkedFrames.GetSelected().Array()));
	}
}

FSequencerSelection::FScopedSelectionMirror::FScopedSelectionMirror(FSequencerSelection& InSelection)
	: Selection(InSelection), bPreviousValue(InSelection.bMirroringExternalSelection)
{
	Selection.bMirroringExternalSelection = true;
}

FSequencerSelection::FScopedSelectionMirror::~FScopedSelectionMirror()
{
	Selection.bMirroringExternalSelection = bPreviousValue;
}

} // namespace UE::Sequencer