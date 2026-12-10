// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Serialization/JsonSerializable.h"
#include "Serialization/JsonSerializerMacros.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

#include "AIAssistantConversationTypes.h"

class UTransactor;

namespace UE::AIAssistant
{
	// Status indicating how a file was changed.
	enum class EPendingFileStatus
	{
		Added,
		Removed,
		Modified,
		Moved,
	};

	#define UE_AI_ASSISTANT_PENDING_FILE_STATUS_ENUM(X) \
		X(EPendingFileStatus::Added, "added"), \
		X(EPendingFileStatus::Removed, "removed"), \
		X(EPendingFileStatus::Modified, "modified"), \
		X(EPendingFileStatus::Moved, "moved")

	AIASSISTANT_API void LexFromString(EPendingFileStatus& OutputValue, const TCHAR* String);
	AIASSISTANT_API FString LexToString(EPendingFileStatus Value);

	// Metadata describing a file that has been modified by tool calls.
	struct FPendingFileMetadata : public FJsonSerializable
	{
		// Display name shown to the user (e.g., filename without path).
		FString DisplayName;
		// Full path to the source file.
		FString FullPath;
		// Status indicating how the file was changed.
		EPendingFileStatus Status = EPendingFileStatus::Modified;
		// For moved files, the original path before the move.
		TOptional<FString> OriginalPath;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("displayName", DisplayName);
			JSON_SERIALIZE("fullPath", FullPath);
			JSON_SERIALIZE_ENUM("status", Status);
			JSON_SERIALIZE_OPTIONAL("originalPath", OriginalPath);
		END_JSON_SERIALIZER
	};

	// Argument for UpdatePendingFileList.
	struct FUpdatePendingFileListOptions : public FJsonSerializable
	{
		// ID of the conversation this file list belongs to.
		// If unspecified, the currently active conversation is used.
		TOptional<FConversationId> ConversationId;
		// List of file metadata describing the pending file changes.
		TArray<FPendingFileMetadata> Files;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE_OPTIONAL_OBJECT_SERIALIZABLE("conversationId", ConversationId);
			JSON_SERIALIZE_ARRAY_SERIALIZABLE("files", Files, FPendingFileMetadata);
		END_JSON_SERIALIZER
	};

	// Argument for OnPendingFileDecision callback.
	struct FOnPendingFileDecisionOptions : public FJsonSerializable
	{
		// Unique ID of the conversation.
		FConversationId ConversationId;
		bool bAccepted = false;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE_OBJECT_SERIALIZABLE("conversationId", ConversationId);
			JSON_SERIALIZE("accepted", bAccepted);
		END_JSON_SERIALIZER
	};

/** Sink for pending-file-list updates emitted by a staging backend. */
using FOnUpdatePendingFileList = TFunction<void(FUpdatePendingFileListOptions)>;

/**
 * RAII scope for a single tool call.
 *
 * Returned by IAgentStagingBackend::BeginToolCall before a tool executes. The
 * backend snapshots whatever pre-call state it needs when the scope is created;
 * the caller invokes Complete() after the tool succeeds (and after dirty packages
 * have been saved) to attribute the call's file changes, or Abort() after the
 * tool fails so the backend can react (e.g. roll back captured state). Destroying
 * the scope without calling either discards the call's attribution without
 * affecting anything already staged.
 */
class IToolCallScope
{
public:
	virtual ~IToolCallScope() = default;

	/** Attribute this tool call's file changes. Must be called on the game thread. */
	virtual void Complete() = 0;

	/**
	 * Notify the backend that the tool call failed. The backend discards this
	 * call's attribution and may roll back state it captured for the call.
	 * Default is a no-op for backends with nothing to roll back. Must be called
	 * on the game thread; mutually exclusive with Complete().
	 */
	virtual void Abort()
	{
	}

	/**
	 * Get the undo buffer this call's edits are being captured into.
	 *
	 * Must be called on the game thread.
	 *
	 * @return The call's buffer, or null when this backend is not capturing the
	 *         call's edits, in which case the tool runs uncaptured.
	 */
	virtual TWeakObjectPtr<UTransactor> GetCaptureBuffer() const
	{
		return {};
	}
};

/**
 * Backend that captures, lists, reverts, and accepts the agent's file changes -
 * the "staging area" the user inspects before keeping or discarding agent work.
 *
 * FWebApplication owns exactly one backend and drives it through this interface,
 * so the concrete implementation (sandbox, source control, ...) is swappable and
 * selectable by configuration. Implementations communicate pending file list
 * updates back to FWebApplication through the sink set post-construction via
 * SetOnUpdatePendingFileList. All methods run on the game thread.
 */
class IAgentStagingBackend
{
public:
	virtual ~IAgentStagingBackend() = default;

	/** Short identifier for this backend (e.g. "Sandbox", "SourceControl"); for logs and tests. */
	virtual FName GetBackendName() const = 0;

	/**
	 * Begin a tool call for a conversation.
	 *
	 * Ensures whatever backing storage the backend uses exists for the conversation
	 * and snapshots pre-call state. On success, returns a scope whose Complete()
	 * attributes the call's changes. On failure, returns an error; the caller must
	 * propagate it without executing the tool. A backend that is enabled but has
	 * nothing to stage (e.g. source control disabled) returns a no-op scope so the
	 * tool still runs.
	 */
	virtual TValueOrError<TUniquePtr<IToolCallScope>, FString> BeginToolCall(
		const FString& ToolCallName,
		const TOptional<FString>& ToolCallId,
		const FString& ConversationId) = 0;

	/**
	 * Handle a pending file accept/reject decision from the user. Accept drops the
	 * conversation's changes from the staging area (leaving them on disk); reject
	 * reverts them to their pre-agent state.
	 */
	virtual void OnPendingFileDecision(const FOnPendingFileDecisionOptions& Options) = 0;

	/**
	 * Set the sink this backend emits pending-file-list updates through. The
	 * owner (FWebApplication) sets it once, on its outermost backend, after
	 * construction. Every backend must keep the user's pending file list
	 * accurate through this sink: emit whenever a conversation's pending files
	 * change (tool-call attribution, asynchronous staging events, decision
	 * processing). A backend that wraps another backend rewires the inner
	 * backend's sink so inner updates flow through the wrapper's merge.
	 *
	 * @param InOnUpdatePendingFileList Update sink; may be null to disconnect.
	 */
	virtual void SetOnUpdatePendingFileList(
		FOnUpdatePendingFileList InOnUpdatePendingFileList) = 0;

	/**
	 * Current pending files for one conversation. Pull counterpart to the
	 * update sink: lets the owner query state on demand and lets a wrapping
	 * backend merge the wrapped backend's files with its own.
	 *
	 * @param ConversationId Conversation to report files for.
	 * @return Pending file metadata; empty when nothing is staged.
	 */
	virtual TArray<FPendingFileMetadata> GetPendingFiles(
		const FString& ConversationId) const = 0;

	/** Reset all conversation and backend state. */
	virtual void Reset() = 0;
};

} // namespace UE::AIAssistant
