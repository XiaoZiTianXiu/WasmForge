// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanInstanceEditingSession.h"

#include "MetaHumanCollection.h"
#include "MetaHumanEditingSessionUtils.h"
#include "MetaHumanInstance.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

using UE::MetaHuman::Private::DescribePropertyChange;
using UE::MetaHuman::Private::DescribeSlotSelection;

void UMetaHumanInstanceEditingSession::Initialize(UMetaHumanInstance* InInstance)
{
	check(InInstance && !SourceInstance);
	SourceInstance = InInstance;
	SourceInstance->SetFlags(RF_Transactional);
	StagedInstance = DuplicateObject<UMetaHumanInstance>(InInstance, this);
	StagedInstance->ClearFlags(RF_Standalone);
	StagedInstance->MarkAsSessionStagingCopy();
	StagedInstance->SetFlags(RF_Transient | RF_Transactional);
	ObservedCollection = InInstance->GetMetaHumanCollection();
	if (ObservedCollection)
	{
		ObservedCollection->OnCollectionBuilt.AddUObject(this, &UMetaHumanInstanceEditingSession::OnSourceCollectionBuilt);
	}
	bActive = true;
}

void UMetaHumanInstanceEditingSession::Deactivate()
{
	CloseAllHandles(LOCTEXT("SessionReleasedReason", "the session was released"));
	bActive = false;
	if (ObservedCollection)
	{
		ObservedCollection->OnCollectionBuilt.RemoveAll(this);
	}

	// The transaction buffer can keep released staging alive, so free its assembly output now.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);
	if (StagedInstance)
	{
		StagedInstance->ClearAssemblyOutput();
	}
}

void UMetaHumanInstanceEditingSession::OnSourceCollectionBuilt()
{
	if (bActive && StagedInstance)
	{
		StagedInstance->ClearAssemblyOutput();
		OnSessionChanged.Broadcast();
	}
}

bool UMetaHumanInstanceEditingSession::OwnsStagedObject(const UObject* Object) const
{
	return Object && StagedInstance && (Object == StagedInstance || Object->IsIn(StagedInstance));
}

UObject* UMetaHumanInstanceEditingSession::GetSourceAsset() const
{
	return SourceInstance;
}

bool UMetaHumanInstanceEditingSession::IsCurrentStagedObject(const UObject* Object) const
{
	return OwnsStagedObject(Object);
}

void UMetaHumanInstanceEditingSession::NotifyStagedPropertyChanged(UObject* ChangedObject, const FPropertyChangedEvent& Event)
{
	AttributeChange(DescribePropertyChange(this, ChangedObject, Event));
	MarkEdited();
}

bool UMetaHumanInstanceEditingSession::HasMatchingSlotSelections(const TArray<FMetaHumanPipelineSlotSelection>& Selections) const
{
	if (!StagedInstance)
	{
		return false;
	}
	const TArray<FMetaHumanPipelineSlotSelectionData>& CurrentSelections = StagedInstance->GetSlotSelectionData();
	if (CurrentSelections.Num() != Selections.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < Selections.Num(); ++Index)
	{
		if (CurrentSelections[Index].Selection != Selections[Index])
		{
			return false;
		}
	}
	return true;
}

void UMetaHumanInstanceEditingSession::NotifySourceTransacted()
{
	if (bUndoRedoInProgress)
	{
		bUndoHasSourceChanges = true;
		return;
	}
	if (!bActive || !SourceInstance || !StagedInstance)
	{
		return;
	}
	if (HasUnappliedEdits())
	{
		// Preserve the workspace, but never let its stale snapshot overwrite a committed undo.
		State.bSourceChangedWhileEditing = true;
		OnSessionChanged.Broadcast();
		return;
	}
	StagedInstance->CopyContentsFrom(SourceInstance);
	RefreshObservedCollection();
	OnChangesApplied.Broadcast();
}

