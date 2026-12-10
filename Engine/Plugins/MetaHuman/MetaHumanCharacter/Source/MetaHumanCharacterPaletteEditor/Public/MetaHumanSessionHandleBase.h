// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanCollectionBlueprintLibrary.h"
#include "MetaHumanPaletteItemPath.h"
#include "MetaHumanPipelineSlotSelection.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/ValueOrError.h"
#include "UObject/Object.h"
#include "MetaHumanSessionHandleBase.generated.h"

class FScopedTransaction;
class UMetaHumanCollection;
class UMetaHumanCollectionEditingSubsystem;
class UMetaHumanEditingSessionBase;
class UMetaHumanInstance;

/** Who is using a session through a handle. */
UENUM()
enum class EMetaHumanSessionClientKind : uint8
{
	/** The user, through an asset editor or another editor UI. All interactive clients count as the user. */
	Interactive,
	/** A script or agent, identified by its client label. */
	Script
};

/**
 * One client's connection to a shared editing session. Edit staged objects only through a handle.
 *
 * Open a handle with UMetaHumanCollectionEditingSubsystem::OpenCollectionSession or OpenInstanceSession.
 * Opening is idempotent per client label: reopening returns the same handle while it's open. Reopen your
 * handle at the start of every script execution and fetch staged objects from it again, rather than
 * keeping a handle or staged objects from an earlier execution. Every call on a closed handle, apart from
 * IsOpen, GetClientLabel and Close, raises an error that says why it closed.
 *
 * A script client's handle closes when:
 * - the client, the user or another client successfully applies or discards the session's edits
 * - the client calls Close (its edits stay staged, waiting for the user to review them)
 * - garbage collection runs while the client has no unapplied changes
 * - the session is released, e.g. when its asset is deleted or reloaded
 *
 * A staged write is attributed to the most recently used open handle in the same frame. Reopen your
 * handle or call an authoring operation before writing to staged objects, including in callbacks on
 * later frames. If no handle was used that frame, writes are attributed to the user when an interactive
 * handle is open, or to external writes otherwise.
 *
 * Each edit operation starts an Undo step unless a transaction is already active, in which case it
 * joins that transaction. Direct staged-object writes, such as set_editor_property, are only undoable
 * inside a transaction. To make a whole script one Undo step that includes such writes, run it inside
 * unreal.ScopedEditorTransaction("<description>").
 */
