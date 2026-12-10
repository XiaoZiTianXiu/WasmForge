// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveModelSyncer.h"

#include "Containers/Array.h"
#include "CurveEditor.h"
#include "CurveEditor/Views/CurveEditorWidgetOwner.h"
#include "Filters/Linking/Mode/ILinkedFilterViewModel.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/SharedViewModelData.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/ViewModelIterators.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "Modification/Utils/ScopedSelectionChange.h"
#include "ScopedTransaction.h"
#include "Sequencer.h"
#include "Tree/CurveEditorTree.h"

namespace UE::Sequencer
{

FCurveModelSyncer::FCurveModelSyncer(
	const TSharedRef<FSequencer>& InSequencer,
	const TSharedRef<FCurveEditor>& InCurveEditor, const TSharedRef<ILinkedFilterViewModel>& InLinkedFilterViewModel
	)
	: WeakSequencer(InSequencer)
	, CurveEditor(InCurveEditor)
	, LinkedFilterViewModel(InLinkedFilterViewModel)
{
	const TSharedPtr<FSequenceModel> OwnerModel = InSequencer->GetViewModel()->GetRootSequenceModel();
	const TSharedPtr<FSharedViewModelData> SharedData = OwnerModel->GetSharedData();
	FSimpleMulticastDelegate& HierarchyChanged = SharedData->SubscribeToHierarchyChanged(OwnerModel);
	HierarchyChanged.AddRaw(this, &FCurveModelSyncer::OnHierarchyChanged);

	const TSharedRef<FSequencerNodeTree> NodeTree = InSequencer->GetNodeTree();
	NodeTree->OnUpdated().AddRaw(this, &FCurveModelSyncer::OnNodeTreeUpdated);

	const TSharedPtr<FSequencerSelection> Selection = InSequencer->GetViewModel()->GetSelection();
	Selection->Outliner.OnChanged.AddRaw(this, &FCurveModelSyncer::OnOutlinerSelectionChanged);

	WeakOwnerModel = OwnerModel;
	WeakSharedData = SharedData;
	WeakNodeTree = NodeTree;
	WeakSelection = Selection;
	
	
	// RequestSyncSelection can keep FScopedTransaction alive, which dereferences GEditor; GEditor is set to nullptr at FCoreDelegates::OnExit.
	// After setting GEditor = nullptr, the ~FTimerManager destroyed the timer delegate, which invokes ~FScopedTransaction and crashed.
	// ~FCurveModelSyncer is called by ~FSequencer, which is called by FSlateApplication::Shutdown() - after FCoreDelegates::OnExit (i.e. too late).
	FCoreDelegates::OnPreExit.AddRaw(this, &FCurveModelSyncer::OnPreExit);
}

FCurveModelSyncer::~FCurveModelSyncer()
{
	// Unsubscribe from the delegate owners directly instead of reaching them through WeakSequencer. Destroying
	// during ~FSequencer, where WeakSequencer can no longer be pinned, while the owners below are still alive,
	// leaves the raw delegates registered and crashes on the next broadcast. Example: The deferred signed-object
	// flush later in ~FSequencer broadcasting a hierarchy change into this freed object.

	if (const TSharedPtr<FSharedViewModelData> SharedData = WeakSharedData.Pin())
	{
		SharedData->UnsubscribeFromHierarchyChanged(WeakOwnerModel.Pin(), this);
	}

	if (const TSharedPtr<FSequencerNodeTree> NodeTree = WeakNodeTree.Pin())
	{
		NodeTree->OnUpdated().RemoveAll(this);
	}

	if (const TSharedPtr<FSequencerSelection> Selection = WeakSelection.Pin())
	{
		Selection->Outliner.OnChanged.RemoveAll(this);
	}

	// Prevent crash on shutdown. RequestSyncSelection keeps a FScopedTransaction alive until the next tick.
	// ~FScopedTransaction expects GEditor to be valid, but it is null at shutdown.
	CleanUpPendingSyncSelection();
	
	FCoreDelegates::OnPreExit.RemoveAll(this);
}

static bool bSyncSelectionRequested = false;

/**
 * Keeps a transaction opened by RequestSyncSelection alive until the next tick, one entry per request.
 * This is deliberately not captured by the timer lambda: ClearTimer on an already active timer only marks it for removal and does not
 * destroy the delegate. The delegate would then be destroyed by ~FTimerManager, after GEditor has become nullptr, crashing in ~FScopedTransaction.
 */
struct FCurveModelSyncerPendingTransaction
{
	const FCurveModelSyncer* Owner = nullptr;
	uint32 RequestId = 0;
	TSharedPtr<CurveEditor::FScopedSelectionChange> SelectionChange;
	TSharedPtr<FScopedTransaction> Transaction;
};
static TArray<FCurveModelSyncerPendingTransaction> CurveModelSyncerPendingTransactions;
static uint32 CurveModelSyncerNextRequestId = 0;

/** Releases the pending transactions of InOwner: only the one created by InRequestId if set, otherwise all of them. */
static void ReleasePendingTransactions(const FCurveModelSyncer* InOwner, const TOptional<uint32> InRequestId = {})
{
	// Remove before closing, so that anything closing a transaction triggers cannot modify the array while it is being iterated.
	TArray<FCurveModelSyncerPendingTransaction> Released;
	CurveModelSyncerPendingTransactions.RemoveAll([InOwner, InRequestId, &Released](const FCurveModelSyncerPendingTransaction& Pending)
	{
		const bool bMatches = Pending.Owner == InOwner && (!InRequestId || Pending.RequestId == *InRequestId);
		if (bMatches)
		{
			Released.Add(Pending);
		}
		return bMatches;
	});

	for (FCurveModelSyncerPendingTransaction& Pending : Released)
	{
		// Order matters: this appends a sub-transaction for the selection change...
		Pending.SelectionChange.Reset();
		// ... and only then can the parent transaction be closed.
		Pending.Transaction.Reset();
	}
}

void FCurveModelSyncer::RequestSyncSelection()
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (bSyncSelectionRequested || !Sequencer || SelectionSyncSuspension.IsSuspended())
	{
		return;
	}
	bSyncSelectionRequested = true;

