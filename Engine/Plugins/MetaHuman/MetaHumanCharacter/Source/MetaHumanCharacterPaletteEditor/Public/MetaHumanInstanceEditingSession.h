// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanEditingSessionBase.h"
#include "MetaHumanInstanceEditingSession.generated.h"

class UMetaHumanCollection;
class UMetaHumanInstanceSessionHandle;

/** A standalone Instance session's unapplied-edit and conflict state. See FMetaHumanCollectionSessionState. */
USTRUCT()
struct FMetaHumanInstanceSessionState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bHasUnappliedEdits = false;

	UPROPERTY()
	bool bSourceChangedWhileEditing = false;

	UPROPERTY()
	int32 Revision = 0;

	UPROPERTY()
	TMap<FString, FMetaHumanSessionClientChanges> ChangesByClient;
};

/** Shared staging for a standalone Instance, independent of its Collection's build session. */
UCLASS(Transient)
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanInstanceEditingSession : public UMetaHumanEditingSessionBase
{
	GENERATED_BODY()

public:
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanInstance* GetSourceInstance() const
	{
		return SourceInstance;
	}

	/** Commit staged edits on behalf of the user. See UMetaHumanCollectionEditingSession::TryApplyChanges. */
	TValueOrError<void, FText> TryApplyChanges(bool bOverwriteUndoConflict = false);

	/** Discard all staged edits and undo conflicts, resetting staging to the committed Instance. */
	TValueOrError<void, FText> TryDiscardChanges();

	bool HasMatchingSlotSelections(const TArray<FMetaHumanPipelineSlotSelection>& Selections) const;
	void NotifySourceTransacted();

	UFUNCTION(meta = (PythonCallable))
	bool HasUnappliedEdits() const
	{
		return State.bHasUnappliedEdits;
	}

	UFUNCTION(meta = (PythonCallable))
	bool HasUndoConflict() const
	{
		return State.bSourceChangedWhileEditing;
	}

	virtual bool HasAnyUnappliedEdits() const override
	{
		return HasUnappliedEdits();
	}

	virtual UObject* GetSourceAsset() const override;
	virtual bool IsCurrentStagedObject(const UObject* Object) const override;

	bool OwnsStagedObject(const UObject* Object) const;
	/** Called during undo/redo when the transaction restores this session's recorded state. */
	void NotifyStateTransacted();
	void OnSourceCollectionBuilt();
	UMetaHumanCollection* GetObservedCollection() const
	{
		return ObservedCollection;
	}
	/** Called by the subsystem when a property of the staged Instance changed. */
	void NotifyStagedPropertyChanged(UObject* ChangedObject, const struct FPropertyChangedEvent& Event);
	FSimpleMulticastDelegate OnSessionChanged;
	FSimpleMulticastDelegate OnChangesApplied;

protected:
	virtual bool CanModifyStagedInstance() const override;
	virtual void OnStagedInstanceAuthored() override;
	virtual void RecordState() override;

	virtual bool IsUndoRedoInProgress() const override
	{
		return bUndoRedoInProgress;
	}

	virtual TMap<FString, FMetaHumanSessionClientChanges>& GetMutableChangesByClient() override
	{
		return State.ChangesByClient;
	}

	virtual const TMap<FString, FMetaHumanSessionClientChanges>& GetChangesByClient() const override
	{
		return State.ChangesByClient;
	}

private:
	friend class UMetaHumanCollectionEditingSubsystem;
	friend class UMetaHumanSessionHandleBase;
	friend class UMetaHumanInstanceSessionHandle;

	// Authoring operations, reached through UMetaHumanInstanceSessionHandle

	/** Replace staged selections atomically, retaining unrelated Instance authoring settings. */
	bool ReplaceSlotSelections(const TArray<FMetaHumanPipelineSlotSelection>& NewSelections);
	void NotifyStagedInstanceModified();
	void MarkEdited();

	void Initialize(UMetaHumanInstance* InInstance);
	void Deactivate();
	void RefreshObservedCollection();
	void BeginUndoRedo();
	void EndUndoRedo();

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanInstance> SourceInstance;

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanCollection> ObservedCollection;

	UPROPERTY(Transient)
	FMetaHumanInstanceSessionState State;

	bool bUndoRedoInProgress = false;
	bool bUndoRestoredState = false;
	bool bWasDirtyBeforeUndoRedo = false;
	bool bUndoHasStagedChanges = false;
	bool bUndoHasSourceChanges = false;
};