UCLASS(Abstract, Transient)
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanSessionHandleBase : public UObject, public IMetaHumanInstanceParameterEditRoute
{
	GENERATED_BODY()

public:
	UFUNCTION(meta = (PythonCallable))
	FString GetClientLabel() const
	{
		return ClientLabel;
	}

	UFUNCTION(meta = (PythonCallable))
	bool IsOpen() const
	{
		return bOpen;
	}

	/**
	 * Close the handle. Unapplied edits stay staged, and the asset shows them as waiting for review when
	 * the user opens it. The session is released if no other handle is open and it has no unapplied edits.
	 */
	UFUNCTION(meta = (PythonCallable))
	void Close();

	/** The staged Instance is valid only while this handle is open. Fetch it again after an Apply or Discard. */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanInstance* GetStagedInstance() const;

	/**
	 * Select only the given item for the selection's slot, replacing any existing selections for it.
	 *
	 * If the selection's item key is empty, the slot is cleared.
	 */
	UFUNCTION(meta = (PythonCallable))
	bool SetSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);

	/** Add a selection to a slot that allows multiple selections. Use SetSlotSelection for other slots. */
	UFUNCTION(meta = (PythonCallable))
	bool AddSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);

	UFUNCTION(meta = (PythonCallable))
	bool RemoveSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);

	/** Merge parameter overrides for an item. An empty item path refers to the Collection. */
	UFUNCTION(meta = (PythonCallable))
	bool SetInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values);

	UFUNCTION(meta = (PythonCallable))
	bool ClearInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath);

	UFUNCTION(meta = (PythonCallable))
	bool ClearAllInstanceParameterOverrides();

	/**
	 * Returns the parameters that the staged Instance's Collection declares for an item, bound to this
	 * handle. An empty item path refers to the Collection. An item without parameters returns an empty list.
	 *
	 * Reads the built data of the staged Instance's Collection and never builds or assembles. Raises an
	 * error if that Collection isn't built. A Collection session's staged Collection is built only by
	 * the Collection editor's preview or BuildPreview; use GetCommittedInstanceParameters to avoid a build.
	 *
	 * Set functions on the returned parameters store overrides on the staged Instance. They work without
	 * built data; parameters the pipeline doesn't declare are stored but ignored, with a warning. Get
	 * functions apply compatible staged overrides to the built defaults. Without a built declaration,
	 * they read a stored staged override, raising an error if neither is known.
	 */
	UFUNCTION(meta = (PythonCallable))
	TArray<FMetaHumanCharacterInstanceParameter> GetInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath);

	// IMetaHumanInstanceParameterEditRoute
	virtual bool SetInstanceParameterValues(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values) override;
	virtual bool GetInstanceParameterValues(const FMetaHumanPaletteItemPath& ItemPath, FName ParameterName, FInstancedPropertyBag& OutValues) override;

	/** Marks the staged Instance edited by this client after a native write that the session can't observe. */
	void NotifyStagedInstanceModified();

	UFUNCTION(meta = (PythonCallable))
	bool HasUnappliedEdits() const;

	UFUNCTION(meta = (PythonCallable))
	bool HasUndoConflict() const;

	/** Returns the number of distinct staged things this client has changed since the last Apply or Discard. */
	UFUNCTION(meta = (PythonCallable))
	int32 GetChangeCount() const;

	EMetaHumanSessionClientKind GetClientKind() const
	{
		return ClientKind;
	}

	/** The key that this client's changes are attributed to. */
	FString GetClientKey() const;

	/** Returns the session, or null once the handle is closed. */
	UMetaHumanEditingSessionBase* GetSessionBase() const;

protected:
	/**
	 * Returns true if the handle is open, raising a script error that explains why it closed if not.
	 * Reports any external writes to script clients.
	 */
	bool CheckOpen(const TCHAR* Operation) const;

	/** CheckOpen, and marks this client as the writer of staged-object changes made this frame. */
	bool BeginEdit(const TCHAR* Operation);

	/**
	 * BeginEdit, and opens an Undo step for the edit labeled with the client, unless a transaction is
	 * already active. An active transaction, such as the caller's own, groups the edit with its other
	 * changes or deliberately suppresses recording.
	 */
	bool BeginTransactedEdit(const TCHAR* Operation, TOptional<FScopedTransaction>& OutTransaction);

	/** Refuses a script client's Apply or Discard while other clients have unapplied changes, unless it opts in. */
	TValueOrError<void, FText> CheckOtherClientsChanges(bool bIncludeOtherClientsChanges, const FText& Operation) const;

	/** Returns the parameters bound to this handle for each property in Parameters. */
	TArray<FMetaHumanCharacterInstanceParameter> MakeBoundInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Parameters);

	/** The committed Collection to check parameters against when the staged Instance's Collection isn't built, if different. */
	virtual const UMetaHumanCollection* GetCommittedCollectionForParameters() const
	{
		return nullptr;
	}

private:
	/** Warns a script about parameters in Values that the pipeline doesn't declare with that type. */
	void WarnAboutUndeclaredParameters(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values) const;

	friend class UMetaHumanEditingSessionBase;
	friend class UMetaHumanCollectionEditingSubsystem;

	void CloseWithReason(const FText& Reason);

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanEditingSessionBase> Session;

	FString ClientLabel;
	EMetaHumanSessionClientKind ClientKind = EMetaHumanSessionClientKind::Script;
	FText ClosedReason;
	bool bOpen = false;
};