	// We schedule selection syncing to the next editor tick because we might want to select items that
	// have just been added to the curve editor tree this tick. If it happened after the Slate update,
	// these items don't yet have a UI widget, and so selecting them doesn't do anything.
	//
	// Note that we capture a weak pointer of our owner model because selection changes can happen
	// right around the time when we want to unload everything (such as when loading a new map in the
	// editor). We don't want to extend the lifetime of our stuff in that case.
	TWeakPtr<FSequencerEditorViewModel> WeakRootViewModel = Sequencer->GetViewModel();

	// Key selection supports undo. If RequestSyncSelection is called as part of an ongoing transaction, record the key selection change for undo.
	const bool bShouldRecord = GUndo != nullptr;
	const uint32 RequestId = ++CurveModelSyncerNextRequestId;
	if (bShouldRecord)
	{
		FCurveModelSyncerPendingTransaction& Pending = CurveModelSyncerPendingTransactions.AddDefaulted_GetRef();
		Pending.Owner = this;
		Pending.RequestId = RequestId;
		// The current transaction needs to be extended until next tick...
		Pending.Transaction = MakeShared<FScopedTransaction>(FText::GetEmpty(), bShouldRecord);
		// ... at which point we'll diff the changes.
		Pending.SelectionChange = MakeShared<CurveEditor::FScopedSelectionChange>(CurveEditor);
	}

	SyncSelectionHandle = GEditor->GetTimerManager()->SetTimerForNextTick(
	[this, WeakRootViewModel, RequestId]()
		{
			bSyncSelectionRequested = false;
			ON_SCOPE_EXIT{ ReleasePendingTransactions(this, RequestId); };

			const TSharedPtr<FSequencerEditorViewModel> RootViewModel = WeakRootViewModel.Pin();
			if (!RootViewModel.IsValid())
			{
				return;
			}
			const TSharedPtr<ISequencer> Sequencer = RootViewModel->GetSequencer();
			if (!Sequencer)
			{
				return;
			}
				
			SyncSelectionHandle.Invalidate();
			// Notify UI to refresh the selection to that of Sequencer.
			OnRequestSyncCurveEditorUIDelegate.Broadcast();
		});
}

