// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanSessionHandleBase.h"
#include "MetaHumanCharacterPaletteItem.h"
#include "MetaHumanCollectionSessionHandle.generated.h"

class UMetaHumanCollectionEditingSession;
class UMetaHumanCollectionPipeline;
class UMetaHumanWardrobeItem;

/** A client's handle to a Collection session. See UMetaHumanSessionHandleBase. */
UCLASS(Transient)
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanCollectionSessionHandle : public UMetaHumanSessionHandleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanCollection* GetSourceCollection() const;

	/** The staged Collection is valid only while this handle is open. Fetch it again after an Apply or Discard. */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanCollection* GetStagedCollection() const;

	/** The staged Pipeline is valid only while this handle is open. Fetch it again after an Apply or Discard. */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanCollectionPipeline* GetStagedPipeline() const;

	UFUNCTION(meta = (PythonCallable))
	void SetPipelineFromClass(TSubclassOf<UMetaHumanCollectionPipeline> PipelineClass);

	UFUNCTION(meta = (PythonCallable))
	void SetPipeline(UMetaHumanCollectionPipeline* SourcePipeline);

	UFUNCTION(meta = (PythonCallable))
	FMetaHumanPaletteItemKey AddPrincipalAsset(FName SlotName, const FSoftObjectPath& PrincipalAsset);

	UFUNCTION(meta = (PythonCallable))
	FMetaHumanPaletteItemKey AddWardrobeItem(FName SlotName, UMetaHumanWardrobeItem* WardrobeItem);

	UFUNCTION(meta = (PythonCallable))
	bool RemoveItem(const FMetaHumanPaletteItemKey& ItemKey);

	UFUNCTION(meta = (PythonCallable))
	bool UpdateItem(const FMetaHumanPaletteItemKey& ItemKey, const FMetaHumanCharacterPaletteItem& NewItem);

	/**
	 * Commit staged edits. Cosmetic item edits and default-Instance edits keep the existing built data;
	 * other Collection edits synchronously build Production output.
	 *
	 * Apply is a single undoable transaction. Undo restores committed authoring and puts edits back into
	 * staging as unapplied edits. Collection-authoring Undo clears built data; default-Instance-only Undo
	 * preserves Collection built data.
	 *
	 * A script client's Apply refuses while other clients, such as the user, have unapplied changes in the
	 * session, unless bIncludeOtherClientsChanges is set.
	 *
	 * Apply refuses while an Undo/Redo has changed the committed Collection under the staged edits, unless
	 * bOverwriteUndoConflict is set, in which case the staged edits replace those committed changes.
	 *
	 * A successful Apply closes every script handle, including this one if it's a script handle. Reopen
	 * the session and fetch staged objects again to continue editing. A failed Apply keeps the edits staged
	 * and the handle open.
	 */
	UFUNCTION(meta = (PythonCallable))
	bool ApplyChanges(bool bIncludeOtherClientsChanges = false, bool bOverwriteUndoConflict = false);

	/** Commit and build using the pipeline's caller-supplied input. See ApplyChanges. */
	UFUNCTION(meta = (PythonCallable))
	bool ApplyChangesWithBuildInput(const FInstancedStruct& BuildInput, bool bIncludeOtherClientsChanges = false, bool bOverwriteUndoConflict = false);

	/**
	 * Discard all staged edits and undo conflicts, resetting staging to the committed Collection. Refuses,
	 * closes handles and releases the session as ApplyChanges does.
	 */
	UFUNCTION(meta = (PythonCallable))
	bool DiscardChanges(bool bIncludeOtherClientsChanges = false);

	// Native forms of the operations above. The error explains a failure, so the caller can show it to the user.

	TValueOrError<void, FText> TryApplyChanges(bool bIncludeOtherClientsChanges = false, bool bOverwriteUndoConflict = false);
	TValueOrError<void, FText> TryApplyChangesWithBuildInput(const FInstancedStruct& BuildInput, bool bIncludeOtherClientsChanges = false, bool bOverwriteUndoConflict = false);
	TValueOrError<void, FText> TryDiscardChanges(bool bIncludeOtherClientsChanges = false);

	UFUNCTION(meta = (PythonCallable))
	bool HasCollectionEdits() const;

	UFUNCTION(meta = (PythonCallable))
	bool HasInstanceEdits() const;

	/** Returns true while Apply, Unpack or the end of an undo/redo is in progress. */
	UFUNCTION(meta = (PythonCallable))
	bool IsBusy() const;

	/**
	 * Returns the parameters that the committed Collection's build declares for an item, bound to this
	 * handle, without building the staged Collection. An empty item path refers to the Collection.
	 *
	 * These are expected, but not guaranteed, to match what a preview build of the staged Collection would
	 * declare: pipelines expose the same parameters at every build quality by convention only, and staged
	 * item edits may change them. Items added in staging have none until the Collection is applied.
	 *
	 * Set functions on the returned parameters store overrides on the staged Instance, as for
	 * GetInstanceParameters. Get functions return a staged override; without one, they need a built
	 * staged Collection. Read committed values from get_source_collection().get_default_instance().
	 */
	UFUNCTION(meta = (PythonCallable))
	TArray<FMetaHumanCharacterInstanceParameter> GetCommittedInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath);

	/**
	 * Build every item of the staged Collection at Preview quality, so that GetInstanceParameters works.
	 * Blocks until the build finishes, which can take minutes. An open Collection editor shows the result.
	 * Raises an error if the build fails or the session is busy. Doesn't count as an edit.
	 */
	UFUNCTION(meta = (PythonCallable))
	bool BuildPreview();

	/** Marks the staged Collection edited by this client after a native write that the session can't observe. */
	void NotifyStagedCollectionModified();

	/** Returns the session, or null once the handle is closed. */
	UMetaHumanCollectionEditingSession* GetSession() const;

protected:
	virtual const UMetaHumanCollection* GetCommittedCollectionForParameters() const override;
};
