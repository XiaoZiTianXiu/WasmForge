// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanPaletteItemPath.h"
#include "MetaHumanPipelineSlotSelection.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/ValueOrError.h"
#include "UObject/Object.h"
#include "MetaHumanEditingSessionBase.generated.h"

class UMetaHumanCollectionEditingSubsystem;
class UMetaHumanInstance;
class UMetaHumanSessionHandleBase;

/** The distinct staged things that one client has changed since the last Apply or Discard. For display only. */
USTRUCT()
struct FMetaHumanSessionClientChanges
{
	GENERATED_BODY()

	UPROPERTY()
	TSet<FString> Changes;
};

/**
 * Shared base for the editing sessions. Owns the staged Instance and the operations that author it,
 * so selections and parameter overrides are edited the same way in Collection and Instance sessions.
 *
 * A session is shared by every client using its asset: the user's asset editor and any number of
 * scripts or agents. Clients use the session through handles (UMetaHumanSessionHandleBase), which
 * attribute their changes for display. Python can inspect sessions, but only edits through handles.
 */
UCLASS(Abstract, Transient)
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanEditingSessionBase : public UObject
{
	GENERATED_BODY()

public:
	/** Returns false once the session has been released. A released session can't be edited or reopened. */
	UFUNCTION(meta = (PythonCallable))
	bool IsActive() const
	{
		return bActive;
	}

	UMetaHumanInstance* GetStagedInstance() const
	{
		return StagedInstance;
	}

	/** Returns true if the session has edits that haven't been applied. */
	virtual bool HasAnyUnappliedEdits() const
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::HasAnyUnappliedEdits, return false;);

	/** Returns the source asset that the session stages, for messages. */
	virtual UObject* GetSourceAsset() const
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::GetSourceAsset, return nullptr;);

	// Clients

	/** Client key of all interactive clients. Script clients are keyed by their label. */
	static const FString UserClientKey;

	/** Client key of changes made while no handle had just been used and no interactive client was connected. */
	static const FString ExternalClientKey;

	TArray<UMetaHumanSessionHandleBase*> GetOpenHandles() const;
	bool HasOpenInteractiveHandle() const;

	/** The open handle that made a call this frame, which is the client that writes made this frame are attributed to. */
	UMetaHumanSessionHandleBase* GetHandleUsedThisFrame() const;

	/** Labels of script clients that have an open handle and unapplied changes attributed to them. */
	TArray<FString> GetActiveScriptClientsWithChanges() const;

	/** Labels of script clients that have unapplied changes attributed to them but no open handle. */
	TArray<FString> GetDepartedScriptClientsWithChanges() const;

	/** Returns the number of distinct staged things the client has changed since the last Apply or Discard. */
	int32 GetChangeCount(const FString& ClientKey) const;

	/** Close every open script handle, leaving their edits staged. */
	void CloseScriptHandles(const FText& Reason);

	/** Close script handles that have no unapplied changes attributed to them. */
	void CloseIdleScriptHandles(const FText& Reason);

	/** Returns true if Object is staging of this session that's still in use, rather than an object replaced by a resync. */
	virtual bool IsCurrentStagedObject(const UObject* Object) const
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::IsCurrentStagedObject, return false;);

protected:
	friend class UMetaHumanSessionHandleBase;

	/**
	 * Select only the given item for the selection's slot, replacing any existing selections for it.
	 *
	 * If the selection's item key is empty, the slot is cleared.
	 */
	bool SetSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);
	bool AddSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);
	bool RemoveSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);
	bool SetInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values);
	bool ClearInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath);
	bool ClearAllInstanceParameterOverrides();

	/** Returns true if the staged Instance may be edited, raising a script error if not. */
	virtual bool CanModifyStagedInstance() const
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::CanModifyStagedInstance, return false;);

	/** Records an edit made to the staged Instance by one of the authoring operations above. */
	virtual void OnStagedInstanceAuthored()
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::OnStagedInstanceAuthored, );

	/** Records the session state in the current transaction, so that Undo restores it with the edit. */
	virtual void RecordState()
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::RecordState, );

	virtual bool IsUndoRedoInProgress() const
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::IsUndoRedoInProgress, return false;);

	virtual TMap<FString, FMetaHumanSessionClientChanges>& GetMutableChangesByClient()
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::GetMutableChangesByClient, static TMap<FString, FMetaHumanSessionClientChanges> Empty; return Empty;);

	virtual const TMap<FString, FMetaHumanSessionClientChanges>& GetChangesByClient() const
		PURE_VIRTUAL(UMetaHumanEditingSessionBase::GetChangesByClient, static TMap<FString, FMetaHumanSessionClientChanges> Empty; return Empty;);

	/**
	 * Attribute a change to the client that made it. A write belongs to the client whose handle was used
	 * in the same frame, otherwise to the user if an interactive client is connected, otherwise it's an
	 * external write, which is logged and reported to the next handle call.
	 */
	void AttributeChange(const FString& Thing);

	/** Called once Apply or Discard succeeds: forgets attributions, closes script handles and releases the session if unused. */
	void OnChangesResolved(const FText& HandleCloseReason);

	/** Refuses a script client's Apply or Discard while other clients have unapplied changes, unless it opts in. */
	TValueOrError<void, FText> CheckOtherClientsChanges(const UMetaHumanSessionHandleBase& Caller, bool bIncludeOtherClientsChanges, const FText& Operation) const;

	/** Reports a write to a stale or unscoped staged object. */
	void ReportExternalWrite(const FString& Message);

	void CloseAllHandles(const FText& Reason);

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanInstance> StagedInstance;

	// Only sessions initialized by the subsystem become active, so class defaults and directly constructed objects never pose as workspaces.
	bool bActive = false;

private:
	friend class UMetaHumanCollectionEditingSubsystem;

	bool ValidateSelectionSlot(const FMetaHumanPipelineSlotSelection& Selection, const TCHAR* Operation) const;
	FString ResolveWritingClientKey() const;
	void NoteHandleCall(UMetaHumanSessionHandleBase* Handle);
	void ReleaseIfUnused();

	// Not transacted: Undo must never resurrect closed handles.
	UPROPERTY(Transient, NonTransactional)
	TArray<TObjectPtr<UMetaHumanSessionHandleBase>> Handles;

	TWeakObjectPtr<UMetaHumanSessionHandleBase> LastCallingHandle;
	uint64 LastHandleCallFrame = 0;
	// External writes not yet reported to a script client through a handle call.
	TArray<FString> UnreportedExternalWrites;
};