void FCurveModelSyncer::ResetCurveEditor()
{
	// The RemoveTreeItem calls below would trigger follow-up events, such as selection change events.
	// Each RemoveTreeItem would cause UpdateCurveEditor to be called: that's bad for performance but also causes incorrect behavior because 
	// UpdateCurveEditor would be called with a half intact hierarchy. Just process everything once at the end.
	const FScopedCurveEditorTreeEventGuard Guard(CurveEditor->GetTree());
	
	for (const TPair<TWeakPtr<FViewModel>, FCurveEditorTreeItemID>& Pair : ViewModelToTreeItemIDMap)
	{
		const FCurveEditorTreeItemID ItemID(Pair.Value);
		const TViewModelPtr<ICurveEditorTreeItemExtension> ViewModel = CastViewModel<ICurveEditorTreeItemExtension>(Pair.Key.Pin());
		if (ViewModel)
		{
			ViewModel->OnRemovedFromCurveEditor(CurveEditor);
		}
		CurveEditor->RemoveTreeItem(ItemID);
	}

	ViewModelToTreeItemIDMap.Reset();
	TreeItemIDToViewModelMap.Reset();
}

TWeakPtr<FViewModel> FCurveModelSyncer::FindViewModelById(const FCurveEditorTreeItemID& InTreeId) const
{
	const TWeakPtr<FViewModel>* ViewModel = TreeItemIDToViewModelMap.Find(InTreeId);
	return ViewModel ? *ViewModel : nullptr;
}

FCurveEditorTreeItemID FCurveModelSyncer::FindIdByViewModel(const TWeakPtr<FViewModel>& InViewModel) const
{
	const FCurveEditorTreeItemID* TreeItemID = ViewModelToTreeItemIDMap.Find(InViewModel);
	return TreeItemID ? *TreeItemID : FCurveEditorTreeItemID::Invalid();
}

void FCurveModelSyncer::UpdateCurveEditor()
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	FCurveEditorTree* CurveEditorTree = CurveEditor->GetTree();
	if (!Sequencer || !CurveEditorTree || SelectionSyncSuspension.IsSuspended())
	{
		return;
	}
	
	OnStartUpdateCurveEditorDelegate.Broadcast();
	SyncSequencerToCurveEditor(*Sequencer, *CurveEditorTree);
	OnStopUpdateCurveEditorDelegate.Broadcast();
}

FCurveEditorTreeItemID FCurveModelSyncer::AddToCurveEditor(
	TViewModelPtr<ICurveEditorTreeItemExtension> InViewModel,
	TSharedPtr<FCurveEditor> InCurveEditor
	)
{
	// If the view model doesn't want to be in the curve editor, bail out
	// Note that this means we will create curve editor items for each parent in the hierarchy up
	// until the first parent that doesn't implement ICurveEditorTreeItemExtension
	// That is: we don't create "dummy" entries when there's a "gap" in the hierarchy
	if (!InViewModel)
	{
		return FCurveEditorTreeItemID::Invalid();
	}

	// Check if we already have a valid curve editor ID
	if (FCurveEditorTreeItemID* Existing = ViewModelToTreeItemIDMap.Find(InViewModel.AsModel()))
	{
		if (InCurveEditor->GetTree()->FindItem(*Existing) != nullptr)
		{
			return *Existing;
		}
	}

	// Recursively create any needed parent curve editor items
	TViewModelPtr<ICurveEditorTreeItemExtension> Parent = InViewModel.AsModel()->CastParent<ICurveEditorTreeItemExtension>();

	FCurveEditorTreeItemID ParentID = Parent ?
		AddToCurveEditor(Parent, InCurveEditor) :
		FCurveEditorTreeItemID::Invalid();

	// Create the new curve editor item
	FCurveEditorTreeItem* NewItem = InCurveEditor->AddTreeItem(ParentID);
	TSharedPtr<ICurveEditorTreeItem> CurveEditorTreeItem = InViewModel->GetCurveEditorTreeItem();
	NewItem->SetWeakItem(CurveEditorTreeItem);
	TOptional<FString> UniquePathName =  InViewModel->GetUniquePathName();
	NewItem->SetUniquePathName(UniquePathName);
	
	// Register the new ID in our map and notify the view model
	ViewModelToTreeItemIDMap.Add(InViewModel.AsModel(), NewItem->GetID());
	TreeItemIDToViewModelMap.Add(NewItem->GetID(), InViewModel.AsModel());
	
	InViewModel->OnAddedToCurveEditor(NewItem->GetID(), InCurveEditor);

	return NewItem->GetID();
}

