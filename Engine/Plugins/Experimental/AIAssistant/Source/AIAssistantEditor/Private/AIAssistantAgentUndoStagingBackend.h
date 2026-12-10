// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "AIAssistantAgentUndoManager.h"
#include "AIAssistantStagingBackend.h"

class FObjectPreSaveContext;
class UPackage;

namespace UE::AIAssistant
{

/**
 * Staging backend that adds a per-agent undo queue around an optional
 * file-level backend.
 *
 * Each tool call runs inside a capture window: its object edits are recorded
 * as reinstancing-safe records instead of entering the editor's undo queue.
 * When the tool succeeds, the window commits as an undo entry for the call's
 * conversation; when it fails (scope Abort), the window's changes are rolled
 * back.
 *
 * The pending file list shows the union of both layers: the wrapped backend's
 * files merged with the packages touched by the conversation's committed undo
 * entries. Pending-file decisions resolve per layer: accept stops tracking;
 * reject rolls back through the wrapped file-level backend when one exists
 * (it owns disk state), otherwise by undoing all of the conversation's
 * entries through the record store.
 *
 * A tool call is never blocked by the undo queue: if a capture window cannot
 * open (e.g. a user transaction is active), the call runs without rollback
 * for that window and the degradation is logged.
 *
 * Instances must be created via MakeShared (scopes hold a weak reference to
 * survive backend teardown during an in-flight tool call).
 */
class FAgentUndoStagingBackend final
	: public IAgentStagingBackend
	, public TSharedFromThis<FAgentUndoStagingBackend>
{
public:
	/**
	 * Construct the decorator.
	 *
	 * @param InInnerBackend File-level backend to wrap; may be null when no
	 *        file-level staging is enabled.
	 */
	explicit FAgentUndoStagingBackend(TSharedPtr<IAgentStagingBackend> InInnerBackend);
	virtual ~FAgentUndoStagingBackend() override;

	/** @return The undo manager owning the capture windows and queues. */
	FAgentUndoManager& GetUndoManager();

	//~ Begin IAgentStagingBackend Interface.
	virtual FName GetBackendName() const override;
	virtual TValueOrError<TUniquePtr<IToolCallScope>, FString> BeginToolCall(
		const FString& ToolCallName,
		const TOptional<FString>& ToolCallId,
		const FString& ConversationId) override;
	virtual void OnPendingFileDecision(const FOnPendingFileDecisionOptions& Options) override;
	virtual void SetOnUpdatePendingFileList(
		FOnUpdatePendingFileList InOnUpdatePendingFileList) override;
	virtual TArray<FPendingFileMetadata> GetPendingFiles(
		const FString& ConversationId) const override;
	virtual void Reset() override;
	//~ End IAgentStagingBackend Interface.

private:
	class FScope;

	// Lets specs record a package as agent-created without saving one for real.
	friend class FAgentUndoStagingBackendTestAccessor;

	/**
	 * Files touched by the conversation's committed undo entries: the packages
	 * of the recorded objects, mapped to their files on disk.
	 */
	TArray<FPendingFileMetadata> GetOwnPendingFiles(const FString& ConversationId) const;

	/** Emit the merged (inner + own) pending file list for a conversation. */
	void EmitPendingFileList(const FString& ConversationId);

	/**
	 * Note a package as one the agent created, so its row reports Added rather
	 * than Modified.
	 *
	 * @param Package Package saved for the first time inside a tool call.
	 */
	void RecordPackageCreatedByAgent(UPackage& Package);

	/**
	 * Whether the package of this name is one the agent created.
	 *
	 * Game thread, and not from inside a package save: the set access is
	 * guarded, but resolving the name goes through FindPackage, which is fatal
	 * while garbage collection holds the UObject hash tables or while package
	 * data is being serialized.
	 *
	 * @param LongPackageName Package name, as the undo manager reports it.
	 * @return True when a loaded package of that name was recorded as created.
	 */
	bool WasPackageCreatedByAgent(const FString& LongPackageName) const;

	/**
	 * Pre-save hook; records first saves that happen inside a capture window.
	 *
	 * Game thread only, like the rest of this class. The engine may raise a
	 * save on whichever thread is writing, and such a call is refused rather
	 * than served: the package then reports Modified instead of Added.
	 *
	 * @param Package Package being saved; ignored when null.
	 * @param Context Save context; a procedural save is never an agent edit.
	 */
	void HandlePackagePreSave(UPackage* Package, FObjectPreSaveContext Context);

	/** Wrapped file-level backend; may be null. */
	TSharedPtr<IAgentStagingBackend> InnerBackend;

	/** Sink pending-file-list updates are emitted through; may be null. */
	FOnUpdatePendingFileList OnUpdatePendingFileList;

	/** Packages the agent created; weak, so a discarded package stops matching. */
	TSet<TWeakObjectPtr<UPackage>> PackagesCreatedByAgent;

	/** Subscription to UPackage::PreSavePackageWithContextEvent; removed on destruction. */
	FDelegateHandle PreSavePackageHandle;

	/** Owns capture windows, queues, and lifecycle subscriptions. */
	TUniquePtr<FAgentUndoManager> UndoManager;
};

} // namespace UE::AIAssistant
