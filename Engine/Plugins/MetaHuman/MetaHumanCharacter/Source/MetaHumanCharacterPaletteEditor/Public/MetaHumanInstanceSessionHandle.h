// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanSessionHandleBase.h"
#include "MetaHumanInstanceSessionHandle.generated.h"

class UMetaHumanInstanceEditingSession;

/** A client's handle to a standalone Instance session. See UMetaHumanSessionHandleBase. */
UCLASS(Transient)
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanInstanceSessionHandle : public UMetaHumanSessionHandleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanInstance* GetSourceInstance() const;

	/** Commit staged edits as a single undoable transaction. See UMetaHumanCollectionSessionHandle::ApplyChanges. */
	UFUNCTION(meta = (PythonCallable))
	bool ApplyChanges(bool bIncludeOtherClientsChanges = false, bool bOverwriteUndoConflict = false);

	/** Discard all staged edits and undo conflicts. See UMetaHumanCollectionSessionHandle::DiscardChanges. */
	UFUNCTION(meta = (PythonCallable))
	bool DiscardChanges(bool bIncludeOtherClientsChanges = false);

	TValueOrError<void, FText> TryApplyChanges(bool bIncludeOtherClientsChanges = false, bool bOverwriteUndoConflict = false);
	TValueOrError<void, FText> TryDiscardChanges(bool bIncludeOtherClientsChanges = false);

	/** Replace staged selections atomically, retaining unrelated Instance authoring settings. */
	bool ReplaceSlotSelections(const TArray<FMetaHumanPipelineSlotSelection>& NewSelections);

	/** Returns the session, or null once the handle is closed. */
	UMetaHumanInstanceEditingSession* GetSession() const;
};