void FCurveModelSyncer::OnOutlinerSelectionChanged()
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	USequencerSettings* Settings = Sequencer ? Sequencer->GetSequencerSettings() : nullptr;
	if (Settings && Settings->ShouldSyncCurveEditorSelection())
	{
		// We schedule a selection synchronization for the next update. This synchronization must happen
		// after all filters have been applied, because the items we want to select in the curve editor
		// might be currently filtered out, but will be visible when filters are re-evaluated. This is
		// why curve editor integration runs in FSequencerNodeTree after filtering.
		RequestSyncSelection();
	}
}

void FCurveModelSyncer::SyncSequencerToCurveEditor(FSequencer& InSequencer, FCurveEditorTree& InTree)
{
	// Guard against multiple broadcasts here and defer them until the end of this function
	const FScopedCurveEditorTreeEventGuard ScopedEventGuard = InTree.ScopedEventGuard();

	const auto IsFilteredOut = [this](const TViewModelPtr<IOutlinerExtension>& InItem)
	{
		return LinkedFilterViewModel->IsFilteredOut(InItem);
	};

	// An undo of movie-scene data tears the whole tree down before rebuilding it. Removing an item also
	// destroys its descendants' curves, so snapshot every selected curve while they are all still alive
	// and save the ones that are gone once the removals are done.
	TMap<FCurveModelID, TPair<FChannelOwnerIdentity, FKeyHandleSet>> SelectedCurveKeys;

	if (GIsTransacting)
	{
		for (const TPair<FCurveModelID, FKeyHandleSet>& SelectionPair : CurveEditor->Selection.GetAll())
		{
			const FCurveModel* const Curve = CurveEditor->FindCurve(SelectionPair.Key);
			if (Curve && SelectionPair.Value.Num() > 0)
			{
				const FChannelOwnerIdentity Identity = FChannelOwnerIdentity::FromCurve(*Curve);
				SelectedCurveKeys.Emplace(SelectionPair.Key, MakeTuple(Identity, SelectionPair.Value));
			}
		}
	}

	for (auto It = ViewModelToTreeItemIDMap.CreateIterator(); It; ++It)
	{
		bool bIsRelevant = false;
		const FCurveEditorTreeItemID ItemID(It.Value());
		TViewModelPtr<ICurveEditorTreeItemExtension> ViewModel = CastViewModel<ICurveEditorTreeItemExtension>(It.Key().Pin());
		if (ViewModel)
		{
			TViewModelPtr<IOutlinerExtension> OutlinerModel = ViewModel.ImplicitCast();
			const bool bIsVisible = !IsFilteredOut(OutlinerModel);
			
			const FCurveEditorTreeItem* TreeItem = InTree.FindItem(ItemID);

			FCurveEditorTreeItemID ParentID;
			if (auto Parent = ViewModel.AsModel()->FindAncestorOfType<ICurveEditorTreeItemExtension>())
			{
				ParentID = ViewModelToTreeItemIDMap.FindRef(Parent.AsModel());
			}
			
			bIsRelevant = bIsVisible && TreeItem && TreeItem->GetParentID() == ParentID;
		}
		
		if (!bIsRelevant)
		{
			if (ViewModel)
			{
				ViewModel->OnRemovedFromCurveEditor(CurveEditor);
			}
			CurveEditor->RemoveTreeItem(ItemID);
			It.RemoveCurrent();
		}
	}

	// Do a second pass to remove any items that were removed recursively above
	for (auto It = ViewModelToTreeItemIDMap.CreateIterator(); It; ++It)
	{
		if (InTree.FindItem(It->Value) == nullptr)
		{
			TreeItemIDToViewModelMap.Remove(It->Value);
			It.RemoveCurrent();
		}
	}

	// The removals above destroyed curves both directly and through their ancestors, so save the
	// snapshotted keys of every curve that is gone for the rebuilt curves to take back
	if (!SelectedCurveKeys.IsEmpty())
	{
		SaveDestroyedCurveKeys(SelectedCurveKeys);
	}

	// Iterate all non-filtered out outliners and check for curve editor tree extensions
	const bool bIncludeRootNode = false;
	bool bItemsAdded = false;
	const TSharedPtr<FSequenceModel> OwnerModel = InSequencer.GetViewModel()->GetRootSequenceModel();
	for (TParentFirstChildIterator<IOutlinerExtension> It(OwnerModel, bIncludeRootNode); It; ++It)
	{
		if (IsFilteredOut(*It))
		{
			It.IgnoreCurrentChildren();
			continue;
		}

		if (TViewModelPtr<ICurveEditorTreeItemExtension> ChildViewModel = (*It).ImplicitCast())
		{
			const FCurveEditorTreeItemID ItemID = ViewModelToTreeItemIDMap.FindRef(ChildViewModel.AsModel());
			if (!ItemID.IsValid())
			{
				bItemsAdded = true;
				AddToCurveEditor(ChildViewModel, CurveEditor);
			}
		}
	}

	// If new items have been added, synchronize selection after the view models have been added to the curve editor. Synchronization depends on curve model tree item IDs
	if (bItemsAdded)
	{
		RequestSyncSelection();
	}
}

