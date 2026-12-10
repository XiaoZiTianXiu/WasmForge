// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanEditingSessionBase.h"
#include "MetaHumanCharacterPaletteItem.h"
#include "StructUtils/InstancedStruct.h"
#include "MetaHumanCollectionEditingSession.generated.h"

class FProperty;
class UMetaHumanCollection;
class UMetaHumanCollectionPipeline;
class UMetaHumanCollectionSessionHandle;
class UMetaHumanWardrobeItem;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnMetaHumanCollectionItemKeyChanged, const FMetaHumanPaletteItemKey&, const FMetaHumanPaletteItemKey&);

/**
 * Broadcast when committed changes reach the session's staging. bStagedCollectionReplaced is true for
 * a full staging resynchronization, and false for default-Instance-only or cosmetic-item commits without
 * a full resynchronization.
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnMetaHumanCollectionChangesApplied, bool /*bStagedCollectionReplaced*/);

/**
 * A Collection session's unapplied-edit and conflict state.
 *
 * It's recorded with the staged objects whenever an edit, Apply or Discard runs inside a transaction,
 * so that Undo and Redo restore it together with the edit.
 */
USTRUCT()
struct FMetaHumanCollectionSessionState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bCollectionHasUnappliedEdits = false;

	UPROPERTY()
	bool bCollectionHasUnappliedBuildEdits = false;

	UPROPERTY()
	bool bInstanceHasUnappliedEdits = false;

	UPROPERTY()
	bool bSourceChangedWhileEditing = false;

	UPROPERTY()
	bool bRetiredStagingGraphTransacted = false;

	/**
	 * The session's untransacted staging resync count when this state was recorded. If it no longer
	 * matches when the state is restored, the restored state describes a staging graph that has since
	 * been replaced.
	 */
	UPROPERTY()
	int32 UntransactedResyncCount = 0;

	/** Changes on every recording, so that every transaction that recorded the state reports restoring it. */
	UPROPERTY()
	int32 Revision = 0;

	/** Unapplied changes by client key. See UMetaHumanEditingSessionBase::GetChangeCount. */
	UPROPERTY()
	TMap<FString, FMetaHumanSessionClientChanges> ChangesByClient;
};