bool UMetaHumanInstanceEditingSession::ReplaceSlotSelections(const TArray<FMetaHumanPipelineSlotSelection>& NewSelections)
{
	if (!bActive || !StagedInstance)
	{
		return false;
	}

	if (HasMatchingSlotSelections(NewSelections))
	{
		return true;
	}

	for (const FMetaHumanPipelineSlotSelection& NewSelection : NewSelections)
	{
		if (StagedInstance->ContainsSlotSelection(NewSelection))
		{
			continue;
		}
		const UMetaHumanCollection* Collection = StagedInstance->GetMetaHumanCollection();
		const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
		FMetaHumanCharacterPaletteItem Item;
		if (!Collection || !Collection->TryResolveItem(NewSelection.GetSelectedItemPath(), ContainingPalette, Item)
			|| Item.SlotName != NewSelection.SlotName)
		{
			return false;
		}
	}

	// Prepare a candidate so a rejected selection cannot partially clear the shared workspace.
	UMetaHumanInstance* Candidate = NewObject<UMetaHumanInstance>(this, NAME_None, RF_Transient);
	Candidate->CopyContentsFrom(StagedInstance);
	const TArray<FMetaHumanPipelineSlotSelectionData> PreviousSelections = Candidate->GetSlotSelectionData();
	for (const FMetaHumanPipelineSlotSelectionData& PreviousSelection : PreviousSelections)
	{
		if (!Candidate->TryRemoveSlotSelection(PreviousSelection.Selection))
		{
			return false;
		}
	}
	for (const FMetaHumanPipelineSlotSelection& NewSelection : NewSelections)
	{
		if (!Candidate->TryAddSlotSelection(NewSelection))
		{
			return false;
		}
	}
	StagedInstance->CopyContentsFrom(Candidate);
	StagedInstance->NotifyAssemblyOutputInvalidated();
	for (const FMetaHumanPipelineSlotSelection& NewSelection : NewSelections)
	{
		AttributeChange(DescribeSlotSelection(NewSelection));
	}
	for (const FMetaHumanPipelineSlotSelectionData& PreviousSelection : PreviousSelections)
	{
		AttributeChange(DescribeSlotSelection(PreviousSelection.Selection));
	}
	MarkEdited();
	return true;
}

void UMetaHumanInstanceEditingSession::RecordState()
{
	if (!bUndoRedoInProgress && GUndo)
	{
		Modify();
		++State.Revision;
	}
}

void UMetaHumanInstanceEditingSession::NotifyStateTransacted()
{
	if (bUndoRedoInProgress)
	{
		bUndoRestoredState = true;
	}
}

void UMetaHumanInstanceEditingSession::BeginUndoRedo()
{
	bUndoRedoInProgress = true;
	bUndoRestoredState = false;
	bWasDirtyBeforeUndoRedo = HasUnappliedEdits();
	bUndoHasStagedChanges = false;
	bUndoHasSourceChanges = false;
}

void UMetaHumanInstanceEditingSession::EndUndoRedo()
{
	if (!bUndoRedoInProgress)
	{
		return;
	}
	bUndoRedoInProgress = false;
	if (bUndoRestoredState)
	{
		// The transaction recorded this session's state with the staged and committed Instances, so the
		// restored state already matches them. Only derived state needs updating.
		bUndoRestoredState = false;
		if (bUndoHasStagedChanges)
		{
			StagedInstance->ClearAssemblyOutput();
		}
		RefreshObservedCollection();
		OnSessionChanged.Broadcast();
		return;
	}
	if (bUndoHasSourceChanges)
	{
		if (bWasDirtyBeforeUndoRedo || bUndoHasStagedChanges || State.bSourceChangedWhileEditing)
		{
			State.bSourceChangedWhileEditing = true;
			State.bHasUnappliedEdits |= bUndoHasStagedChanges;
			OnSessionChanged.Broadcast();
		}
		else
		{
			StagedInstance->CopyContentsFrom(SourceInstance);
			RefreshObservedCollection();
			OnChangesApplied.Broadcast();
		}
	}
	else if (bUndoHasStagedChanges)
	{
		StagedInstance->ClearAssemblyOutput();
		MarkEdited();
	}
}

