// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "AIAssistantAgentUndoRecords.h"

class UAIAssistantAgentTransBuffer;
class UTransactor;
enum class EPackageReloadPhase : uint8;
class FPackageReloadedEvent;

namespace UE::AIAssistant
{

class FAgentCreatedObjectTracker;

/**
 * Per-conversation undo for agent tool calls.
 *
 * Owns the capture side (a transaction buffer and created-object tracker per
 * tool call, kept apart so overlapping calls do not mix) and the undo side
 * (per-conversation queues of committed calls built on
 * reinstancing-safe records). Agent edits captured by a span stay out of the
 * editor's own undo queue - a span that cannot install, because the editor
 * already had a transaction open, leaves that call's edits in it instead - and
 * rollback never goes through UEditorEngine::UndoTransaction - no
 * engine transaction record is ever applied, and no global undo broadcast
 * reaches open asset editors. Blueprint reinstancing remaps every live record
 * store the same way the engine fixes up its own transaction buffer.
 *
 * Editor lifecycle events that reset the editor undo queue (PIE, map change,
 * package reload) drop the agent queues too, and so does the editor cleansing
 * the outgoing world: that runs ahead of the map-change broadcasts, and the
 * records' hard references would otherwise be reported as world leaks. Record
 * validation at restore time is the backstop for anything the triggers miss. Every method runs on
 * the game thread, construction and destruction included.
 */
class FAgentUndoManager final
{
public:
	FAgentUndoManager();
	~FAgentUndoManager();

	FAgentUndoManager(const FAgentUndoManager&) = delete;
	FAgentUndoManager& operator=(const FAgentUndoManager&) = delete;

	/**
	 * Start capturing one tool call's edits, giving it its own buffer, record
	 * store and created-object tracker. Flushes pending Blueprint compilation
	 * so compile-on-load reinstances land outside the call.
	 *
	 * Calls overlap: a backgrounded tool keeps capturing while later calls run.
	 * The buffer is handed out by GetCaptureBuffer and installed at
	 * GEditor->Trans by whoever runs the call's code, for the spans of
	 * game-thread time it runs in. A call's edits are its own for as long as
	 * its own buffer is the installed one; work it does inside another call's
	 * span belongs to that call, since spans do not nest.
	 *
	 * @param ToolCallId Identifies the call for the rest of its lifecycle. Must
	 *        be non-empty and not already capturing.
	 * @param ConversationId Conversation the call's entry belongs to.
	 * @param ToolCallName Tool name, for entry metadata and logging.
	 * @return Success, or an error describing why capture cannot start. Another
	 *         call's transaction is not a conflict.
	 */
	TValueOrError<void, FString> BeginToolCall(
		const FString& ToolCallId,
		const FString& ConversationId,
		const FString& ToolCallName);

	/**
	 * Finish a call and keep its work, queueing it as an undo entry for its
	 * conversation (calls that captured nothing queue nothing).
	 *
	 * @param ToolCallId Call to finish. No-op if it is not capturing.
	 */
	void FinalizeToolCall(const FString& ToolCallId);

	/**
	 * Finish a call and roll its work back through the record store's validated
	 * restore. Nothing is queued. Records for objects that a queued entry,
	 * another capturing call, or work kept for good captured after this call
	 * did are skipped, since restoring them would wipe that later edit.
	 *
	 * @param ToolCallId Call to roll back. No-op if it is not capturing.
	 * @return One report per record, in restore order.
	 */
	TArray<FAgentRecordRestoreReport> AbortToolCall(const FString& ToolCallId);

	/**
	 * Finish a call without restoring anything and without queueing an entry (a
	 * tool-call scope destroyed without Complete or Abort). Its changes stay
	 * applied, so queued entries and capturing calls that captured its objects
	 * before it did are blocked from restoring over them first.
	 *
	 * @param ToolCallId Call to discard. No-op if it is not capturing.
	 */
	void DiscardToolCall(const FString& ToolCallId);

	/**
	 * @param ToolCallId Call to test.
	 * @return true while that call is capturing.
	 */
	bool IsToolCallOpen(const FString& ToolCallId) const;

	/**
	 * The buffer a call's edits are captured into, for whoever installs it
	 * around the spans that call runs in.
	 *
	 * @param ToolCallId Call whose buffer is wanted.
	 * @return The call's buffer, or null when it is not capturing.
	 */
	TWeakObjectPtr<UTransactor> GetCaptureBuffer(const FString& ToolCallId) const;

