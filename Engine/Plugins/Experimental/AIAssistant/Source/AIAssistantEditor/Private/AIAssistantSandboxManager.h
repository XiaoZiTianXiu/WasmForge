// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include "AIAssistantStagingBackend.h"
#include "ToolsetRegistry/DelegateHandle.h"

namespace UE::FileSandboxCore
{
	class ISandboxInstance;
}

namespace UE::AIAssistant
{

/**
 * Manages the full lifecycle of agent interactions with the Epic Developer Assistant sandbox.
 *
 * Owns sandbox entry, file attribution, pending file list management, file decision
 * handling, and sandbox lifecycle events. FWebApplication holds one instance and
 * delegates all sandbox-specific operations here.
 *
 * Calls the global sandbox API directly. Communicates pending file list updates
 * to the caller via the OnUpdatePendingFileList sink (constructor argument or
 * IAgentStagingBackend::SetOnUpdatePendingFileList).
 * Being non-null is the canonical check for whether sandbox support is enabled.
 *
 * Must be heap-allocated via MakeShared - derives from TSharedFromThis so that
 * FSandboxToolCallScope can safely extend the manager's lifetime across async tool
 * execution without risking a dangling reference.
 */
class FAgentSandboxManager
	: public IAgentStagingBackend
	, public TSharedFromThis<FAgentSandboxManager>
{
public:
	/**
	 * Constructs the sandbox manager and registers sandbox lifecycle delegates.
	 *
	 * @param InOnUpdatePendingFileList  Optional initial update sink; the owner
	 *                                   may replace it after construction via
	 *                                   SetOnUpdatePendingFileList.
	 */
	explicit FAgentSandboxManager(
		FOnUpdatePendingFileList InOnUpdatePendingFileList = nullptr);
	~FAgentSandboxManager() = default;

	// Non-copyable, non-movable - owns unique state.
	FAgentSandboxManager(const FAgentSandboxManager&) = delete;
	FAgentSandboxManager& operator=(const FAgentSandboxManager&) = delete;

	// IAgentStagingBackend: identifies this backend as "Sandbox".
	FName GetBackendName() const override { return TEXT("Sandbox"); }

	// IAgentStagingBackend: replaces the pending-file-list update sink.
	void SetOnUpdatePendingFileList(
		FOnUpdatePendingFileList InOnUpdatePendingFileList) override
	{
		OnUpdatePendingFileList = MoveTemp(InOnUpdatePendingFileList);
	}

	// IAgentStagingBackend: current pending files (the active sandbox's changes).
	TArray<FPendingFileMetadata> GetPendingFiles(const FString& ConversationId) const override
	{
		return BuildPendingFileListOptions(ConversationId).Files;
	}

	// -------------------------------------------------------------------------
	// Sandbox state queries
	// -------------------------------------------------------------------------

	/** Returns whether any sandbox is currently active. */
	bool IsSandboxActive() const;

	/** Returns whether the Epic Developer Assistant sandbox is the currently active sandbox. */
	bool IsAssistantSandboxActive() const;

	// -------------------------------------------------------------------------
	// Tool call coordination
	// -------------------------------------------------------------------------

	/**
	 * RAII handle representing a sandbox scope for a single tool call.
	 *
	 * Created by BeginToolCall on success. Holds the pre-tool file snapshot; call
	 * Complete() after the tool succeeds to attribute file changes. The pending file
	 * list is updated automatically via OnSandboxedFilesChanged.
	 */
	class FSandboxToolCallScope : public IToolCallScope
	{
	public:
		explicit FSandboxToolCallScope(
			TSharedRef<FAgentSandboxManager> InManager,
			FString InConversationId,
			TSet<FString> InPriorSandboxFiles);

		/**
		 * Records sandbox attribution for this tool call. Must be called on the game thread.
		 * The pending file list is updated automatically via OnSandboxedFilesChanged.
		 */
		void Complete() override;

	private:
		TSharedRef<FAgentSandboxManager> Manager;
		FString ConversationId;
		TSet<FString> PriorSandboxFiles;
	};

	/**
	 * Ensures the Epic Developer Assistant sandbox is active before a tool call executes.
	 *
	 * On success, returns a FSandboxToolCallScope that captures the current sandbox file
	 * snapshot. After the tool succeeds, call IToolCallScope::Complete() to attribute
	 * file changes and refresh the pending file list. On failure, returns an error;
	 * propagate it without executing the tool.
	 */
	TValueOrError<TUniquePtr<IToolCallScope>, FString> BeginToolCall(
		const FString& ToolCallName,
		const TOptional<FString>& ToolCallId,
		const FString& ConversationId) override;

	// -------------------------------------------------------------------------
	// File decision handling
	// -------------------------------------------------------------------------

	/**
	 * Handle a pending file accept/reject decision from the user.
	 *
	 * Internally invokes OnUpdatePendingFileList with the appropriate
	 * FUpdatePendingFileListOptions to clear the pending file list UI when the
	 * decision is fully processed. OnUpdatePendingFileList is not called when the
	 * decision cannot be processed (e.g., attribution was missing) so that the UI
	 * remains intact and the user can retry.
	 */
	void OnPendingFileDecision(const FOnPendingFileDecisionOptions& Options) override;

	// -------------------------------------------------------------------------
	// State management
	// -------------------------------------------------------------------------

	/** Reset all conversation and sandbox state. */
	void Reset() override;

private:
	// -------------------------------------------------------------------------
	// Conversation sandbox tracking (private - accessed via FSandboxToolCallScope)
	// -------------------------------------------------------------------------

	/** Record that the agent entered a sandbox for a conversation. */
	void RecordSandboxForConversation(const FString& ConversationId);

	/**
	 * Build pending file list options from the current sandbox file changes for
	 * ConversationId.
	 */
	FUpdatePendingFileListOptions BuildPendingFileListOptions(
		const FString& ConversationId) const;

	/**
	 * Attribute delta sandbox files (those not in PriorSandboxFiles) to ConversationId
	 * and persist to the sandbox's metadata.json.
	 */
	void UpdateFileAttributionMetadata(
		const FString& ConversationId, const TSet<FString>& PriorSandboxFiles);

	// -------------------------------------------------------------------------
	// Sandbox lifecycle event handlers (called by lambdas registered in the constructor)
	// -------------------------------------------------------------------------

	/** Called when a sandbox becomes active. Fires OnUpdatePendingFileList for
	 *  each conversation that was tracking the newly-started sandbox. */
	void HandleSandboxStarted(UE::FileSandboxCore::ISandboxInstance& Instance);

	/** Called before a sandbox shuts down. Captures the sandbox name and unregisters
	 *  the file-change delegate so it doesn't outlive the instance. */
	void HandlePreSandboxShutdown(UE::FileSandboxCore::ISandboxInstance& Instance);

	/** Called when the active sandbox's file set changes. Fires OnUpdatePendingFileList
	 *  for each conversation that was tracking the sandbox. */
	void HandleSandboxFilesChanged(const FString& SandboxName);

	/** Called after a sandbox has shut down. Fires OnUpdatePendingFileList with
	 *  clear options for each conversation that was tracking the sandbox. */
	void HandlePostSandboxShutdown();

	// -------------------------------------------------------------------------
	// Global sandbox operations
	// -------------------------------------------------------------------------

	/** Return the active sandbox name, or empty if no sandbox is active. */
	TOptional<FString> GetCurrentActiveSandboxName() const;

	/** Enter the named sandbox. Returns true on success. */
	bool EnterSandbox(const FString& Name, const FString& Description);

	/** Leave the active Epic Developer Assistant sandbox. */
	void LeaveSandbox();

	/** Persist sandbox files for the given conversation. Returns true on success. */
	bool PersistSandboxFiles(const TArray<FString>& Files);

	/** Discard sandbox files for the given conversation. */
	void DiscardSandboxFiles(const TArray<FString>& Files);

	// -------------------------------------------------------------------------
	// Sandbox metadata operations
	// -------------------------------------------------------------------------

	/**
	 * Read the active sandbox's metadata and return the files attributed to
	 * ConversationId, or an empty optional if no attribution exists.
	 */
	TOptional<TArray<FString>> GetConversationFilesFromSandboxMetadata(
		const FString& ConversationId) const;

	/**
	 * Remove ConversationId's attribution entry from the active sandbox's metadata.json.
	 * Returns true if no other conversations remain attributed (safe to leave the sandbox).
	 */
	bool RemoveConversationFromSandboxMetadata(const FString& ConversationId);

	// -------------------------------------------------------------------------
	// ShuttingDownSandboxName accessors (guarded by ShuttingDownMutex)
	// -------------------------------------------------------------------------

	/** Set the name of the sandbox that is currently shutting down. */
	void SetShuttingDownName(FString Name);

	/** Move out and reset the name of the sandbox that is currently shutting down.
	 *  Returns empty if none was set. */
	TOptional<FString> TakeShuttingDownName();

	// -------------------------------------------------------------------------
	// Private state
	// -------------------------------------------------------------------------

	// Called with each FUpdatePendingFileListOptions produced by lifecycle events.
	FOnUpdatePendingFileList OnUpdatePendingFileList;

	// Sandbox lifecycle delegate handles, registered in the constructor.
	UE::ToolsetRegistry::FDelegateHandleRaii SandboxStartupHandle;
	UE::ToolsetRegistry::FDelegateHandleRaii SandboxPreShutdownHandle;
	UE::ToolsetRegistry::FDelegateHandleRaii SandboxPostShutdownHandle;
	UE::ToolsetRegistry::FDelegateHandleRaii SandboxFilesChangedHandle;

	// Maps each conversation ID to the name of the sandbox it last used.
	// Game-thread-only: all accesses must occur on the game thread.
	TMap<FString, FString> SandboxNameByConversationId;

	// Name of the sandbox currently shutting down, captured in OnPreSandboxShutdown
	// and consumed in OnPostSandboxShutdown. Guarded by ShuttingDownMutex.
	UE::FMutex ShuttingDownMutex;
	TOptional<FString> ShuttingDownSandboxName;

	friend class FSandboxToolCallScope;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FAIAssistantWebApplicationAccessor;
	friend class FAgentSandboxManagerAccessor;
#endif
};

} // namespace UE::AIAssistant