/** A single shared, transient authoring workspace for a persistent Collection. */
UCLASS(Transient)
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanCollectionEditingSession : public UMetaHumanEditingSessionBase
{
	GENERATED_BODY()

public:
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanCollection* GetSourceCollection() const
	{
		return SourceCollection;
	}

	UMetaHumanCollection* GetStagedCollection() const
	{
		return StagedCollection;
	}

	UMetaHumanCollectionPipeline* GetStagedPipeline() const;

	/**
	 * Commit staged edits, on behalf of the user, outside any client handle. Clients use their handle's
	 * Apply and Discard instead; this is for user decisions made where no handle exists, such as the
	 * editor exit prompt.
	 *
	 * Cosmetic item edits and default-Instance edits keep the existing built data; other Collection edits
	 * synchronously build Production output. Apply is a single undoable transaction. Undo restores committed
	 * authoring and puts edits back into staging. Collection-authoring Undo clears built data;
	 * default-Instance-only Undo preserves Collection built data.
	 *
	 * Apply refuses while there is an undo conflict unless bOverwriteUndoConflict is set, in which case the
	 * staged edits replace the committed changes that Undo/Redo made. Ask the user before setting it.
	 *
	 * A successful Apply or Discard closes every script handle and releases the session if no handle remains.
	 */
	TValueOrError<void, FText> TryApplyChanges(bool bOverwriteUndoConflict = false);

	/** Discard all staged edits and undo conflicts, resetting staging to the committed Collection. See TryApplyChanges. */
	TValueOrError<void, FText> TryDiscardChanges();

	virtual bool HasAnyUnappliedEdits() const override
	{
		return HasUnappliedEdits();
	}

	virtual UObject* GetSourceAsset() const override;
	virtual bool IsCurrentStagedObject(const UObject* Object) const override;

	// State queries

	UFUNCTION(meta = (PythonCallable))
	bool HasUnappliedEdits() const
	{
		return State.bCollectionHasUnappliedEdits || State.bInstanceHasUnappliedEdits;
	}

	UFUNCTION(meta = (PythonCallable))
	bool HasCollectionEdits() const
	{
		return State.bCollectionHasUnappliedEdits;
	}

	/** Returns true if any staged Collection edit since the last Apply affects the built data. */
	bool HasCollectionBuildEdits() const
	{
		return State.bCollectionHasUnappliedBuildEdits;
	}

	UFUNCTION(meta = (PythonCallable))
	bool HasInstanceEdits() const
	{
		return State.bInstanceHasUnappliedEdits;
	}

	UFUNCTION(meta = (PythonCallable))
	bool HasUndoConflict() const
	{
		return State.bSourceChangedWhileEditing || State.bRetiredStagingGraphTransacted;
	}

	/**
	 * Returns true if the undo conflict comes from an Undo/Redo that changed a staging graph which has
	 * since been replaced, rather than from a change to the committed Collection.
	 */
	bool HasRetiredStagingGraphConflict() const
	{
		return State.bRetiredStagingGraphTransacted;
	}

	/** Returns true while Apply, Unpack or the end of an undo/redo is in progress. */
	UFUNCTION(meta = (PythonCallable))
	bool IsBusy() const
	{
		return bBusy;
	}

	// Hooks driven by the subsystem's engine callbacks

	void NotifyStagedPropertyChanged(UObject* ChangedObject, struct FPropertyChangedEvent& Event);
	void NotifyObjectTransacted(UObject* ChangedObject, const class FTransactionObjectEvent& Event);
	void NotifySourcePropertyChanged(const FProperty* Property);
	void CommitDirectCollectionSetting(const FProperty* Property);
	void SynchronizeDirectCollectionSettings();

	static bool IsDirectCollectionSetting(const FProperty* Property);
	static bool DoesItemChangeAffectBuild(const FMetaHumanCharacterPaletteItem& ExistingItem, const FMetaHumanCharacterPaletteItem& NewItem);

	// Delegates

	FSimpleMulticastDelegate OnSessionChanged;
	FOnMetaHumanCollectionChangesApplied OnChangesApplied;
	FSimpleMulticastDelegate OnDirectSettingsChanged;
	FSimpleMulticastDelegate OnCollectionBuildInvalidated;
	FSimpleMulticastDelegate OnInstanceChanged;
	FOnMetaHumanCollectionItemKeyChanged OnItemKeyChanged;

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
	friend class UMetaHumanCollectionSessionHandle;

	// Authoring operations, reached through UMetaHumanCollectionSessionHandle
	void SetPipelineFromClass(TSubclassOf<UMetaHumanCollectionPipeline> PipelineClass);
	void SetPipeline(UMetaHumanCollectionPipeline* SourcePipeline);
	FMetaHumanPaletteItemKey AddPrincipalAsset(FName SlotName, const FSoftObjectPath& PrincipalAsset);
	FMetaHumanPaletteItemKey AddWardrobeItem(FName SlotName, UMetaHumanWardrobeItem* WardrobeItem);
	bool RemoveItem(const FMetaHumanPaletteItemKey& ItemKey);
	bool UpdateItem(const FMetaHumanPaletteItemKey& ItemKey, const FMetaHumanCharacterPaletteItem& NewItem);
	TValueOrError<void, FText> TryApplyChangesWithBuildInput(const FInstancedStruct& BuildInput, bool bOverwriteUndoConflict = false);
	TValueOrError<void, FText> TryUnpackCommittedAssets();
	void NotifyStagedCollectionModified();
	void NotifyStagedInstanceModified();
	void MarkCollectionEdited();
	void MarkCollectionCosmeticEdited();
	void MarkInstanceEdited();

	void Initialize(UMetaHumanCollection* InCollection);
	void OnSourceCollectionBuilt();
	void ResynchronizeFromSource();
	void Deactivate();
	void CaptureStagedItems();
	bool CanModifyStaging() const;
	TValueOrError<void, FText> ApplyChangesInternal(const FInstancedStruct& BuildInput, bool bForceCollectionBuild, bool bOverwriteUndoConflict);
	TValueOrError<void, FText> DiscardChangesInternal();
	bool CanCommitStagedItemsWithoutBuild() const;
	bool DoStagedItemChangesAffectBuild() const;
	void NoteStagingResync();
	void BroadcastUndoneItemKeyChanges();
	void BeginUndoRedo();
	void EndUndoRedo(bool bSourceAuthoringChanged, bool bSourceInstanceChanged);
	void EndExactUndoRedo(bool bSourceAuthoringChanged);

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanCollection> SourceCollection;

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanCollection> StagedCollection;

	UPROPERTY(Transient)
	FMetaHumanCollectionSessionState State;

	// Transactions identify the Items array, not its edited fields; retain a baseline for cosmetic undo.
	// Not transacted: undo classification compares the restored items against the pre-undo baseline.
	UPROPERTY(Transient, NonTransactional)
	TArray<FMetaHumanCharacterPaletteItem> LastObservedItems;

	UPROPERTY(Transient, NonTransactional)
	TSet<TWeakObjectPtr<UObject>> TransactedStagedObjects;

	FMetaHumanCollectionSessionState StateBeforeUndoRedo;
	// Counts staging resyncs that no transaction recorded. See FMetaHumanCollectionSessionState::UntransactedResyncCount.
	int32 UntransactedResyncCount = 0;
	bool bUndoRedoInProgress = false;
	bool bUndoRestoredState = false;
	bool bWasDirtyBeforeUndoRedo = false;
	bool bUndoHasStagedAuthoringChanges = false;
	bool bUndoHasStagedBuildChanges = false;
	bool bUndoHasInstanceChanges = false;
	bool bUndoHasDirectSettingsChanges = false;
	bool bBusy = false;
};