void FCurveModelSyncer::SaveDestroyedCurveKeys(const TMap<FCurveModelID, TPair<FChannelOwnerIdentity, FKeyHandleSet>>& InSelectedCurveKeys)
{
	const TSharedPtr<FSequencerSelection> Selection = WeakSelection.Pin();
	if (!Selection.IsValid())
	{
		return;
	}

	for (const TPair<FCurveModelID, TPair<FChannelOwnerIdentity, FKeyHandleSet>>& SelectedPair : InSelectedCurveKeys)
	{
		if (CurveEditor->FindCurve(SelectedPair.Key))
		{
			continue;
		}

		Selection->SavedSelection.SaveCurveKeys(SelectedPair.Value.Key, SelectedPair.Value.Value);
	}

	RequestRestoreSavedCurveKeys();
}

void FCurveModelSyncer::RequestRestoreSavedCurveKeys()
{
	const TSharedPtr<FSequencerSelection> Selection = WeakSelection.Pin();
	if (!GEditor || bRestoreSavedCurveKeysPending || !Selection.IsValid() || !Selection->SavedSelection.HasSavedCurveKeys())
	{
		return;
	}
	bRestoreSavedCurveKeysPending = true;

	// The rebuilt curves are created lazily over the following ticks, and their creation broadcast is
	// unusable here. It fires suppressed on the selection-sync path and before the curve is linked to
	// its tree item, so keep sweeping every tick until the saved keys are restored or expire.
	RestoreSavedCurveKeysHandle = GEditor->GetTimerManager()->SetTimerForNextTick([this]
		{
			bRestoreSavedCurveKeysPending = false;

			if (const TSharedPtr<FSequencerSelection> Selection = WeakSelection.Pin())
			{
				Selection->SavedSelection.RestoreCurveKeys(*CurveEditor);
			}

			RequestRestoreSavedCurveKeys();
		});
}

void FCurveModelSyncer::CleanUpPendingSyncSelection()
{
	bSyncSelectionRequested = false;
	bRestoreSavedCurveKeysPending = false;

	if (GEditor)
	{
		GEditor->GetTimerManager()->ClearTimer(SyncSelectionHandle);
		GEditor->GetTimerManager()->ClearTimer(RestoreSavedCurveKeysHandle);
	}

	ReleasePendingTransactions(this);
}

} // namespace UE::Sequencer
