// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"

#include "Async/Future.h"

#include "LoreArgs.h"
#include "LoreEvents.h"
#include "LoreResult.h"

/**
 * Which thread an asynchronous operation's future is fulfilled on.
 *
 * The hop onto it happens before the promise is set, never inside the continuation: a continuation
 * attached to the future runs the moment the promise is fulfilled, so fulfilling on a Lore worker
 * thread would mean caller code had already started running inside Lore's runtime.
 */
enum class ELoreCompletionThread : uint8
{
	/**
	 * A UE background worker, never the game thread and never the thread that delivered END.
	 *
	 * The default, because it matches where this work runs today: post-call side effects already
	 * execute on the source-control command thread once a blocking call has returned.
	 */
	WorkerThread,

	/** The game thread, for a continuation that touches Slate, UObjects or provider state. */
	GameThread,
};

/**
 * The Lore operation entry points.
 *
 * One function per native lore_*() call, each taking what the native function does: the globals, the
 * arguments, and the event callback configuration. The entry points over a lore_*_async() call take
 * the thread to complete on as well, and hand back a future rather than a result.
 */
namespace LoreCore
{

/**
 * Removes every stored authentication identity and token, blocking until the operation finishes.
 *
 * Lore emits no events of its own for this operation, so the outcome is the returned result.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreAuthClear(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthClearArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthClear, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthClearAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthClearArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the stored authentication identities, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_AUTH_IDENTITY once per stored identity, across every endpoint.
 * Read them from the callback with FLoreEventView::AsAuthIdentity().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreAuthList(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves identities to display names out of locally stored tokens, blocking until the operation
 * finishes.
 *
 * The auth service is never contacted: the names come from decoding cached tokens, and an identity
 * with no local token resolves to its own ID.
 *
 * Lore emits one of [LORE_EVENT_AUTH_USER_INFO | LORE_EVENT_AUTH_USER_TOKEN]
 * Read them from the callback with FLoreEventView::[AsAuthUserInfo() | AsAuthUserToken()].
 * The token events arrive only for the identities that have one, and only when asked for.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreAuthLocalUserInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLocalUserInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthLocalUserInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthLocalUserInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLocalUserInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Authenticates through a browser-based login flow, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_AUTH_URL | LORE_EVENT_AUTH_PENDING | LORE_EVENT_AUTH_USER_INFO]
 * Read them from the callback with FLoreEventView::[AsAuthUrl() | AsAuthPending() |
 * AsAuthUserInfo()].
 * The URL arrives only when the call asked for it rather than for a browser, the pending event
 * once per poll while the login awaits approval, and the user info once the login has gone through.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns. This blocks for as long as the user takes to complete the login.
 */
LORECORE_API FLoreResult LoreAuthLoginInteractive(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLoginInteractiveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthLoginInteractive, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives, which
 * is no sooner than the user completes the login.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthLoginInteractiveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLoginInteractiveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Authenticates with a token the caller already holds, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_AUTH_USER_INFO once the token has been accepted.
 * Read it from the callback with FLoreEventView::AsAuthUserInfo().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreAuthLoginWithToken(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLoginWithTokenArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthLoginWithToken, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthLoginWithTokenAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLoginWithTokenArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes stored authentication and authorization tokens, blocking until the operation finishes.
 *
 * Lore emits no events of its own for this operation, so the outcome is the returned result.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreAuthLogout(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLogoutArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthLogout, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthLogoutAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthLogoutArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves user IDs to display names against the remote auth service, blocking until the operation
 * finishes. Requires an authenticated connection.
 *
 * Lore emits LORE_EVENT_AUTH_USER_INFO once per resolved user.
 * Read them from the callback with FLoreEventView::AsAuthUserInfo().
 * A call that names no users resolves the current one from local tokens instead, without going to
 * the service.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreAuthUserInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthUserInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreAuthUserInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreAuthUserInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreAuthUserInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Archives a branch in the repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_BRANCH_ARCHIVE
 * Read it from the callback with FLoreEventView::AsBranchArchive().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchArchive(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchArchiveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchArchive, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchArchiveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchArchiveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Creates a new branch in the repository, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_CREATE | LORE_EVENT_LINK_BRANCH_CREATE]
 * Read them from the callback with FLoreEventView::[AsBranchCreate() | AsLinkBranchCreate()].
 * The link event arrives once per linked repository mount.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchCreate(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchCreateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchCreate, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchCreateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchCreateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports the changes and conflicts between two branches, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_DIFF_BEGIN | LORE_EVENT_BRANCH_DIFF_CHANGE_BEGIN |
 * LORE_EVENT_BRANCH_DIFF_CHANGE | LORE_EVENT_BRANCH_DIFF_CHANGE_END |
 * LORE_EVENT_BRANCH_DIFF_CONFLICT_BEGIN | LORE_EVENT_BRANCH_DIFF_CONFLICT |
 * LORE_EVENT_BRANCH_DIFF_CONFLICT_END | LORE_EVENT_BRANCH_DIFF_END]
 * Read them from the callback with FLoreEventView::[AsBranchDiffBegin() |
 * AsBranchDiffChangeBegin() | AsBranchDiffChange() | AsBranchDiffChangeEnd() |
 * AsBranchDiffConflictBegin() | AsBranchDiffConflict() | AsBranchDiffConflictEnd() |
 * AsBranchDiffEnd()].
 * The change and conflict events arrive once per differing file.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchDiff(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchDiffArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchDiff, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchDiffAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchDiffArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves metadata about a specific branch, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_BRANCH_INFO
 * Read it from the callback with FLoreEventView::AsBranchInfo().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the revisions a branch's LATEST has held, most recent first, blocking until the
 * operation finishes.
 *
 * Lore emits LORE_EVENT_BRANCH_LATEST_LIST_ENTRY
 * Read it from the callback with FLoreEventView::AsBranchLatestListEntry().
 * The entry event arrives once per revision.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchLatestList(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchLatestListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchLatestList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchLatestListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchLatestListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the branches of the repository, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_LIST_BEGIN | LORE_EVENT_BRANCH_LIST_ENTRY |
 * LORE_EVENT_BRANCH_LIST_END]
 * Read them from the callback with FLoreEventView::[AsBranchListBegin() | AsBranchListEntry() |
 * AsBranchListEnd()].
 * The entry event arrives once per branch.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchList(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Abandons an in-progress merge and puts the working state back, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_ABORT_BEGIN | LORE_EVENT_BRANCH_MERGE_ABORT_END |
 * LORE_EVENT_REVISION_SYNC_PROGRESS]
 * Read them from the callback with FLoreEventView::[AsBranchMergeAbortBegin() |
 * AsBranchMergeAbortEnd() | AsRevisionSyncProgress()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeAbort(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeAbortArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeAbort, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeAbortAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeAbortArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Merges the current branch's staged changes into another branch, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_INTO_FILE_BEGIN | LORE_EVENT_BRANCH_MERGE_INTO_FILE |
 * LORE_EVENT_BRANCH_MERGE_INTO_FILE_END | LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_BEGIN |
 * LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_PROGRESS | LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_END |
 * LORE_EVENT_BRANCH_MERGE_INTO_REVISION | LORE_EVENT_BRANCH_MERGE_INTO_SYNC_BEGIN |
 * LORE_EVENT_BRANCH_MERGE_INTO_SYNC_END | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_COMMIT_BEGIN | LORE_EVENT_REVISION_COMMIT_PROGRESS |
 * LORE_EVENT_REVISION_COMMIT_END | LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA |
 * LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsBranchMergeIntoFileBegin() |
 * AsBranchMergeIntoFile() | AsBranchMergeIntoFileEnd() | AsBranchMergeIntoFragmentBegin() |
 * AsBranchMergeIntoFragmentProgress() | AsBranchMergeIntoFragmentEnd() |
 * AsBranchMergeIntoRevision() | AsBranchMergeIntoSyncBegin() | AsBranchMergeIntoSyncEnd() |
 * AsRevisionSyncProgress() | AsRevisionCommitBegin() | AsRevisionCommitProgress() |
 * AsRevisionCommitEnd() | AsRevisionCommitRevision() | AsMetadata() | AsFragmentWrite()].
 * The commit events arrive only when the merge raised no conflicts.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeInto(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeIntoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeInto, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeIntoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeIntoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Marks conflicted paths as resolved, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_RESOLVE_FILE |
 * LORE_EVENT_BRANCH_MERGE_RESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsBranchMergeResolveFile() |
 * AsBranchMergeResolveRevision()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeResolve(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeResolveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeResolve, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeResolveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeResolveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves conflicted paths by keeping the local side, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_RESOLVE_FILE |
 * LORE_EVENT_BRANCH_MERGE_RESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsBranchMergeResolveFile() |
 * AsBranchMergeResolveRevision()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeResolveMine(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeResolveMineArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeResolveMine, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeResolveMineAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeResolveMineArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves conflicted paths by keeping the incoming side, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_RESOLVE_FILE |
 * LORE_EVENT_BRANCH_MERGE_RESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsBranchMergeResolveFile() |
 * AsBranchMergeResolveRevision()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeResolveTheirs(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeResolveTheirsArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeResolveTheirs, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeResolveTheirsAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeResolveTheirsArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Puts the conflicted files of an in-progress merge back as the merge left them, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_CONFLICT_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_FILE]
 * Read them from the callback with FLoreEventView::[AsBranchMergeConflictFile() |
 * AsRevisionSyncProgress() | AsRevisionSyncFile()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeRestart(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeRestartArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeRestart, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeRestartAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeRestartArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Merges another branch into the current one, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_START_BEGIN | LORE_EVENT_BRANCH_MERGE_START_END |
 * LORE_EVENT_BRANCH_MERGE_CONFLICT_FILE | LORE_EVENT_BRANCH_MERGE_LINK_SKIPPED |
 * LORE_EVENT_REVISION_SYNC_PROGRESS | LORE_EVENT_REVISION_SYNC_FILE | LORE_EVENT_FILE_STAGE_FILE |
 * LORE_EVENT_REVISION_COMMIT_BEGIN | LORE_EVENT_REVISION_COMMIT_PROGRESS |
 * LORE_EVENT_REVISION_COMMIT_END | LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA |
 * LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsBranchMergeStartBegin() |
 * AsBranchMergeStartEnd() | AsBranchMergeConflictFile() | AsBranchMergeLinkSkipped() |
 * AsRevisionSyncProgress() | AsRevisionSyncFile() | AsFileStageFile() | AsRevisionCommitBegin() |
 * AsRevisionCommitProgress() | AsRevisionCommitEnd() | AsRevisionCommitRevision() | AsMetadata() |
 * AsFragmentWrite()].
 * The link-skipped event arrives once per link left out of the merge, and the commit events only
 * when the merge raised no conflicts and was not asked to stop short of committing.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeStart(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeStartArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeStart, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeStartAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeStartArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Marks resolved paths as conflicted again, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_MERGE_UNRESOLVE_FILE |
 * LORE_EVENT_BRANCH_MERGE_UNRESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsBranchMergeUnresolveFile() |
 * AsBranchMergeUnresolveRevision()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMergeUnresolve(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeUnresolveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMergeUnresolve, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMergeUnresolveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMergeUnresolveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes metadata keys from a branch, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMetadataClear(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMetadataClearArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMetadataClear, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMetadataClearAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMetadataClearArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the metadata of a branch, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA
 * Read them from the callback with FLoreEventView::AsMetadata().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMetadataGet(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMetadataGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMetadataGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMetadataGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMetadataGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Sets metadata key-value pairs on a branch, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchMetadataSet(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMetadataSetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchMetadataSet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchMetadataSetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchMetadataSetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Enables write protection on a branch to prevent direct commits, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_BRANCH_PROTECT
 * Read it from the callback with FLoreEventView::AsBranchProtect().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchProtect(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchProtectArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchProtect, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchProtectAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchProtectArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Pushes the local commits of a branch to the remote repository, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_PUSH | LORE_EVENT_BRANCH_PUSH_BRANCH_CREATE_BEGIN |
 * LORE_EVENT_BRANCH_PUSH_BRANCH_CREATE_END | LORE_EVENT_BRANCH_PUSH_REVISION_UPDATE_BEGIN |
 * LORE_EVENT_BRANCH_PUSH_REVISION_UPDATE_END | LORE_EVENT_BRANCH_PUSH_FRAGMENT_BEGIN |
 * LORE_EVENT_BRANCH_PUSH_FRAGMENT_PROGRESS | LORE_EVENT_BRANCH_PUSH_FRAGMENT_END |
 * LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_BEGIN | LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_UPDATE |
 * LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_END]
 * Read them from the callback with FLoreEventView::[AsBranchPush() |
 * AsBranchPushBranchCreateBegin() | AsBranchPushBranchCreateEnd() |
 * AsBranchPushRevisionUpdateBegin() | AsBranchPushRevisionUpdateEnd() |
 * AsBranchPushFragmentBegin() | AsBranchPushFragmentProgress() | AsBranchPushFragmentEnd() |
 * AsBranchPushRevisionPushBegin() | AsBranchPushRevisionPushUpdate() |
 * AsBranchPushRevisionPushEnd()].
 * The branch-create events arrive only on the first push of a branch.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchPush(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchPushArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchPush, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchPushAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchPushArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resets the current branch to a specific revision, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_RESET | LORE_EVENT_BRANCH_MULTIPLE_INSTANCE]
 * Read them from the callback with FLoreEventView::[AsBranchReset() | AsBranchMultipleInstance()].
 * The multiple-instance warning arrives only when the reset lands on a revision of another branch
 * that other local instances have checked out.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchReset(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchResetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchReset, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchResetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchResetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Switches to a different branch and updates the working directory, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_BRANCH_SWITCH_BEGIN | LORE_EVENT_BRANCH_SWITCH_END |
 * LORE_EVENT_BRANCH_MULTIPLE_INSTANCE | LORE_EVENT_REVISION_SYNC_TARGET |
 * LORE_EVENT_REVISION_SYNC_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_REVISION | LORE_EVENT_FILTER_EXCLUDE | LORE_EVENT_REVISION_RESOLVE]
 * Read them from the callback with FLoreEventView::[AsBranchSwitchBegin() | AsBranchSwitchEnd() |
 * AsBranchMultipleInstance() | AsRevisionSyncTarget() | AsRevisionSyncFile() |
 * AsRevisionSyncProgress() | AsRevisionSyncRevision() | AsFilterExclude() | AsRevisionResolve()].
 * The sync file and filter events arrive once per realized or excluded path, and the
 * multiple-instance warning only when other local instances have the target branch checked out.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchSwitch(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchSwitchArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchSwitch, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchSwitchAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchSwitchArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes write protection from a branch, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_BRANCH_UNPROTECT
 * Read it from the callback with FLoreEventView::AsBranchUnprotect().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreBranchUnprotect(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchUnprotectArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreBranchUnprotect, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreBranchUnprotectAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreBranchUnprotectArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Attributes each line of a file to the revision that last changed it, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_FILE_AUDIT once per range of lines sharing an attribution, most recently
 * changed first rather than in line order.
 * Read them from the callback with FLoreEventView::AsFileAudit().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileAudit(
	const FLoreGlobalArgs& Globals,
	const FLoreFileAuditArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileAudit, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileAuditAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileAuditArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Adds dependency relationships between files, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_DEPENDENCY_ADD_BEGIN | LORE_EVENT_FILE_DEPENDENCY_ADD_ENTRY |
 * LORE_EVENT_FILE_DEPENDENCY_ADD_END]
 * Read them from the callback with FLoreEventView::[AsFileDependencyAddBegin() |
 * AsFileDependencyAddEntry() | AsFileDependencyAddEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDependencyAdd(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDependencyAddArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDependencyAdd, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDependencyAddAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDependencyAddArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Queries the dependency information of files, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_DEPENDENCY_LIST_BEGIN | LORE_EVENT_FILE_DEPENDENCY_LIST_FILE |
 * LORE_EVENT_FILE_DEPENDENCY_LIST_ENTRY | LORE_EVENT_FILE_DEPENDENCY_LIST_FILE_END |
 * LORE_EVENT_FILE_DEPENDENCY_LIST_END]
 * Read them from the callback with FLoreEventView::[AsFileDependencyListBegin() |
 * AsFileDependencyListFile() | AsFileDependencyListEntry() | AsFileDependencyListFileEnd() |
 * AsFileDependencyListEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDependencyList(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDependencyListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDependencyList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDependencyListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDependencyListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes dependency relationships between files, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_DEPENDENCY_REMOVE_BEGIN |
 * LORE_EVENT_FILE_DEPENDENCY_REMOVE_ENTRY | LORE_EVENT_FILE_DEPENDENCY_REMOVE_END]
 * Read them from the callback with FLoreEventView::[AsFileDependencyRemoveBegin() |
 * AsFileDependencyRemoveEntry() | AsFileDependencyRemoveEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDependencyRemove(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDependencyRemoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDependencyRemove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDependencyRemoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDependencyRemoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports which files differ between two revisions, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_FILE_DIFF once per differing file.
 * Read them from the callback with FLoreEventView::AsFileDiff().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDiff(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDiffArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDiff, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDiffAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDiffArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Marks files as dirty in the staged state without staging their content, blocking until the
 * operation finishes.
 *
 * The recorded action, whether modify, add, delete or revert-add, is not passed in: it is inferred
 * from whether the file exists on disk and from the current revision state.
 *
 * Lore emits one of [LORE_EVENT_PATH_IGNORE | LORE_EVENT_FILTER_EXCLUDE]
 * Read them from the callback with FLoreEventView::[AsPathIgnore() | AsFilterExclude()].
 * The ignore events arrive only for input paths that do not resolve to a repository-relative path.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDirty(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDirtyArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDirty, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDirtyAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDirtyArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Marks a file as dirty-copied from one path to another in the staged state, blocking until the
 * operation finishes.
 *
 * The file system is never touched: a destination node is created and the source node is left as it
 * was.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDirtyCopy(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDirtyCopyArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDirtyCopy, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDirtyCopyAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDirtyCopyArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Marks a file as dirty-moved from one path to another in the staged state, blocking until the
 * operation finishes.
 *
 * The file system is never touched: only the recorded node moves, recursively for a directory, and
 * both the old and the new parent directories are marked dirty.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDirtyMove(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDirtyMoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDirtyMove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDirtyMoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDirtyMoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports the stored representation of a file's content, blocking until the operation finishes.
 *
 * The content is named by an address in preference to a path: the path is only consulted when no
 * address was given.
 *
 * Lore emits LORE_EVENT_FILE_DUMP
 * Read it from the callback with FLoreEventView::AsFileDump().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileDump(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDumpArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileDump, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileDumpAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileDumpArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Computes the hash and size of local files, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_FILE_HASH once per file named.
 * Read them from the callback with FLoreEventView::AsFileHash().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileHash(
	const FLoreGlobalArgs& Globals,
	const FLoreFileHashArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileHash, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileHashAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileHashArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the revision history of a file, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_FILE_HISTORY once per revision that modified the file.
 * Read them from the callback with FLoreEventView::AsFileHistory().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileHistory(
	const FLoreGlobalArgs& Globals,
	const FLoreFileHistoryArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileHistory, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileHistoryAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileHistoryArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the recorded details of files in the repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_FILE_INFO once per file named.
 * Read them from the callback with FLoreEventView::AsFileInfo().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreFileInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes all metadata from a file, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA_CLEAR_FILE
 * Read it from the callback with FLoreEventView::AsMetadataClearFile().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileMetadataClear(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataClearArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileMetadataClear, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileMetadataClearAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataClearArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads one metadata key of a file, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA
 * Read it from the callback with FLoreEventView::AsMetadata().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileMetadataGet(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileMetadataGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileMetadataGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the metadata key-value pairs of a file, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA once per pair.
 * Read them from the callback with FLoreEventView::AsMetadata().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileMetadataList(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileMetadataList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileMetadataListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Sets a metadata key-value pair on a file, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileMetadataSet(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataSetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileMetadataSet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileMetadataSetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileMetadataSetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Permanently removes a file and all of its history from the repository, blocking until the
 * operation finishes.
 *
 * The content is named by an address in preference to a path: the path is only consulted when no
 * address was given.
 *
 * Lore emits LORE_EVENT_FILE_OBLITERATE once per file removed.
 * Read them from the callback with FLoreEventView::AsFileObliterate().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileObliterate(
	const FLoreGlobalArgs& Globals,
	const FLoreFileObliterateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileObliterate, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileObliterateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileObliterateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resets files to the state recorded in the current or target revision, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_RESET_BEGIN | LORE_EVENT_FILE_RESET_PROGRESS |
 * LORE_EVENT_FILE_RESET_END | LORE_EVENT_FILE_RESET_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_FILE | LORE_EVENT_FILTER_EXCLUDE]
 * Read them from the callback with FLoreEventView::[AsFileResetBegin() | AsFileResetProgress() |
 * AsFileResetEnd() | AsFileResetFile() | AsRevisionSyncProgress() | AsRevisionSyncFile() |
 * AsFilterExclude()].
 * The sync events arrive only for the files whose content had to be materialized again.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileReset(
	const FLoreGlobalArgs& Globals,
	const FLoreFileResetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileReset, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileResetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileResetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resets files to their state at the last merged revision, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_RESET_BEGIN | LORE_EVENT_FILE_RESET_PROGRESS |
 * LORE_EVENT_FILE_RESET_END | LORE_EVENT_FILE_RESET_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_FILE]
 * Read them from the callback with FLoreEventView::[AsFileResetBegin() | AsFileResetProgress() |
 * AsFileResetEnd() | AsFileResetFile() | AsRevisionSyncProgress() | AsRevisionSyncFile()].
 * The sync events arrive only for the files whose content had to be materialized again.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileResetToLastMerged(
	const FLoreGlobalArgs& Globals,
	const FLoreFileResetToLastMergedArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileResetToLastMerged, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileResetToLastMergedAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileResetToLastMergedArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stages files for the next commit, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_STAGE_BEGIN | LORE_EVENT_FILE_STAGE_PROGRESS |
 * LORE_EVENT_FILE_STAGE_END | LORE_EVENT_FILE_STAGE_REVISION | LORE_EVENT_FILE_STAGE_FILE |
 * LORE_EVENT_FILTER_EXCLUDE]
 * Read them from the callback with FLoreEventView::[AsFileStageBegin() | AsFileStageProgress() |
 * AsFileStageEnd() | AsFileStageRevision() | AsFileStageFile() | AsFilterExclude()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileStage(
	const FLoreGlobalArgs& Globals,
	const FLoreFileStageArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileStage, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileStageAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileStageArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stages files for a merge commit, recording the resolved merge content, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_STAGE_BEGIN | LORE_EVENT_FILE_STAGE_PROGRESS |
 * LORE_EVENT_FILE_STAGE_REVISION | LORE_EVENT_FILE_STAGE_FILE]
 * Read them from the callback with FLoreEventView::[AsFileStageBegin() | AsFileStageProgress() |
 * AsFileStageRevision() | AsFileStageFile()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileStageMerge(
	const FLoreGlobalArgs& Globals,
	const FLoreFileStageMergeArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileStageMerge, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileStageMergeAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileStageMergeArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stages a file move for the next commit, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_STAGE_BEGIN | LORE_EVENT_FILE_STAGE_END |
 * LORE_EVENT_FILE_STAGE_REVISION | LORE_EVENT_FILE_STAGE_FILE]
 * Read them from the callback with FLoreEventView::[AsFileStageBegin() | AsFileStageEnd() |
 * AsFileStageRevision() | AsFileStageFile()].
 * The file events arrive twice per move, for the deletion of the original path and for the new one.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileStageMove(
	const FLoreGlobalArgs& Globals,
	const FLoreFileStageMoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileStageMove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileStageMoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileStageMoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes files from the staging area without discarding local changes, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_FILE_UNSTAGE_BEGIN | LORE_EVENT_FILE_UNSTAGE_PROGRESS |
 * LORE_EVENT_FILE_UNSTAGE_END | LORE_EVENT_FILE_UNSTAGE_REVISION | LORE_EVENT_FILE_UNSTAGE_FILE]
 * Read them from the callback with FLoreEventView::[AsFileUnstageBegin() |
 * AsFileUnstageProgress() | AsFileUnstageEnd() | AsFileUnstageRevision() | AsFileUnstageFile()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileUnstage(
	const FLoreGlobalArgs& Globals,
	const FLoreFileUnstageArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileUnstage, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileUnstageAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileUnstageArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Writes the content of a repository file out to a file system path, blocking until the operation
 * finishes.
 *
 * The content is named by an address in preference to a path: the path and its revision are only
 * consulted when no address was given.
 *
 * Lore emits LORE_EVENT_FILE_WRITE
 * Read it from the callback with FLoreEventView::AsFileWrite().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreFileWrite(
	const FLoreGlobalArgs& Globals,
	const FLoreFileWriteArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreFileWrite, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreFileWriteAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreFileWriteArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Adds a layer from a source repository at a path in this one, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_LAYER_ADD
 * Read it from the callback with FLoreEventView::AsLayerAdd().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLayerAdd(
	const FLoreGlobalArgs& Globals,
	const FLoreLayerAddArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLayerAdd, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLayerAddAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLayerAddArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists every layer configured in the repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_LAYER_ENTRY
 * Read it from the callback with FLoreEventView::AsLayerEntry().
 * The entry event arrives once per layer.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLayerList(
	const FLoreGlobalArgs& Globals,
	const FLoreLayerListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLayerList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLayerListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLayerListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes a layer from the repository configuration, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_LAYER_REMOVE | LORE_EVENT_LAYER_STAGED_ENTRY]
 * Read them from the callback with FLoreEventView::[AsLayerRemove() | AsLayerStagedEntry()].
 * The staged entry event arrives once per layer holding staged changes.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLayerRemove(
	const FLoreGlobalArgs& Globals,
	const FLoreLayerRemoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLayerRemove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLayerRemoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLayerRemoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Adds a link to another repository at a path in this one, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_CLONE_BEGIN | LORE_EVENT_REPOSITORY_CLONE_END |
 * LORE_EVENT_LINK_BRANCH_CREATE | LORE_EVENT_LINK_CHANGE]
 * Read them from the callback with FLoreEventView::[AsRepositoryCloneBegin() |
 * AsRepositoryCloneEnd() | AsLinkBranchCreate() | AsLinkChange()].
 * The clone events arrive only when the linked repository is not already present locally, and the
 * branch-create event only when branching is enabled.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLinkAdd(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkAddArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLinkAdd, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLinkAddAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkAddArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports detailed information about a single repository link, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_LINK_INFO
 * Read it from the callback with FLoreEventView::AsLinkInfo().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLinkInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLinkInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLinkInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists every repository link configured in the repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_LINK_ENTRY
 * Read it from the callback with FLoreEventView::AsLinkEntry().
 * The entry event arrives once per link.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLinkList(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLinkList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLinkListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the links whose linked repositories hold staged changes, nested links included, blocking
 * until the operation finishes.
 *
 * Lore emits LORE_EVENT_LINK_STAGED_ENTRY
 * Read it from the callback with FLoreEventView::AsLinkStagedEntry().
 * The entry event arrives once per link with staged changes.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLinkListStaged(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkListStagedArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLinkListStaged, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLinkListStagedAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkListStagedArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes a link to another repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_LINK_CHANGE
 * Read it from the callback with FLoreEventView::AsLinkChange().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLinkRemove(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkRemoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLinkRemove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLinkRemoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkRemoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Updates the pin of an existing repository link, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_LINK_CHANGE
 * Read it from the callback with FLoreEventView::AsLinkChange().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLinkUpdate(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkUpdateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLinkUpdate, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLinkUpdateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLinkUpdateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Acquires locks on files on a branch, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_LOCK_FILE_ACQUIRE_BEGIN | LORE_EVENT_LOCK_FILE_ACQUIRE]
 * Read them from the callback with FLoreEventView::[AsLockFileAcquireBegin() |
 * AsLockFileAcquire()].
 * The paths arrive relative to the repository root.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLockFileAcquire(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileAcquireArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLockFileAcquire, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLockFileAcquireAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileAcquireArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Queries the locks on a branch, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_LOCK_FILE_QUERY_BEGIN | LORE_EVENT_LOCK_FILE_QUERY]
 * Read them from the callback with FLoreEventView::[AsLockFileQueryBegin() | AsLockFileQuery()].
 * The paths arrive relative to the repository root.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLockFileQuery(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileQueryArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLockFileQuery, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLockFileQueryAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileQueryArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Releases locks on files on a branch, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_LOCK_FILE_RELEASE_BEGIN | LORE_EVENT_LOCK_FILE_RELEASE]
 * Read them from the callback with FLoreEventView::[AsLockFileReleaseBegin() |
 * AsLockFileRelease()].
 * The paths arrive relative to the repository root.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLockFileRelease(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileReleaseArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLockFileRelease, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLockFileReleaseAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileReleaseArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports the lock status of files on a branch, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_LOCK_FILE_STATUS_BEGIN | LORE_EVENT_LOCK_FILE_STATUS]
 * Read them from the callback with FLoreEventView::[AsLockFileStatusBegin() | AsLockFileStatus()].
 * The paths arrive relative to the repository root.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreLockFileStatus(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileStatusArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreLockFileStatus, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreLockFileStatusAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreLockFileStatusArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Subscribes to repository notifications, blocking until the subscription ends.
 *
 * Lore emits one of [LORE_EVENT_NOTIFICATION_SUBSCRIBED | LORE_EVENT_NOTIFICATION_BRANCH_CREATED |
 * LORE_EVENT_NOTIFICATION_BRANCH_DELETED | LORE_EVENT_NOTIFICATION_BRANCH_PUSHED |
 * LORE_EVENT_NOTIFICATION_RESOURCE_LOCKED | LORE_EVENT_NOTIFICATION_RESOURCE_UNLOCKED]
 * Read them from the callback with FLoreEventView::[AsNotificationSubscribed() |
 * AsNotificationBranchCreated() | AsNotificationBranchDeleted() | AsNotificationBranchPushed() |
 * AsNotificationResourceLocked() | AsNotificationResourceUnlocked()].
 * The subscribed event arrives once, the rest keep arriving for as long as the subscription lives.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns. This blocks for as long as the subscription lives.
 */
LORECORE_API FLoreResult LoreNotificationSubscribe(
	const FLoreGlobalArgs& Globals,
	const FLoreNotificationSubscribeArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreNotificationSubscribe, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives, which
 * is no sooner than the subscription ends.
 */
LORECORE_API TFuture<FLoreResult> LoreNotificationSubscribeAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreNotificationSubscribeArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Unsubscribes from repository notifications, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_NOTIFICATION_UNSUBSCRIBED
 * Read it from the callback with FLoreEventView::AsNotificationUnsubscribed().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreNotificationUnsubscribe(
	const FLoreGlobalArgs& Globals,
	const FLoreNotificationUnsubscribeArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreNotificationUnsubscribe, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreNotificationUnsubscribeAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreNotificationUnsubscribeArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Clones a repository to a local path, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_CLONE_BEGIN | LORE_EVENT_REPOSITORY_CLONE_PROGRESS |
 * LORE_EVENT_REPOSITORY_CLONE_END | LORE_EVENT_REVISION_SYNC_TARGET | LORE_EVENT_REVISION_SYNC_FILE |
 * LORE_EVENT_REVISION_SYNC_PROGRESS | LORE_EVENT_REVISION_SYNC_REVISION | LORE_EVENT_FILTER_EXCLUDE |
 * LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsRepositoryCloneBegin() |
 * AsRepositoryCloneProgress() | AsRepositoryCloneEnd() | AsRevisionSyncTarget() |
 * AsRevisionSyncFile() | AsRevisionSyncProgress() | AsRevisionSyncRevision() | AsFilterExclude() |
 * AsFragmentWrite()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryClone(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryCloneArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryClone, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryCloneAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryCloneArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads a configuration value of the current repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_CONFIG_GET
 * Read it from the callback with FLoreEventView::AsRepositoryConfigGet().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryConfigGet(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryConfigGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryConfigGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryConfigGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryConfigGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Creates a repository on the remote server, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_CREATE
 * Read it from the callback with FLoreEventView::AsRepositoryCreate().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryCreate(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryCreateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryCreate, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryCreateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryCreateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Deletes a repository on the remote server, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryDelete(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryDeleteArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryDelete, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryDeleteAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryDeleteArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Dumps the internal state tree of the repository, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_DUMP_BEGIN | LORE_EVENT_REPOSITORY_DUMP_END |
 * LORE_EVENT_REPOSITORY_STATE_DUMP | LORE_EVENT_REPOSITORY_STATE_DUMP_NODE]
 * Read them from the callback with FLoreEventView::[AsRepositoryDumpBegin() |
 * AsRepositoryDumpEnd() | AsRepositoryStateDump() | AsRepositoryStateDumpNode()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryDump(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryDumpArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryDump, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryDumpAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryDumpArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Waits on the repository's outstanding asynchronous tasks, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryFlush(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryFlushArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryFlush, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryFlushAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryFlushArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Runs garbage collection on the local repository store, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryGc(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryGcArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryGc, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryGcAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryGcArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves metadata about a remote repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_DATA
 * Read it from the callback with FLoreEventView::AsRepositoryData().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Deletes the current repository instance, blocking until the operation finishes.
 *
 * Unmounts it if it is an SWFS instance, deregisters it and deletes its directories. With dry run
 * set in the globals, only reports what would be deleted.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_INSTANCE_DELETE_BEGIN | LORE_EVENT_REPOSITORY_INSTANCE_DELETE_PROGRESS |
 * LORE_EVENT_REPOSITORY_INSTANCE_DELETE_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsInstanceDeleteBegin() |
 * AsInstanceDeleteProgress() | AsInstanceDeleteComplete()].
 * The progress event arrives once per phase.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryInstanceDelete(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstanceDeleteArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryInstanceDelete, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryInstanceDeleteAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstanceDeleteArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the tracked instances of the repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_INSTANCE
 * Read them from the callback with FLoreEventView::AsRepositoryInstance().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryInstanceList(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstanceListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryInstanceList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryInstanceListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstanceListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Moves the current repository instance to a new path, blocking until the operation finishes.
 *
 * With dry run set in the globals, only checks that the move can be made.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_INSTANCE_MOVE_BEGIN | LORE_EVENT_REPOSITORY_INSTANCE_MOVE_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsInstanceMoveBegin() |
 * AsInstanceMoveComplete()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryInstanceMove(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstanceMoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryInstanceMove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryInstanceMoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstanceMoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Prunes the stale instances of the repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_INSTANCE
 * Read them from the callback with FLoreEventView::AsRepositoryInstance().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryInstancePrune(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstancePruneArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryInstancePrune, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryInstancePruneAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryInstancePruneArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the repositories available at a remote URL, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_LIST_ENTRY
 * Read them from the callback with FLoreEventView::AsRepositoryListEntry().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryList(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes metadata keys from the current repository, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryMetadataClear(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryMetadataClearArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryMetadataClear, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryMetadataClearAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryMetadataClearArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the metadata of the current repository, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA
 * Read them from the callback with FLoreEventView::AsMetadata().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryMetadataGet(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryMetadataGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryMetadataGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryMetadataGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryMetadataGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Sets metadata key-value pairs on the current repository, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryMetadataSet(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryMetadataSetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryMetadataSet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryMetadataSetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryMetadataSetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Releases the cached store references for the repository path, blocking until the operation
 * finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryRelease(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryReleaseArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryRelease, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryReleaseAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryReleaseArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports the working directory status, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_STATUS_REVISION | LORE_EVENT_REPOSITORY_STATUS_FILE |
 * LORE_EVENT_REPOSITORY_STATUS_COUNT | LORE_EVENT_REPOSITORY_STATUS_SUMMARY |
 * LORE_EVENT_PATH_IGNORE]
 * Read them from the callback with FLoreEventView::[AsRepositoryStatusRevision() |
 * AsRepositoryStatusFile() | AsRepositoryStatusCount() | AsRepositoryStatusSummary() |
 * AsPathIgnore()].
 * The paths arrive relative to the repository root.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryStatus(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryStatusArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryStatus, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryStatusAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryStatusArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Queries the local immutable store by fragment address, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REPOSITORY_STORE_IMMUTABLE_QUERY
 * Read them from the callback with FLoreEventView::AsRepositoryStoreImmutableQuery().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryStoreImmutableQuery(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryStoreImmutableQueryArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryStoreImmutableQuery, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryStoreImmutableQueryAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryStoreImmutableQueryArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Updates the recorded path of the current repository instance, blocking until the operation
 * finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryUpdatePath(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryUpdatePathArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryUpdatePath, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryUpdatePathAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryUpdatePathArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Verifies the integrity of the local repository state, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REPOSITORY_VERIFY_STATE_BEGIN |
 * LORE_EVENT_REPOSITORY_VERIFY_STATE_END | LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT |
 * LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT_MATCH | LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT_REMOTE]
 * Read them from the callback with FLoreEventView::[AsRepositoryVerifyStateBegin() |
 * AsRepositoryVerifyStateEnd() | AsRepositoryVerifyFragment() | AsRepositoryVerifyFragmentMatch() |
 * AsRepositoryVerifyFragmentRemote()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRepositoryVerifyState(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryVerifyStateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRepositoryVerifyState, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRepositoryVerifyStateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRepositoryVerifyStateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Amends the most recent revision with updated metadata, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA]
 * Read them from the callback with FLoreEventView::[AsRevisionCommitRevision() | AsMetadata()].
 * The metadata event arrives once per metadata entry of the amended revision.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionAmend(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionAmendArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionAmend, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionAmendAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionAmendArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Takes one step of a bisect between two revisions, synchronizing the working directory to the
 * revision halfway between them, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_BISECT | LORE_EVENT_BRANCH_MULTIPLE_INSTANCE |
 * LORE_EVENT_REVISION_SYNC_TARGET | LORE_EVENT_REVISION_SYNC_FILE |
 * LORE_EVENT_REVISION_SYNC_PROGRESS | LORE_EVENT_REVISION_SYNC_REVISION |
 * LORE_EVENT_REVISION_RESOLVE | LORE_EVENT_FILTER_EXCLUDE]
 * Read them from the callback with FLoreEventView::[AsRevisionBisect() |
 * AsBranchMultipleInstance() | AsRevisionSyncTarget() | AsRevisionSyncFile() |
 * AsRevisionSyncProgress() | AsRevisionSyncRevision() | AsRevisionResolve() | AsFilterExclude()].
 * The bisect event arrives once the working directory is synchronized, and the multiple-instance
 * warning only when the selected revision is on a branch other local instances have checked out.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionBisect(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionBisectArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionBisect, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionBisectAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionBisectArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Cherry-picks a revision onto the current branch by applying its changes to the working tree,
 * blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_CHERRY_PICK_START_BEGIN | LORE_EVENT_CHERRY_PICK_START_END |
 * LORE_EVENT_CHERRY_PICK_CONFLICT_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_FILE | LORE_EVENT_FILE_STAGE_FILE | LORE_EVENT_REVISION_COMMIT_BEGIN |
 * LORE_EVENT_REVISION_COMMIT_PROGRESS | LORE_EVENT_REVISION_COMMIT_END |
 * LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA | LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsCherryPickStartBegin() |
 * AsCherryPickStartEnd() | AsCherryPickConflictFile() | AsRevisionSyncProgress() |
 * AsRevisionSyncFile() | AsFileStageFile() | AsRevisionCommitBegin() | AsRevisionCommitProgress() |
 * AsRevisionCommitEnd() | AsRevisionCommitRevision() | AsMetadata() | AsFragmentWrite()].
 * The conflict and file events arrive once per affected file, and the commit events only when the
 * cherry-pick is auto-committed.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionCherryPick(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionCherryPickArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionCherryPick, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionCherryPickAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionCherryPickArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Commits the staged files as a new revision, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_COMMIT_BEGIN | LORE_EVENT_REVISION_COMMIT_PROGRESS |
 * LORE_EVENT_REVISION_COMMIT_END | LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA |
 * LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsRevisionCommitBegin() |
 * AsRevisionCommitProgress() | AsRevisionCommitEnd() | AsRevisionCommitRevision() | AsMetadata() |
 * AsFragmentWrite()].
 * The metadata event arrives once per metadata entry, and the fragment event once per fragment
 * written or deduplicated.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionCommit(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionCommitArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionCommit, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionCommitAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionCommitArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports the files that differ between two revisions, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_DIFF_FILE | LORE_EVENT_REVISION_RESOLVE]
 * Read them from the callback with FLoreEventView::[AsRevisionDiffFile() | AsRevisionResolve()].
 * The file event arrives once per differing file, and the resolve event only when a partial or
 * numbered revision reference had to be resolved.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionDiff(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionDiffArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionDiff, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionDiffAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionDiffArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Finds a revision by metadata or revision number, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REVISION_FIND
 * Read it from the callback with FLoreEventView::AsRevisionFind().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionFind(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionFindArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionFind, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionFindAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionFindArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the commit history of the current branch, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_HISTORY | LORE_EVENT_REVISION_HISTORY_ENTRY]
 * Read them from the callback with FLoreEventView::[AsRevisionHistory() |
 * AsRevisionHistoryEntry()].
 * The entry event arrives once per revision in the history.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionHistory(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionHistoryArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionHistory, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionHistoryAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionHistoryArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the metadata and delta information of a revision, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_INFO | LORE_EVENT_REVISION_INFO_DELTA |
 * LORE_EVENT_METADATA]
 * Read them from the callback with FLoreEventView::[AsRevisionInfo() | AsRevisionInfoDelta() |
 * AsMetadata()].
 * The delta and metadata events arrive only when the call asked for them, the metadata one once per
 * key.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Clears every metadata entry of the current revision, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA_CLEAR_REVISION
 * Read it from the callback with FLoreEventView::AsMetadataClearRevision().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionMetadataClear(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataClearArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionMetadataClear, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionMetadataClearAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataClearArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads one metadata key of the current revision, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_METADATA
 * Read it from the callback with FLoreEventView::AsMetadata().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionMetadataGet(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionMetadataGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionMetadataGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the metadata key/value pairs of the current revision, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_METADATA once per metadata entry of the revision.
 * Read them from the callback with FLoreEventView::AsMetadata().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionMetadataList(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionMetadataList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionMetadataListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Sets a metadata key/value pair on the current revision, blocking until the operation finishes.
 *
 * Lore emits no events of its own for this operation, so the outcome is the returned result.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionMetadataSet(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataSetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionMetadataSet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionMetadataSetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionMetadataSetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Restores the working directory to a previously committed revision, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_RESTORE_FILE_BEGIN | LORE_EVENT_REVISION_RESTORE_FILE |
 * LORE_EVENT_REVISION_RESTORE_FILE_END | LORE_EVENT_REVISION_RESTORE_FRAGMENT_BEGIN |
 * LORE_EVENT_REVISION_RESTORE_FRAGMENT_PROGRESS | LORE_EVENT_REVISION_RESTORE_FRAGMENT_END |
 * LORE_EVENT_REVISION_RESTORE_REVISION | LORE_EVENT_REVISION_RESTORE_SYNC_BEGIN |
 * LORE_EVENT_REVISION_RESTORE_SYNC_END | LORE_EVENT_REVISION_COMMIT_BEGIN |
 * LORE_EVENT_REVISION_COMMIT_PROGRESS | LORE_EVENT_REVISION_COMMIT_END |
 * LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_REVISION_SYNC_PROGRESS | LORE_EVENT_METADATA |
 * LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsRevisionRestoreFileBegin() |
 * AsRevisionRestoreFile() | AsRevisionRestoreFileEnd() | AsRevisionRestoreFragmentBegin() |
 * AsRevisionRestoreFragmentProgress() | AsRevisionRestoreFragmentEnd() |
 * AsRevisionRestoreRevision() | AsRevisionRestoreSyncBegin() | AsRevisionRestoreSyncEnd() |
 * AsRevisionCommitBegin() | AsRevisionCommitProgress() | AsRevisionCommitEnd() |
 * AsRevisionCommitRevision() | AsRevisionSyncProgress() | AsMetadata() | AsFragmentWrite()].
 * The file and fragment events arrive once per restored file, and the commit events only when the
 * restored revision is auto-committed.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRestore(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRestoreArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRestore, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRestoreAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRestoreArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reverts a revision by applying its inverse changes to the working tree, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_START_BEGIN | LORE_EVENT_REVERT_START_END |
 * LORE_EVENT_REVERT_CONFLICT_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_FILE | LORE_EVENT_FILE_STAGE_FILE | LORE_EVENT_REVISION_COMMIT_BEGIN |
 * LORE_EVENT_REVISION_COMMIT_PROGRESS | LORE_EVENT_REVISION_COMMIT_END |
 * LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA | LORE_EVENT_FRAGMENT_WRITE]
 * Read them from the callback with FLoreEventView::[AsRevertStartBegin() | AsRevertStartEnd() |
 * AsRevertConflictFile() | AsRevisionSyncProgress() | AsRevisionSyncFile() | AsFileStageFile() |
 * AsRevisionCommitBegin() | AsRevisionCommitProgress() | AsRevisionCommitEnd() |
 * AsRevisionCommitRevision() | AsMetadata() | AsFragmentWrite()].
 * The conflict and file events arrive once per affected file, and the commit events only when the
 * revert is auto-committed.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevert(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevert, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Abandons an in-progress revert and puts the previous state back, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_ABORT_BEGIN | LORE_EVENT_REVERT_ABORT_END |
 * LORE_EVENT_REVISION_SYNC_PROGRESS]
 * Read them from the callback with FLoreEventView::[AsRevertAbortBegin() | AsRevertAbortEnd() |
 * AsRevisionSyncProgress()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevertAbort(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertAbortArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevertAbort, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertAbortAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertAbortArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves a revert conflict by marking the conflicting files as resolved, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_RESOLVE_FILE | LORE_EVENT_REVERT_RESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsRevertResolveFile() |
 * AsRevertResolveRevision()].
 * The file event arrives once per file marked as resolved.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevertResolve(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertResolveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevertResolve, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertResolveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertResolveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves a revert conflict by keeping the local version of each conflicting file, blocking until
 * the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_RESOLVE_FILE | LORE_EVENT_REVERT_RESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsRevertResolveFile() |
 * AsRevertResolveRevision()].
 * The file event arrives once per resolved file.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevertResolveMine(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertResolveMineArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevertResolveMine, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertResolveMineAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertResolveMineArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves a revert conflict by keeping the incoming version of each conflicting file, blocking
 * until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_RESOLVE_FILE | LORE_EVENT_REVERT_RESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsRevertResolveFile() |
 * AsRevertResolveRevision()].
 * The file event arrives once per resolved file.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevertResolveTheirs(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertResolveTheirsArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevertResolveTheirs, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertResolveTheirsAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertResolveTheirsArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Restarts a revert, re-materializing the files that conflicted, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_CONFLICT_FILE | LORE_EVENT_REVISION_SYNC_PROGRESS |
 * LORE_EVENT_REVISION_SYNC_FILE]
 * Read them from the callback with FLoreEventView::[AsRevertConflictFile() |
 * AsRevisionSyncProgress() | AsRevisionSyncFile()].
 * The conflict and file events arrive once per file.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevertRestart(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertRestartArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevertRestart, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertRestartAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertRestartArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Marks the conflicting files of a revert as unresolved, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVERT_UNRESOLVE_FILE | LORE_EVENT_REVERT_UNRESOLVE_REVISION]
 * Read them from the callback with FLoreEventView::[AsRevertUnresolveFile() |
 * AsRevertUnresolveRevision()].
 * The file event arrives once per file marked as unresolved.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionRevertUnresolve(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertUnresolveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionRevertUnresolve, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionRevertUnresolveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionRevertUnresolveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Synchronizes the working directory to a target revision, merging divergent branches when asked
 * to, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_SYNC_TARGET | LORE_EVENT_REVISION_SYNC_FILE |
 * LORE_EVENT_REVISION_SYNC_PROGRESS | LORE_EVENT_REVISION_SYNC_REVISION |
 * LORE_EVENT_REVISION_RESOLVE | LORE_EVENT_FILTER_EXCLUDE | LORE_EVENT_BRANCH_MULTIPLE_INSTANCE |
 * LORE_EVENT_BRANCH_MERGE_START_BEGIN | LORE_EVENT_BRANCH_MERGE_START_END |
 * LORE_EVENT_BRANCH_MERGE_CONFLICT_FILE | LORE_EVENT_BRANCH_MERGE_LINK_SKIPPED |
 * LORE_EVENT_REVISION_COMMIT_BEGIN | LORE_EVENT_REVISION_COMMIT_PROGRESS |
 * LORE_EVENT_REVISION_COMMIT_END | LORE_EVENT_REVISION_COMMIT_REVISION | LORE_EVENT_METADATA |
 * LORE_EVENT_FRAGMENT_WRITE | LORE_EVENT_FILE_STAGE_FILE]
 * Read them from the callback with FLoreEventView::[AsRevisionSyncTarget() |
 * AsRevisionSyncFile() | AsRevisionSyncProgress() | AsRevisionSyncRevision() |
 * AsRevisionResolve() | AsFilterExclude() | AsBranchMultipleInstance() |
 * AsBranchMergeStartBegin() | AsBranchMergeStartEnd() | AsBranchMergeConflictFile() |
 * AsBranchMergeLinkSkipped() | AsRevisionCommitBegin() | AsRevisionCommitProgress() |
 * AsRevisionCommitEnd() | AsRevisionCommitRevision() | AsMetadata() | AsFragmentWrite() |
 * AsFileStageFile()].
 * The file events arrive once per synchronized file, the multiple-instance warning only when the
 * sync moves onto a branch other local instances have checked out, and the merge and commit events
 * only when the branches had diverged.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionSync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionSyncArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionSync, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionSyncAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionSyncArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Adds a batch of nodes to a loaded revision tree, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_ADD_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeAddComplete() |
 * AsRevisionTreeBatchComplete()].
 * The add event arrives once per batch entry, the batch event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeAdd(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeAddArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeAdd, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeAddAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeAddArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Releases a loaded revision tree handle, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REVISION_TREE_CLOSE_COMPLETE
 * Read it from the callback with FLoreEventView::AsRevisionTreeCloseComplete().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeClose(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeCloseArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeClose, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeCloseAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeCloseArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Freezes a loaded revision tree into a new revision and advances its branch tip, blocking until
 * the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_COMMIT_COMPLETE |
 * LORE_EVENT_REVISION_COMMIT_REVISION]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeCommitComplete() |
 * AsRevisionCommitRevision()].
 * The commit event arrives exactly once, the revision event only on success.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeCommit(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeCommitArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeCommit, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeCommitAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeCommitArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes a batch of subtrees from a loaded revision tree, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_DELETE_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeDeleteComplete() |
 * AsRevisionTreeBatchComplete()].
 * The delete event arrives once per batch entry, the batch event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeDelete(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeDeleteArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeDelete, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeDeleteAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeDeleteArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the record-level metadata of a loaded revision tree, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_REVISION_TREE_INFO
 * Read it from the callback with FLoreEventView::AsRevisionTreeInfo().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the children of a directory node of a loaded revision tree, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_LIST_CHILDREN_BEGIN |
 * LORE_EVENT_REVISION_TREE_CHILD]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeListChildrenBegin() |
 * AsRevisionTreeChild()].
 * The child event arrives once per child, and not at all for an empty directory.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeListChildren(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeListChildrenArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeListChildren, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeListChildrenAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeListChildrenArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Opens a memory-based revision tree handle on a revision, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REVISION_TREE_LOADED
 * Read it from the callback with FLoreEventView::AsRevisionTreeLoaded().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeLoad(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeLoadArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeLoad, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeLoadAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeLoadArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Removes a batch of keys from a loaded revision tree's pending metadata, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_METADATA_CLEAR_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeMetadataClearComplete() |
 * AsRevisionTreeBatchComplete()].
 * The clear event arrives once per batch entry, the batch event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeMetadataClear(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMetadataClearArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeMetadataClear, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeMetadataClearAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMetadataClearArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads a batch of metadata values from a loaded revision tree, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_METADATA_GET_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeMetadataGetComplete() |
 * AsRevisionTreeBatchComplete()].
 * The get event arrives once per key that resolved and not at all for an absent key, the batch
 * event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeMetadataGet(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMetadataGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeMetadataGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeMetadataGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMetadataGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Records a batch of metadata pairs on a loaded revision tree, blocking until the operation
 * finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_METADATA_SET_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeMetadataSetComplete() |
 * AsRevisionTreeBatchComplete()].
 * The set event arrives once per batch entry, the batch event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeMetadataSet(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMetadataSetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeMetadataSet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeMetadataSetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMetadataSetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Rewrites a batch of file nodes of a loaded revision tree, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_MODIFY_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeModifyComplete() |
 * AsRevisionTreeBatchComplete()].
 * The modify event arrives once per batch entry, the batch event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeModify(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeModifyArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeModify, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeModifyAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeModifyArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Moves a batch of nodes to new parents or names in a loaded revision tree, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_REVISION_TREE_MOVE_COMPLETE |
 * LORE_EVENT_REVISION_TREE_BATCH_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsRevisionTreeMoveComplete() |
 * AsRevisionTreeBatchComplete()].
 * The move event arrives once per batch entry, the batch event exactly once.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeMove(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMoveArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeMove, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeMoveAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeMoveArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Retrieves the record of a single node of a loaded revision tree, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_REVISION_TREE_NODE_INFO
 * Read it from the callback with FLoreEventView::AsRevisionTreeNodeInfo().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeNodeInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeNodeInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeNodeInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeNodeInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeNodeInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reconstructs the path of a node of a loaded revision tree, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_REVISION_TREE_NODE_PATH
 * Read it from the callback with FLoreEventView::AsRevisionTreeNodePath().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeNodePath(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeNodePathArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeNodePath, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeNodePathAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeNodePathArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves a path against a loaded revision tree to a node id, blocking until the operation
 * finishes.
 *
 * Lore emits LORE_EVENT_REVISION_TREE_RESOLVE_PATH_COMPLETE
 * Read it from the callback with FLoreEventView::AsRevisionTreeResolvePathComplete().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreRevisionTreeResolvePath(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeResolvePathArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreRevisionTreeResolvePath, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreRevisionTreeResolvePathAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreRevisionTreeResolvePathArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Names the executable the Lore background service runs from for this machine, blocking until the
 * operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreServiceSetExecutable(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceSetExecutableArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreServiceSetExecutable, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreServiceSetExecutableAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceSetExecutableArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Sets whether commands are carried out by the Lore background service, blocking until the
 * operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreServiceSetUseAutomatically(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceSetUseAutomaticallyArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreServiceSetUseAutomatically, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreServiceSetUseAutomaticallyAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceSetUseAutomaticallyArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Starts the Lore background service, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreServiceStart(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceStartArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreServiceStart, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreServiceStartAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceStartArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports whether the Lore background service is running, and its metadata, blocking until the
 * operation finishes.
 *
 * Lore emits one of [LORE_EVENT_SERVICE_STATUS | LORE_EVENT_SERVICE_MESSAGE]
 * Read them from the callback with FLoreEventView::[AsServiceStatus() | AsServiceMessage()].
 * A service that is not listening is reported as not running rather than as a failure. The
 * message event arrives once per log message the service buffered while no command was running.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreServiceStatus(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceStatusArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreServiceStatus, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreServiceStatusAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceStatusArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stops the Lore background service, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreServiceStop(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceStopArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreServiceStop, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreServiceStopAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreServiceStopArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Creates a shared store backed by a remote URL, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_SHARED_STORE_CREATE
 * Read it from the callback with FLoreEventView::AsSharedStoreCreate().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreSharedStoreCreate(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreCreateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreSharedStoreCreate, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreSharedStoreCreateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreCreateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reports the configured shared stores, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_SHARED_STORE_INFO
 * Read it from the callback with FLoreEventView::AsSharedStoreInfo().
 * The event's remote-URL, path and existence arrays are parallel, one entry per store.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreSharedStoreInfo(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreInfoArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreSharedStoreInfo, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreSharedStoreInfoAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreInfoArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists every registered shared store, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_SHARED_STORE_LIST
 * Read it from the callback with FLoreEventView::AsSharedStoreList().
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreSharedStoreList(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreSharedStoreList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreSharedStoreListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Sets whether the shared store is used automatically, blocking until the operation finishes.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreSharedStoreSetUseAutomatically(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreSetUseAutomaticallyArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreSharedStoreSetUseAutomatically, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreSharedStoreSetUseAutomaticallyAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreSharedStoreSetUseAutomaticallyArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Releases a content-addressed storage handle, blocking until the operation finishes.
 *
 * A later call against the same handle is rejected, and the flush the close spawns is not waited
 * on, so a completed close does not mean the pending writes have landed.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageClose(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageCloseArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageClose, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageCloseAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageCloseArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Copies content from one partition to another within the same store, blocking until the operation
 * finishes.
 *
 * The content hash is preserved, and a copy naming the same partition on both sides is rejected.
 *
 * Lore emits LORE_EVENT_STORAGE_COPY_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageCopyItemComplete().
 * The event arrives once per input item.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageCopy(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageCopyArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageCopy, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageCopyAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageCopyArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Flushes the pending writes of a storage handle through its stores, blocking until the operation
 * finishes.
 *
 * A disk-backed store is fsynced; an in-memory one has nothing to flush and still completes
 * successfully.
 *
 * Lore emits none of its own, only the standard [LORE_EVENT_LOG | LORE_EVENT_ERROR |
 * LORE_EVENT_COMPLETE | LORE_EVENT_END]
 * Read them from the callback with FLoreEventView::[AsLog() | AsError() | AsComplete() | AsEnd()].
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageFlush(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageFlushArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageFlush, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageFlushAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageFlushArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads one or more content-addressed buffers, blocking until the operation finishes.
 *
 * Lore emits one of [LORE_EVENT_STORAGE_GET_HEADER | LORE_EVENT_STORAGE_GET_DATA |
 * LORE_EVENT_STORAGE_GET_ITEM_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsStorageGetHeader() | AsStorageGetData() |
 * AsStorageGetItemComplete()].
 * The data event's bytes are valid only for the callback invocation.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageGet(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageGet, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageGetAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Writes one or more content-addressed payloads to filesystem paths, blocking until the operation
 * finishes.
 *
 * A multi-fragment write stages through a temporary file and renames atomically, so the target ends
 * up either holding the finished range or untouched.
 *
 * Lore emits LORE_EVENT_STORAGE_GET_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageGetItemComplete().
 * No header or data event arrives, since the payload goes straight to disk.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageGetFile(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetFileArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageGetFile, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageGetFileAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetFileArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves one or more mutable keys and writes the content they name to filesystem paths, blocking
 * until the operation finishes.
 *
 * The event's address is the resolved one, so a caller learns the key-to-hash mapping. A key with
 * no mapping is a miss, not an address for empty content, and leaves its path untouched.
 *
 * Lore emits LORE_EVENT_STORAGE_GET_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageGetItemComplete().
 * No header or data event arrives, since the payload goes straight to disk.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageGetFileResolved(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetFileResolvedArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageGetFileResolved, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageGetFileResolvedAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetFileResolvedArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Fetches the fragment metadata of one or more addresses without their payload bytes, blocking
 * until the operation finishes.
 *
 * Lore emits LORE_EVENT_STORAGE_GET_METADATA_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageGetMetadataItemComplete().
 * The event arrives once per requested address, whether it resolved or missed.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageGetMetadata(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetMetadataArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageGetMetadata, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageGetMetadataAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetMetadataArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Resolves one or more mutable keys and reads the content they name, blocking until the operation
 * finishes.
 *
 * Only keys published under LORE_KEY_TYPE_RESOLVE resolve this way, and every event carries the
 * resolved address, so a caller learns the key-to-hash mapping.
 *
 * Lore emits one of [LORE_EVENT_STORAGE_GET_HEADER | LORE_EVENT_STORAGE_GET_DATA |
 * LORE_EVENT_STORAGE_GET_FRAGMENT | LORE_EVENT_STORAGE_GET_ITEM_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsStorageGetHeader() | AsStorageGetData() |
 * AsStorageGetFragment() | AsStorageGetItemComplete()].
 * The fragment event replaces the data event for items that ask for fragments. The bytes of either
 * are valid only for the callback invocation.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageGetResolved(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetResolvedArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageGetResolved, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageGetResolvedAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageGetResolvedArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Conditionally swaps one or more mutable key values, blocking until the operation finishes.
 *
 * A key takes the new value only while its current one matches the expected one, and the event
 * reports the value the key held before the swap.
 *
 * Lore emits LORE_EVENT_STORAGE_MUTABLE_COMPARE_AND_SWAP_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageMutableCompareAndSwapItemComplete().
 * The event arrives once per requested key.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageMutableCompareAndSwap(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableCompareAndSwapArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageMutableCompareAndSwap, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageMutableCompareAndSwapAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableCompareAndSwapArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Lists the mutable key-value pairs of a given type for one or more partitions, blocking until the
 * operation finishes.
 *
 * The local mutable store only: a call targeting the remote one is rejected. A zero partition lists
 * every partition the caller can reach.
 *
 * Lore emits one of [LORE_EVENT_STORAGE_MUTABLE_LIST_ENTRY |
 * LORE_EVENT_STORAGE_MUTABLE_LIST_ITEM_COMPLETE]
 * Read them from the callback with FLoreEventView::[AsStorageMutableListEntry() |
 * AsStorageMutableListItemComplete()].
 * The entry event arrives once per key-value pair.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageMutableList(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableListArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageMutableList, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageMutableListAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableListArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads one or more mutable key values, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_STORAGE_MUTABLE_LOAD_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageMutableLoadItemComplete().
 * The event arrives once per requested key, whether it resolved or missed.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageMutableLoad(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableLoadArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageMutableLoad, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageMutableLoadAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableLoadArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Writes one or more mutable key-value pairs, blocking until the operation finishes.
 *
 * Storing the null value removes the key.
 *
 * Lore emits LORE_EVENT_STORAGE_MUTABLE_STORE_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageMutableStoreItemComplete().
 * The event arrives once per requested pair.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageMutableStore(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableStoreArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageMutableStore, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageMutableStoreAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageMutableStoreArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Deletes one or more entries from the store, blocking until the operation finishes.
 *
 * Deleting an entry that is not there succeeds.
 *
 * Lore emits LORE_EVENT_STORAGE_OBLITERATE_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageObliterateItemComplete().
 * The event arrives once per requested entry.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageObliterate(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageObliterateArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageObliterate, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageObliterateAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageObliterateArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Opens a content-addressed storage handle, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_STORAGE_OPENED
 * Read it from the callback with FLoreEventView::AsStorageOpened().
 * The event carries the handle id and arrives only on success.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageOpen(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageOpenArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageOpen, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageOpenAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageOpenArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stores one or more content-addressed buffers, blocking until the operation finishes.
 *
 * Lore emits LORE_EVENT_STORAGE_PUT_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStoragePutItemComplete().
 * The event arrives once per input item, whether it succeeded or failed.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStoragePut(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStoragePut, over the same arguments and events.
 *
 * Lifetime: Lore reads the items' bytes out of Args until the operation completes, rather than
 * copying them up front, so Args has to outlive the future.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStoragePutAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Reads one or more files into the content-addressed store, blocking until the operation finishes.
 *
 * An empty file short-circuits to the zero-hash address without being opened for read.
 *
 * Lore emits LORE_EVENT_STORAGE_PUT_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStoragePutItemComplete().
 * The event arrives once per input item, carrying the computed address.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStoragePutFile(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutFileArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStoragePutFile, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStoragePutFileAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutFileArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stores one or more files and publishes a mutable key naming each, blocking until the operation
 * finishes.
 *
 * LoreStoragePutResolved with the content read from a path instead of a buffer: a zero-length file
 * retracts the key, while a path that cannot be read is rejected rather than taken for a
 * retraction.
 *
 * Lore emits LORE_EVENT_STORAGE_PUT_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStoragePutItemComplete().
 * The event arrives once per input item, carrying the address the key now resolves to.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStoragePutFileResolved(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutFileResolvedArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStoragePutFileResolved, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStoragePutFileResolvedAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutFileResolvedArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Stores one or more buffers and publishes a mutable key naming each, blocking until the operation
 * finishes.
 *
 * The key is published under LORE_KEY_TYPE_RESOLVE, and only once the content is stored, so it
 * never resolves to content that is not there; zero-length data retracts it instead. A remote
 * upload that fails still leaves the local write, so read stored_remote rather than the error code
 * to know whether the key reached other clients.
 *
 * Lore emits LORE_EVENT_STORAGE_PUT_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStoragePutItemComplete().
 * The event arrives once per input item, carrying the address the key now resolves to.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStoragePutResolved(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutResolvedArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStoragePutResolved, over the same arguments and events.
 *
 * Lifetime: Lore reads the items' bytes out of Args until the operation completes, rather than
 * copying them up front, so Args has to outlive the future.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStoragePutResolvedAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStoragePutResolvedArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Pushes locally stored, not-yet-durable content to the remote store, blocking until the operation
 * finishes.
 *
 * A handle with no remote, and a call restricted to the local store, are rejected before any item
 * is dispatched. Content that is already durable succeeds without a remote call.
 *
 * Lore emits LORE_EVENT_STORAGE_UPLOAD_ITEM_COMPLETE
 * Read it from the callback with FLoreEventView::AsStorageUploadItemComplete().
 * The event arrives once per requested item.
 *
 * The callback is invoked on the calling thread, once per event, in arrival order, before this
 * function returns.
 */
LORECORE_API FLoreResult LoreStorageUpload(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageUploadArgs& Args,
	const FLoreEventCallbackConfig& Callback);

/**
 * The non-blocking form of LoreStorageUpload, over the same arguments and events.
 *
 * The callback is invoked on a Lore worker thread, once per event, in arrival order, and may run
 * before this function returns. The future is fulfilled on CompletionThread once END arrives.
 */
LORECORE_API TFuture<FLoreResult> LoreStorageUploadAsync(
	const FLoreGlobalArgs& Globals,
	const FLoreStorageUploadArgs& Args,
	FLoreEventCallbackConfig Callback,
	ELoreCompletionThread CompletionThread = ELoreCompletionThread::WorkerThread);

/**
 * Selects the zstd level payloads are compressed at, 1 through 22, or -1 for the codec default.
 *
 * Must be called before the first payload is written. Returns 0 when applied, 1 when a payload had
 * already fixed the level, and MAX_int32 when Lorelib is unavailable.
 */
LORECORE_API int32 LoreSetCompressionLevel(int32 Level);

/**
 * Selects how payloads written after the call are compressed.
 *
 * Returns 0 when applied, LORE_ERROR_CODE_INVALID_ARGUMENTS for LORE_COMPRESSION_MODE_OODLE or an
 * unknown value, and MAX_int32 when Lorelib is unavailable.
 */
LORECORE_API int32 LoreSetCompressionMode(lore_compression_mode_t Mode);

/**
 * The directory Lore keeps its per-user data in.
 *
 * Takes no globals, arguments or callback, unlike the operation entry points: Lore answers from its own
 * state rather than running an operation. Empty when Lorelib is unavailable.
 */
LORECORE_API FString LoreUserDirectory();
} // namespace LoreCore