	/**
	 * Whether any call is capturing, in any conversation. Work a tool causes
	 * outside its own spans is still the agent's - the save
	 * PrepareSuccessfulToolCompletion runs between a call's last span and its
	 * Complete, for one - so package attribution asks this rather than which
	 * buffer is installed. It is as wide as the longest open call, which a
	 * backgrounded call makes wider than a user edit at the same moment.
	 *
	 * @return true while at least one call is capturing.
	 */
	bool IsAnyToolCallOpen() const;

	/**
	 * Whether one conversation has a call capturing. A decision about that
	 * conversation's work has to wait for its own calls, not for every other
	 * conversation's.
	 *
	 * @param ConversationId Conversation to test.
	 * @return true while at least one of its calls is capturing.
	 */
	bool IsConversationCapturing(const FString& ConversationId) const;

	/**
	 * Undo the newest committed entry for a conversation. A record that
	 * restores goes back the way the agent found it whatever has happened to it
	 * since; records that cannot be applied safely - excluded classes, classes
	 * with a newer version, unresolvable objects - are skipped, as are those
	 * another entry, a capturing call, or work kept for good captured later,
	 * whatever the queue order, so read the reports rather than assuming a
	 * full rollback.
	 *
	 * @param ConversationId Conversation whose newest entry is undone.
	 * @return Restore reports, or unset if the conversation has no entries.
	 */
	TOptional<TArray<FAgentRecordRestoreReport>> UndoLastEntry(const FString& ConversationId);

	/**
	 * Undo every committed entry for a conversation (a rejected pending-file
	 * decision), restoring their records together newest capture first, so an
	 * object its overlapping calls both edited ends at the oldest pre-state. A
	 * record that restores goes back the way the agent found it whatever has
	 * happened to it since; records that cannot be applied safely, and those
	 * another conversation's entry, a capturing call, or work kept for good
	 * captured later, are skipped, so read the reports.
	 *
	 * @param ConversationId Conversation whose entries are undone.
	 * @return Restore reports across all undone entries, in restore order.
	 */
	TArray<FAgentRecordRestoreReport> UndoAllEntries(const FString& ConversationId);

	/**
	 * Long package names touched by a conversation's committed entries, for
	 * pending-file reporting.
	 *
	 * @param ConversationId Conversation to report packages for.
	 * @return Unique long package names.
	 */
	TSet<FString> GetTouchedPackageNames(const FString& ConversationId) const;

	/**
	 * Set a callback invoked whenever conversations' committed entries change
	 * (commit, undo, drop, budget eviction), with the affected conversation
	 * IDs. Owners use it to refresh user-facing views of the queue.
	 *
	 * @param InOnEntriesChanged Change callback; may be null to disconnect.
	 */
	void SetOnEntriesChanged(TFunction<void(const TArray<FString>&)> InOnEntriesChanged);

	/**
	 * Number of committed undo entries for a conversation.
	 *
	 * @param ConversationId Conversation to count entries for.
	 * @return Entry count.
	 */
	int32 GetEntryCount(const FString& ConversationId) const;

	/**
	 * Drop all committed entries for one conversation without restoring, keeping
	 * their changes for good. Other entries and capturing calls that captured
	 * those objects before the dropped entries did are blocked from restoring
	 * over the changes, since after this nothing records that the dropped
	 * entries held those objects.
	 *
	 * @param ConversationId Conversation whose entries are dropped.
	 */
	void DropConversation(const FString& ConversationId);

	/**
	 * Drop every queue and discard any open window without restoring.
	 *
	 * @param Reason Human-readable reason, logged for diagnosis.
	 */
	void DropAll(const FString& Reason);

private:
	// Lets specs drive the private lifecycle handlers without broadcasting
	// engine-global delegates (whose other listeners misbehave headless).
	friend class FAgentUndoManagerTestAccessor;

	/** One committed capture window. */
	struct FAgentUndoEntry
	{
		FString ConversationId;
		FString ToolCallName;
		TSharedPtr<FAgentUndoRecordStore> Records;
	};

	/** State that only exists while one tool call is capturing. */
	struct FToolCallCapture
	{
		FString ConversationId;
		FString ToolCallName;

		/**
		 * This call's buffer. Private to the call, so an overlapping call's
		 * edits stay out of it, and rooted here for as long as the call holds
		 * it.
		 */
		TStrongObjectPtr<UAIAssistantAgentTransBuffer> Buffer;