bool UMetaHumanInstanceEditingSession::CanModifyStagedInstance() const
{
	if (!bActive || bUndoRedoInProgress || !StagedInstance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot modify Instance staging: the session is inactive or an undo/redo is in progress."));
		return false;
	}
	return true;
}

void UMetaHumanInstanceEditingSession::OnStagedInstanceAuthored()
{
	StagedInstance->NotifyAssemblyOutputInvalidated();
	MarkEdited();
}

TValueOrError<void, FText> UMetaHumanInstanceEditingSession::TryDiscardChanges()
{
	if (!bActive || bUndoRedoInProgress || !SourceInstance || !StagedInstance)
	{
		return MakeError(LOCTEXT("InstanceDiscardInactive", "DiscardChanges: the session is inactive or an undo/redo is in progress."));
	}

	RecordState();
	State.bHasUnappliedEdits = false;
	State.bSourceChangedWhileEditing = false;
	State.ChangesByClient.Reset();
	StagedInstance->CopyContentsFrom(SourceInstance);
	RefreshObservedCollection();
	OnChangesApplied.Broadcast();
	OnChangesResolved(LOCTEXT("EditsDiscardedReason", "the session's edits were discarded"));
	return MakeValue();
}

void UMetaHumanInstanceEditingSession::MarkEdited()
{
	if (bUndoRedoInProgress)
	{
		bUndoHasStagedChanges = true;
		return;
	}
	RecordState();
	State.bHasUnappliedEdits = true;
	OnSessionChanged.Broadcast();
}

void UMetaHumanInstanceEditingSession::NotifyStagedInstanceModified()
{
	if (CanModifyStagedInstance())
	{
		AttributeChange(TEXT("Staged Instance"));
		MarkEdited();
	}
}

void UMetaHumanInstanceEditingSession::RefreshObservedCollection()
{
	if (ObservedCollection != StagedInstance->GetMetaHumanCollection())
	{
		if (ObservedCollection)
		{
			ObservedCollection->OnCollectionBuilt.RemoveAll(this);
		}
		ObservedCollection = StagedInstance->GetMetaHumanCollection();
		if (ObservedCollection)
		{
			ObservedCollection->OnCollectionBuilt.AddUObject(this, &UMetaHumanInstanceEditingSession::OnSourceCollectionBuilt);
		}
	}
}

TValueOrError<void, FText> UMetaHumanInstanceEditingSession::TryApplyChanges(bool bOverwriteUndoConflict)
{
	if (!bActive || bUndoRedoInProgress || !SourceInstance || !StagedInstance)
	{
		return MakeError(LOCTEXT("InstanceApplyInvalid", "Cannot apply standalone MetaHuman Instance edits: editing session is invalid."));
	}
	if (State.bSourceChangedWhileEditing && !bOverwriteUndoConflict)
	{
		return MakeError(LOCTEXT("InstanceApplyUndoConflict", "MetaHuman Instance edits were not applied: an Undo/Redo changed the committed Instance after these edits were staged, and applying would overwrite that change. To apply anyway, confirm in the asset editor or, from Python, ask the user and then pass overwrite_undo_conflict=True. Otherwise discard the staged edits."));
	}

	// One undoable step: Undo restores the committed Instance and this session's state together.
	TOptional<FScopedTransaction> Transaction;
	if (!GIsTransacting)
	{
		Transaction.Emplace(LOCTEXT("ApplyInstanceTransaction", "Apply MetaHuman Instance Changes"));
	}
	RecordState();
	State.bSourceChangedWhileEditing = false;
	RefreshObservedCollection();
	SourceInstance->CopyContentsFrom(StagedInstance);
	SourceInstance->NotifyAssemblyOutputInvalidated();
	SourceInstance->MarkPackageDirty();
	State.bHasUnappliedEdits = false;
	State.ChangesByClient.Reset();
	OnChangesApplied.Broadcast();
	Transaction.Reset();
	OnChangesResolved(LOCTEXT("EditsAppliedReason", "the session's edits were applied"));
	return MakeValue();
}

#undef LOCTEXT_NAMESPACE