		/**
		 * Records for the whole call rather than per span: an object touched in
		 * several of a call's spans keeps the state it had before the first.
		 */
		TSharedPtr<FAgentUndoRecordStore> Store;

		TUniquePtr<FAgentCreatedObjectTracker> Tracker;
	};

	/**
	 * Close a call's capture machinery (tracker flush, store unwiring) and hand
	 * back its record store, or null if it was not capturing.
	 */
	TSharedPtr<FAgentUndoRecordStore> CloseToolCall(const FString& ToolCallId);

	/**
	 * Whether a transaction is open on a buffer that is not one of ours. A
	 * capturing call's own transaction is no reason to refuse a new call.
	 */
	bool IsEditorsOwnTransactionActive() const;

	/**
	 * Collect what every queued entry and every capturing call holds. A restore
	 * checks against this once its own work is out of the queue. Entries queue
	 * in the order calls finish, which for overlapping calls differs from the
	 * order they captured in, so the capture sequences are what order them.
	 *
	 * Flushes each capturing call's creations into its store first, so what
	 * those calls have built so far counts as held rather than waiting for them
	 * to close.
	 *
	 * @return Objects held, with the newest capture sequence each is held at.
	 */
	FAgentHeldCaptures CollectHeldCaptures();

	/**
	 * Block every queued entry and every call still capturing from restoring
	 * over work kept for good. Once that work's store is gone nothing records
	 * that it held these objects, so they have to be told before it goes.
	 * Flushes each capturing call's creations into its store first, so a
	 * creation the kept work edited is blocked too.
	 *
	 * @param Kept Store whose changes are being kept.
	 */
	void BlockRestoresOverKeptWork(const FAgentUndoRecordStore& Kept);

	/**
	 * Move what each capturing call has created so far from its tracker into
	 * its store. A creation waits in the tracker until its call closes, so until
	 * then nothing checking or blocking that store can see it.
	 */
	void FlushCapturingCallsCreations();

	/**
	 * Drop the oldest entries until the queue fits the byte budget, keeping
	 * their changes for good the way DropConversation does.
	 */
	void EnforceQueueBudget();

	/** Invoke the entries-changed callback for the given conversations. */
	void NotifyEntriesChanged(const TArray<FString>& ConversationIds);

	/**
	 * Discard every capturing call and drop every entry that keeps alive an
	 * object about to be torn down, or anything inside it, keeping their
	 * changes for good the way DiscardToolCall and DropConversation do. Calls
	 * and entries holding none of it are left in place. Notifies the
	 * conversations whose entries were dropped.
	 *
	 * @param Outer Object about to be torn down.
	 * @param Reason Human-readable reason, logged for diagnosis.
	 */
	void DropHoldersOfObjectsWithin(const UObject& Outer, const FString& Reason);

	/** Drop what a capturing call recorded and created so far, keeping those changes for good. Its later spans record into the emptied store. */
	void DropToolCallRecordsSoFar(const FString& ToolCallId);

	void HandleObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstances);
	void HandlePreBeginPIE(const bool bIsSimulating);
	void HandlePrepareToCleanse(UObject* Object);
	void HandleMapChange(uint32 MapChangeFlags);
	void HandleMapOpened(const FString& Filename, bool bAsTemplate);
	void HandlePackageReloaded(EPackageReloadPhase Phase, FPackageReloadedEvent* Event);

	/** Calls still capturing, keyed by tool call id. */
	TMap<FString, TUniquePtr<FToolCallCapture>> ToolCallCaptures;

	/** Committed entries, oldest first, across all conversations. */
	TArray<TUniquePtr<FAgentUndoEntry>> Entries;

	/** Byte budget for all queued entries; oldest entries drop first. */
	SIZE_T MaxQueuedBytes = 0;

	/** Called with affected conversation IDs when committed entries change. */
	TFunction<void(const TArray<FString>&)> OnEntriesChanged;

	FDelegateHandle ObjectsReinstancedHandle;
	FDelegateHandle PreBeginPIEHandle;
	FDelegateHandle PrepareToCleanseHandle;
	FDelegateHandle MapChangeHandle;
	FDelegateHandle MapOpenedHandle;
	FDelegateHandle PackageReloadedHandle;
};

} // namespace UE::AIAssistant
