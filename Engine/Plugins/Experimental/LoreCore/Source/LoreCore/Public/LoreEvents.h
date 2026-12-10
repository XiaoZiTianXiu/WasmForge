// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

#include <type_traits>

// lore.h carries no linkage guard of its own, so every include site must supply one.
extern "C" {
#include "lore.h"
}

#include "LoreResult.h"
#include "LoreTypes.h"

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOG event.
 *
 * Reachable only through FLoreEventView::AsLog(), which yields a falsy view when the event is
 * tagged as anything else. That makes the boolean test optional for safety:
 *
 *     if (const FLoreLogEventDataView Log = Event.AsLog()) { ... Log.GetMessage() ... }
 *
 * Lifetime: the same as the FLoreEventView it came from. The string getters hand back
 * FLoreStringView for that reason -- keeping the text past the callback is .ToString().
 */
class FLoreLogEventDataView
{
public:
	constexpr FLoreLogEventDataView() = default;

	constexpr explicit FLoreLogEventDataView(const lore_log_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	lore_log_level_t GetLevel() const { return Payload ? Payload->level : LORE_LOG_LEVEL_NONE; }

	uint32 GetCategory() const { return Payload ? Payload->category : 0u; }

	uint64 GetTimestamp() const { return Payload ? Payload->timestamp : 0ull; }

	FLoreStringView GetMessage() const
	{
		return Payload ? FLoreStringView(Payload->message) : FLoreStringView();
	}

	FLoreStringView GetLocation() const
	{
		return Payload ? FLoreStringView(Payload->location) : FLoreStringView();
	}

private:
	const lore_log_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_ERROR event.
 */
class FLoreErrorEventDataView
{
public:
	constexpr FLoreErrorEventDataView() = default;

	constexpr explicit FLoreErrorEventDataView(const lore_error_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint32 GetErrorType() const { return Payload ? Payload->error_type : 0u; }

	FLoreStringView GetErrorInner() const
	{
		return Payload ? FLoreStringView(Payload->error_inner) : FLoreStringView();
	}

private:
	const lore_error_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_COMPLETE event.
 */
class FLoreCompleteEventDataView
{
public:
	constexpr FLoreCompleteEventDataView() = default;

	constexpr explicit FLoreCompleteEventDataView(const lore_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/**
	 * The operation's completion status: zero on success, non-zero on failure.
	 *
	 * A falsy view answers MAX_int32 rather than 0, because 0 is the success status and would
	 * read as a verdict this view is in no position to give.
	 */
	int32 GetStatus() const { return Payload ? Payload->status : MAX_int32; }

	/** The error detail of the operation: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_END event.
 */
class FLoreEndEventDataView
{
public:
	constexpr FLoreEndEventDataView() = default;

	constexpr explicit FLoreEndEventDataView(const lore_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_MAINTENANCE event: an
 * informational message about maintenance work.
 */
class FLoreMaintenanceEventDataView
{
public:
	constexpr FLoreMaintenanceEventDataView() = default;

	constexpr explicit FLoreMaintenanceEventDataView(const lore_maintenance_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetMessage() const
	{
		return Payload ? FLoreStringView(Payload->message) : FLoreStringView();
	}

private:
	const lore_maintenance_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_PROGRESS event.
 *
 * The payload carries no data; the event is the signal, emitted at the interval set with
 * FLoreGlobalArgs::SetEventIntervalMs.
 */
class FLoreProgressEventDataView
{
public:
	constexpr FLoreProgressEventDataView() = default;

	constexpr explicit FLoreProgressEventDataView(const lore_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_AUTH_IDENTITY event: one
 * authentication identity held in local storage.
 */
class FLoreAuthIdentityEventDataView
{
public:
	constexpr FLoreAuthIdentityEventDataView() = default;

	constexpr explicit FLoreAuthIdentityEventDataView(const lore_auth_identity_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** URL of the auth service the identity was issued by. */
	FLoreStringView GetAuthUrl() const
	{
		return Payload ? FLoreStringView(Payload->auth_url) : FLoreStringView();
	}

	/** The resource the identity authorizes. Empty on an authentication token. */
	FLoreStringView GetResource() const
	{
		return Payload ? FLoreStringView(Payload->resource) : FLoreStringView();
	}

	FLoreStringView GetUserId() const
	{
		return Payload ? FLoreStringView(Payload->user_id) : FLoreStringView();
	}

	/** The root domains the identity is authorized for, comma separated. */
	FLoreStringView GetAuthorizedDomains() const
	{
		return Payload ? FLoreStringView(Payload->authorized_domains) : FLoreStringView();
	}

	/** Milliseconds since the UNIX epoch, or zero when Lore has no expiry to report. */
	uint64 GetExpires() const { return Payload ? Payload->expires : 0ull; }

	/** The cached token, populated only when the call asked for it. */
	FLoreStringView GetToken() const
	{
		return Payload ? FLoreStringView(Payload->token) : FLoreStringView();
	}

private:
	const lore_auth_identity_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_AUTH_URL event: the URL a login
 * has to be completed at, which Lore emits in place of opening a browser itself, and whenever the
 * login has a code the user may need to enter or confirm there.
 */
class FLoreAuthUrlEventDataView
{
public:
	constexpr FLoreAuthUrlEventDataView() = default;

	constexpr explicit FLoreAuthUrlEventDataView(const lore_auth_url_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetUrl() const
	{
		return Payload ? FLoreStringView(Payload->url) : FLoreStringView();
	}

	/** Code the user enters or confirms at the URL. Empty when the login doesn't ask for one. */
	FLoreStringView GetUserCode() const
	{
		return Payload ? FLoreStringView(Payload->user_code) : FLoreStringView();
	}

private:
	const lore_auth_url_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_AUTH_USER_INFO event: one user
 * identity and the display name it resolved to.
 */
class FLoreAuthUserInfoEventDataView
{
public:
	constexpr FLoreAuthUserInfoEventDataView() = default;

	constexpr explicit FLoreAuthUserInfoEventDataView(const lore_auth_user_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetId() const
	{
		return Payload ? FLoreStringView(Payload->id) : FLoreStringView();
	}

	/** The display name. An identity that resolved to nothing reports its own ID here. */
	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

private:
	const lore_auth_user_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_AUTH_USER_TOKEN event: a user's
 * token, together with the identity it was issued to.
 */
class FLoreAuthUserTokenEventDataView
{
public:
	constexpr FLoreAuthUserTokenEventDataView() = default;

	constexpr explicit FLoreAuthUserTokenEventDataView(const lore_auth_user_token_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetId() const
	{
		return Payload ? FLoreStringView(Payload->id) : FLoreStringView();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	FLoreStringView GetToken() const
	{
		return Payload ? FLoreStringView(Payload->token) : FLoreStringView();
	}

	/** The username the token itself carries, which need not match the display name. */
	FLoreStringView GetPreferredUsername() const
	{
		return Payload ? FLoreStringView(Payload->preferred_username) : FLoreStringView();
	}

	/** Whether the token belongs to a service account rather than a person. */
	bool IsServiceAccount() const { return Payload && Payload->flag_service_account != 0; }

	/** Milliseconds since the UNIX epoch, or zero when Lore has no expiry to report. */
	uint64 GetExpires() const { return Payload ? Payload->expires : 0ull; }

	/**
	 * When the stored refresh token stops working, in milliseconds since the UNIX epoch. Zero when
	 * there is no refresh token, or the provider gave no deadline.
	 */
	uint64 GetRefreshExpires() const { return Payload ? Payload->refresh_expires : 0ull; }

	/** Whether a refresh token is stored for the identity. */
	bool IsRefreshable() const { return Payload && Payload->refreshable != 0; }

private:
	const lore_auth_user_token_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_AUTH_PENDING event: an interactive
 * login still waiting for the user's approval, which Lore emits once per poll.
 */
class FLoreAuthPendingEventDataView
{
public:
	constexpr FLoreAuthPendingEventDataView() = default;

	constexpr explicit FLoreAuthPendingEventDataView(const lore_auth_pending_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Whole seconds since polling began. */
	uint64 GetElapsedSecs() const { return Payload ? Payload->elapsed_secs : 0ull; }

	/** Whole seconds until the next poll. */
	uint64 GetIntervalSecs() const { return Payload ? Payload->interval_secs : 0ull; }

	/** Whole seconds left before the session expires unapproved. */
	uint64 GetRemainingSecs() const { return Payload ? Payload->remaining_secs : 0ull; }

private:
	const lore_auth_pending_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_ACQUIRE_BEGIN event: the
 * head of a lock acquire report, which Lore emits once before the per-path events stream.
 */
class FLoreLockFileAcquireBeginEventDataView
{
public:
	constexpr FLoreLockFileAcquireBeginEventDataView() = default;

	constexpr explicit FLoreLockFileAcquireBeginEventDataView(
		const lore_lock_file_acquire_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_LOCK_FILE_ACQUIRE events follow this one. */
	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

	/** Whether the paths that follow were already owned rather than newly locked. */
	bool IsIgnored() const { return Payload && Payload->ignored != 0; }

private:
	const lore_lock_file_acquire_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_ACQUIRE event: one path
 * covered by a lock acquire report, of which Lore emits one per path.
 */
class FLoreLockFileAcquireEventDataView
{
public:
	constexpr FLoreLockFileAcquireEventDataView() = default;

	constexpr explicit FLoreLockFileAcquireEventDataView(
		const lore_lock_file_acquire_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/**
	 * The locked path, as Lore gives it: relative to the repository root.
	 */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_lock_file_acquire_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_QUERY_BEGIN event: the
 * head of a lock query's results, which Lore emits once before the per-match events stream.
 */
class FLoreLockFileQueryBeginEventDataView
{
public:
	constexpr FLoreLockFileQueryBeginEventDataView() = default;

	constexpr explicit FLoreLockFileQueryBeginEventDataView(
		const lore_lock_file_query_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_LOCK_FILE_QUERY events follow this one. */
	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

private:
	const lore_lock_file_query_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_QUERY event: one lock
 * matched by a lock query, of which Lore emits one per match.
 */
class FLoreLockFileQueryEventDataView
{
public:
	constexpr FLoreLockFileQueryEventDataView() = default;

	constexpr explicit FLoreLockFileQueryEventDataView(const lore_lock_file_query_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/**
	 * The locked path, as Lore gives it: relative to the repository root.
	 */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	FLoreStringView GetOwner() const
	{
		return Payload ? FLoreStringView(Payload->owner) : FLoreStringView();
	}

	/**
	 * The branch the lock belongs to.
	 */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** When the lock was taken, in Lore's own units. */
	uint64 GetLockedAt() const { return Payload ? Payload->locked_at : 0ull; }

private:
	const lore_lock_file_query_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_RELEASE_BEGIN event: the
 * head of a lock release report, which Lore emits once before the per-path events stream.
 */
class FLoreLockFileReleaseBeginEventDataView
{
public:
	constexpr FLoreLockFileReleaseBeginEventDataView() = default;

	constexpr explicit FLoreLockFileReleaseBeginEventDataView(
		const lore_lock_file_release_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_LOCK_FILE_RELEASE events follow this one. */
	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

	/** Whether no matching lock was found to release. */
	bool IsNotFound() const { return Payload && Payload->not_found != 0; }

private:
	const lore_lock_file_release_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_RELEASE event: one path
 * covered by a lock release report, of which Lore emits one per path.
 */
class FLoreLockFileReleaseEventDataView
{
public:
	constexpr FLoreLockFileReleaseEventDataView() = default;

	constexpr explicit FLoreLockFileReleaseEventDataView(
		const lore_lock_file_release_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/**
	 * The released path, as Lore gives it: relative to the repository root.
	 */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_lock_file_release_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_STATUS_BEGIN event: the
 * head of a lock status report, which Lore emits once before the per-file events stream.
 */
class FLoreLockFileStatusBeginEventDataView
{
public:
	constexpr FLoreLockFileStatusBeginEventDataView() = default;

	constexpr explicit FLoreLockFileStatusBeginEventDataView(
		const lore_lock_file_status_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_LOCK_FILE_STATUS events follow this one. */
	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

private:
	const lore_lock_file_status_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LOCK_FILE_STATUS event: the lock
 * held on one file, of which Lore emits one per locked file.
 */
class FLoreLockFileStatusEventDataView
{
public:
	constexpr FLoreLockFileStatusEventDataView() = default;

	constexpr explicit FLoreLockFileStatusEventDataView(
		const lore_lock_file_status_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/**
	 * The locked path, as Lore gives it: relative to the repository root.
	 */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	FLoreStringView GetOwner() const
	{
		return Payload ? FLoreStringView(Payload->owner) : FLoreStringView();
	}

	/** When the lock was taken, in Lore's own units. */
	uint64 GetLockedAt() const { return Payload ? Payload->locked_at : 0ull; }

private:
	const lore_lock_file_status_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILTER_EXCLUDE event: one path a
 * view filter kept out of the operation.
 */
class FLoreFilterExcludeEventDataView
{
public:
	constexpr FLoreFilterExcludeEventDataView() = default;

	constexpr explicit FLoreFilterExcludeEventDataView(const lore_filter_exclude_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Why the path was excluded, as Lore's own code. */
	uint8 GetReason() const { return Payload ? Payload->reason : 0u; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_filter_exclude_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_fragment_t: the header describing how one piece of content
 * is stored and how large it is, both as held in storage and once reassembled.
 */
class FLoreFragmentView
{
public:
	constexpr FLoreFragmentView() = default;

	constexpr explicit FLoreFragmentView(const lore_fragment_t& InFragment)
		: Fragment(&InFragment)
	{
	}

	constexpr explicit operator bool() const { return Fragment != nullptr; }

	/** Storage flags recorded for the fragment. */
	uint32 GetFlags() const { return Fragment ? Fragment->flags : 0u; }

	/** Stored size of the payload in bytes. */
	uint32 GetSizePayload() const { return Fragment ? Fragment->size_payload : 0u; }

	/** Size in bytes once decompressed and reassembled. */
	uint64 GetSizeContent() const { return Fragment ? Fragment->size_content : 0ull; }

private:
	const lore_fragment_t* Fragment = nullptr;
};

/**
 * A borrowed, read-only view over a lore_branch_point_t: a branch paired with a revision on it.
 */
class FLoreBranchPointView
{
public:
	constexpr FLoreBranchPointView() = default;

	constexpr explicit FLoreBranchPointView(const lore_branch_point_t& InBranchPoint)
		: BranchPoint(&InBranchPoint)
	{
	}

	constexpr explicit operator bool() const { return BranchPoint != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return BranchPoint
			? FLoreBranchId(TConstArrayView<uint8>(BranchPoint->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The revision on the branch. */
	FLoreHash GetRevision() const
	{
		return BranchPoint
			? FLoreHash(TConstArrayView<uint8>(BranchPoint->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_point_t* BranchPoint = nullptr;
};

/**
 * A borrowed, read-only view over a lore_branch_point_array_t.
 *
 * Same lifetime rule as the view it came from, and it extends to the elements: indexing or iterating
 * hands back FLoreBranchPointViews into the very same buffer, so they die with it.
 */
class FLoreBranchPointArrayView
{
public:
	/** Yields FLoreBranchPointView by value; there is no element object to hand back a reference to. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const lore_branch_point_t* InElement)
			: Element(InElement)
		{
		}

		FLoreBranchPointView operator*() const { return FLoreBranchPointView(*Element); }

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const lore_branch_point_t* Element;
	};

	constexpr FLoreBranchPointArrayView() = default;

	constexpr explicit FLoreBranchPointArrayView(const lore_branch_point_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape. The count drives pointer
	 * arithmetic here, so it has to agree with IsEmpty() rather than be checked at every use.
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	FLoreBranchPointView operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return FLoreBranchPointView(Data.ptr[Index]);
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

private:
	lore_branch_point_array_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over a lore_branch_diff_node_data_t: one changed node in a branch diff,
 * as the action applied to it and the path it applies to.
 */
class FLoreBranchDiffNodeView
{
public:
	constexpr FLoreBranchDiffNodeView() = default;

	constexpr explicit FLoreBranchDiffNodeView(const lore_branch_diff_node_data_t& InNode)
		: Node(&InNode)
	{
	}

	constexpr explicit operator bool() const { return Node != nullptr; }

	/** The change applied to the node. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const { return Node ? Node->action : LORE_FILE_ACTION_KEEP; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Node ? FLoreStringView(Node->path) : FLoreStringView();
	}

	/** Whether the change was merged automatically. */
	bool IsAutomerged() const { return Node && Node->automerged != 0; }

	/** Where the node was before it was moved or copied. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Node ? FLoreStringView(Node->from_path) : FLoreStringView();
	}

private:
	const lore_branch_diff_node_data_t* Node = nullptr;
};

/**
 * A borrowed, read-only view over a lore_branch_switch_data_t: the branch a switch involves, and the
 * revisions known for it.
 */
class FLoreBranchSwitchDataView
{
public:
	constexpr FLoreBranchSwitchDataView() = default;

	constexpr explicit FLoreBranchSwitchDataView(const lore_branch_switch_data_t& InData)
		: Data(&InData)
	{
	}

	constexpr explicit operator bool() const { return Data != nullptr; }

	FLoreBranchId GetId() const
	{
		return Data
			? FLoreBranchId(TConstArrayView<uint8>(Data->id.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetName() const
	{
		return Data ? FLoreStringView(Data->name) : FLoreStringView();
	}

	/** Latest revision known locally for the branch. */
	FLoreHash GetLatestLocal() const
	{
		return Data
			? FLoreHash(TConstArrayView<uint8>(Data->latest_local.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Latest revision known on the remote for the branch. */
	FLoreHash GetLatestRemote() const
	{
		return Data
			? FLoreHash(TConstArrayView<uint8>(Data->latest_remote.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision the branch is switched to. */
	FLoreHash GetRevision() const
	{
		return Data
			? FLoreHash(TConstArrayView<uint8>(Data->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Where the branch exists. A falsy view answers the local location. */
	lore_branch_location_t GetLocation() const
	{
		return Data ? Data->location : LORE_BRANCH_LOCATION_LOCAL;
	}

private:
	const lore_branch_switch_data_t* Data = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FRAGMENT_WRITE event: one fragment
 * that was either written to the store or found already there.
 */
class FLoreFragmentWriteEventDataView
{
public:
	constexpr FLoreFragmentWriteEventDataView() = default;

	constexpr explicit FLoreFragmentWriteEventDataView(const lore_fragment_write_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreFragmentView GetFragment() const
	{
		return Payload ? FLoreFragmentView(Payload->fragment) : FLoreFragmentView();
	}

	/** Whether the fragment already existed, making the write a deduplication instead. */
	bool IsDeduplicated() const { return Payload && Payload->deduplicated != 0; }

private:
	const lore_fragment_write_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_METADATA event: a single metadata
 * key and its value.
 */
class FLoreMetadataEventDataView
{
public:
	constexpr FLoreMetadataEventDataView() = default;

	constexpr explicit FLoreMetadataEventDataView(const lore_metadata_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetKey() const
	{
		return Payload ? FLoreStringView(Payload->key) : FLoreStringView();
	}

	/** The value, which carries its own type tag rather than being one fixed kind. */
	FLoreMetadataView GetValue() const
	{
		return Payload ? FLoreMetadataView(Payload->value) : FLoreMetadataView();
	}

private:
	const lore_metadata_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_METADATA_CLEAR_FILE event: one file
 * whose metadata was cleared.
 */
class FLoreMetadataClearFileEventDataView
{
public:
	constexpr FLoreMetadataClearFileEventDataView() = default;

	constexpr explicit FLoreMetadataClearFileEventDataView(
		const lore_metadata_clear_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_metadata_clear_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_PATH_IGNORE event: one path an
 * ignore rule kept out of the operation.
 */
class FLorePathIgnoreEventDataView
{
public:
	constexpr FLorePathIgnoreEventDataView() = default;

	constexpr explicit FLorePathIgnoreEventDataView(const lore_path_ignore_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_path_ignore_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_CLONE_BEGIN event: what
 * a clone resolved its arguments to, emitted once before the work starts.
 */
class FLoreRepositoryCloneBeginEventDataView
{
public:
	constexpr FLoreRepositoryCloneBeginEventDataView() = default;

	constexpr explicit FLoreRepositoryCloneBeginEventDataView(
		const lore_repository_clone_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreStringView GetBranch() const
	{
		return Payload ? FLoreStringView(Payload->branch) : FLoreStringView();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The local path the clone is written to. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_repository_clone_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_repository_clone_count_data_t: how far a clone has got,
 * counted in files, fragments, and bytes.
 */
class FLoreRepositoryCloneCountDataView
{
public:
	constexpr FLoreRepositoryCloneCountDataView() = default;

	constexpr explicit FLoreRepositoryCloneCountDataView(
		const lore_repository_clone_count_data_t& InCount)
		: Count(&InCount)
	{
	}

	constexpr explicit operator bool() const { return Count != nullptr; }

	/** Files finished. */
	uint64 GetFileComplete() const { return Count ? Count->file_complete : 0ull; }

	/** Files kept because they already matched. */
	uint64 GetFileRetain() const { return Count ? Count->file_retain : 0ull; }

	/** Files replaced. */
	uint64 GetFileReplace() const { return Count ? Count->file_replace : 0ull; }

	/**
	 * Files discovered to process so far, which is only the total once discovery has finished.
	 */
	uint64 GetFileCount() const { return Count ? Count->file_count : 0ull; }

	/** Files being processed right now. */
	uint64 GetFileInflight() const { return Count ? Count->file_inflight : 0ull; }

	/** Fragment fetches in flight right now. */
	uint64 GetFragmentInflight() const { return Count ? Count->fragment_inflight : 0ull; }

	uint64 GetBytesTransferred() const { return Count ? Count->bytes_transferred : 0ull; }

	uint64 GetBytesTotal() const { return Count ? Count->bytes_total : 0ull; }

	/** Whether file discovery has finished, and so whether the totals are final. */
	bool IsDiscoveryComplete() const { return Count && Count->discovery_complete != 0; }

private:
	const lore_repository_clone_count_data_t* Count = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_CLONE_END event: what a
 * clone ended up bringing down, emitted once the work is done.
 */
class FLoreRepositoryCloneEndEventDataView
{
public:
	constexpr FLoreRepositoryCloneEndEventDataView() = default;

	constexpr explicit FLoreRepositoryCloneEndEventDataView(
		const lore_repository_clone_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetBranch() const
	{
		return Payload ? FLoreStringView(Payload->branch) : FLoreStringView();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The final counts. */
	FLoreRepositoryCloneCountDataView GetCount() const
	{
		return Payload
			? FLoreRepositoryCloneCountDataView(Payload->count)
			: FLoreRepositoryCloneCountDataView();
	}

private:
	const lore_repository_clone_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_CLONE_PROGRESS event,
 * which Lore emits periodically while a clone runs.
 */
class FLoreRepositoryCloneProgressEventDataView
{
public:
	constexpr FLoreRepositoryCloneProgressEventDataView() = default;

	constexpr explicit FLoreRepositoryCloneProgressEventDataView(
		const lore_repository_clone_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryCloneCountDataView GetCount() const
	{
		return Payload
			? FLoreRepositoryCloneCountDataView(Payload->count)
			: FLoreRepositoryCloneCountDataView();
	}

private:
	const lore_repository_clone_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_DEPENDENCY_RESOLVE_BEGIN event:
 * emitted once before dependency resolution walks its edges.
 */
class FLoreDependencyResolveBeginEventDataView
{
public:
	constexpr FLoreDependencyResolveBeginEventDataView() = default;

	constexpr explicit FLoreDependencyResolveBeginEventDataView(
		const lore_dependency_resolve_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many root files resolution starts from. */
	uint64 GetRootCount() const { return Payload ? Payload->root_count : 0ull; }

private:
	const lore_dependency_resolve_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_DEPENDENCY_RESOLVE_ITEM event: one
 * resolved dependency edge.
 */
class FLoreDependencyResolveItemEventDataView
{
public:
	constexpr FLoreDependencyResolveItemEventDataView() = default;

	constexpr explicit FLoreDependencyResolveItemEventDataView(
		const lore_dependency_resolve_item_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Path of the file the dependency comes from. */
	FLoreStringView GetSource() const
	{
		return Payload ? FLoreStringView(Payload->source) : FLoreStringView();
	}

	/** Path of the file the dependency points to. */
	FLoreStringView GetTarget() const
	{
		return Payload ? FLoreStringView(Payload->target) : FLoreStringView();
	}

	/** Tags on this dependency edge. */
	FLoreStringArrayView GetTags() const
	{
		return Payload ? FLoreStringArrayView(Payload->tags) : FLoreStringArrayView();
	}

private:
	const lore_dependency_resolve_item_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_DEPENDENCY_RESOLVE_END event:
 * emitted once dependency resolution is done.
 */
class FLoreDependencyResolveEndEventDataView
{
public:
	constexpr FLoreDependencyResolveEndEventDataView() = default;

	constexpr explicit FLoreDependencyResolveEndEventDataView(
		const lore_dependency_resolve_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many dependency edges were resolved. */
	uint64 GetResolvedCount() const { return Payload ? Payload->resolved_count : 0ull; }

private:
	const lore_dependency_resolve_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_CONFIG_GET event: one
 * configuration key and the value read for it.
 */
class FLoreRepositoryConfigGetEventDataView
{
public:
	constexpr FLoreRepositoryConfigGetEventDataView() = default;

	constexpr explicit FLoreRepositoryConfigGetEventDataView(
		const lore_repository_config_get_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetKey() const
	{
		return Payload ? FLoreStringView(Payload->key) : FLoreStringView();
	}

	FLoreStringView GetValue() const
	{
		return Payload ? FLoreStringView(Payload->value) : FLoreStringView();
	}

private:
	const lore_repository_config_get_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_CREATE event: the
 * repository that was created.
 */
class FLoreRepositoryCreateEventDataView
{
public:
	constexpr FLoreRepositoryCreateEventDataView() = default;

	constexpr explicit FLoreRepositoryCreateEventDataView(
		const lore_repository_create_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetId() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->id.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	/** The local path of the created repository. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_repository_create_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_DATA event: how a
 * repository describes itself.
 */
class FLoreRepositoryDataEventDataView
{
public:
	constexpr FLoreRepositoryDataEventDataView() = default;

	constexpr explicit FLoreRepositoryDataEventDataView(const lore_repository_data_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetRemoteUrl() const
	{
		return Payload ? FLoreStringView(Payload->remote_url) : FLoreStringView();
	}

	FLoreRepositoryId GetId() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->id.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreInstanceId GetInstanceId() const
	{
		return Payload
			? FLoreInstanceId(TConstArrayView<uint8>(Payload->instance_id.data, FLoreInstanceId::NumBytes))
			: FLoreInstanceId();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	FLoreStringView GetDescription() const
	{
		return Payload ? FLoreStringView(Payload->description) : FLoreStringView();
	}

	FLoreBranchId GetDefaultBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->default_branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetDefaultBranchName() const
	{
		return Payload ? FLoreStringView(Payload->default_branch_name) : FLoreStringView();
	}

	FLoreStringView GetCreator() const
	{
		return Payload ? FLoreStringView(Payload->creator) : FLoreStringView();
	}

	/** When the repository was created, in milliseconds since the Unix epoch. */
	uint64 GetCreated() const { return Payload ? Payload->created : 0ull; }

private:
	const lore_repository_data_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_DUMP_BEGIN event: what a
 * dump is about to walk, emitted once before the nodes stream.
 */
class FLoreRepositoryDumpBeginEventDataView
{
public:
	constexpr FLoreRepositoryDumpBeginEventDataView() = default;

	constexpr explicit FLoreRepositoryDumpBeginEventDataView(
		const lore_repository_dump_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_repository_dump_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_DUMP_END event, which
 * marks the end of a dump and carries nothing else.
 */
class FLoreRepositoryDumpEndEventDataView
{
public:
	constexpr FLoreRepositoryDumpEndEventDataView() = default;

	constexpr explicit FLoreRepositoryDumpEndEventDataView(
		const lore_repository_dump_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_repository_dump_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_INSTANCE event: one
 * local checkout of the repository, which Lore emits both when listing instances and when pruning
 * them.
 */
class FLoreRepositoryInstanceEventDataView
{
public:
	constexpr FLoreRepositoryInstanceEventDataView() = default;

	constexpr explicit FLoreRepositoryInstanceEventDataView(
		const lore_repository_instance_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreInstanceId GetInstanceId() const
	{
		return Payload
			? FLoreInstanceId(TConstArrayView<uint8>(Payload->instance_id.data, FLoreInstanceId::NumBytes))
			: FLoreInstanceId();
	}

	/** The instance's location on the file system. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	FLoreStringView GetBranchName() const
	{
		return Payload ? FLoreStringView(Payload->branch_name) : FLoreStringView();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/**
	 * Whether the registration no longer describes a live checkout, which is what makes it a prune
	 * candidate: the path is gone, holds a different instance, or holds no readable instance file.
	 */
	bool IsStale() const { return Payload && Payload->stale != 0; }

private:
	const lore_repository_instance_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_INSTANCE_DELETE_BEGIN event: the
 * instance a delete is about to remove, emitted once before the work starts.
 */
class FLoreRepositoryInstanceDeleteBeginEventDataView
{
public:
	constexpr FLoreRepositoryInstanceDeleteBeginEventDataView() = default;

	constexpr explicit FLoreRepositoryInstanceDeleteBeginEventDataView(
		const lore_repository_instance_delete_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreInstanceId GetInstanceId() const
	{
		return Payload
			? FLoreInstanceId(TConstArrayView<uint8>(Payload->instance_id.data, FLoreInstanceId::NumBytes))
			: FLoreInstanceId();
	}

	/** The instance's location on the file system. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** Whether the instance is SWFS-backed. */
	bool IsSwfs() const { return Payload && Payload->is_swfs != 0; }

	/** Whether this is a dry run, which previews the delete without doing it. */
	bool IsDryRun() const { return Payload && Payload->dry_run != 0; }

private:
	const lore_repository_instance_delete_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_INSTANCE_DELETE_PROGRESS event: the
 * phase an instance delete has reached.
 */
class FLoreRepositoryInstanceDeleteProgressEventDataView
{
public:
	constexpr FLoreRepositoryInstanceDeleteProgressEventDataView() = default;

	constexpr explicit FLoreRepositoryInstanceDeleteProgressEventDataView(
		const lore_repository_instance_delete_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The current phase. A falsy view answers the first phase, unmounting. */
	lore_repository_instance_delete_phase_t GetPhase() const
	{
		return Payload ? Payload->phase : LORE_REPOSITORY_INSTANCE_DELETE_PHASE_UNMOUNTING;
	}

private:
	const lore_repository_instance_delete_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_INSTANCE_DELETE_COMPLETE event: the
 * instance a delete removed, emitted once the work is done.
 */
class FLoreRepositoryInstanceDeleteCompleteEventDataView
{
public:
	constexpr FLoreRepositoryInstanceDeleteCompleteEventDataView() = default;

	constexpr explicit FLoreRepositoryInstanceDeleteCompleteEventDataView(
		const lore_repository_instance_delete_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreInstanceId GetInstanceId() const
	{
		return Payload
			? FLoreInstanceId(TConstArrayView<uint8>(Payload->instance_id.data, FLoreInstanceId::NumBytes))
			: FLoreInstanceId();
	}

private:
	const lore_repository_instance_delete_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_INSTANCE_MOVE_BEGIN event: the
 * instance a move is about to relocate and where to, emitted once before the work starts.
 */
class FLoreRepositoryInstanceMoveBeginEventDataView
{
public:
	constexpr FLoreRepositoryInstanceMoveBeginEventDataView() = default;

	constexpr explicit FLoreRepositoryInstanceMoveBeginEventDataView(
		const lore_repository_instance_move_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreInstanceId GetInstanceId() const
	{
		return Payload
			? FLoreInstanceId(TConstArrayView<uint8>(Payload->instance_id.data, FLoreInstanceId::NumBytes))
			: FLoreInstanceId();
	}

	/** The instance's original location on the file system. */
	FLoreStringView GetSourcePath() const
	{
		return Payload ? FLoreStringView(Payload->source_path) : FLoreStringView();
	}

	/** The instance's new location on the file system. */
	FLoreStringView GetTargetPath() const
	{
		return Payload ? FLoreStringView(Payload->target_path) : FLoreStringView();
	}

private:
	const lore_repository_instance_move_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_INSTANCE_MOVE_COMPLETE event: the
 * instance a move relocated and where it now is, emitted once the work is done.
 */
class FLoreRepositoryInstanceMoveCompleteEventDataView
{
public:
	constexpr FLoreRepositoryInstanceMoveCompleteEventDataView() = default;

	constexpr explicit FLoreRepositoryInstanceMoveCompleteEventDataView(
		const lore_repository_instance_move_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreInstanceId GetInstanceId() const
	{
		return Payload
			? FLoreInstanceId(TConstArrayView<uint8>(Payload->instance_id.data, FLoreInstanceId::NumBytes))
			: FLoreInstanceId();
	}

	/** The instance's new location on the file system. */
	FLoreStringView GetTargetPath() const
	{
		return Payload ? FLoreStringView(Payload->target_path) : FLoreStringView();
	}

private:
	const lore_repository_instance_move_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_LIST_ENTRY event: one
 * repository found on the remote, of which Lore emits one per repository.
 */
class FLoreRepositoryListEntryEventDataView
{
public:
	constexpr FLoreRepositoryListEntryEventDataView() = default;

	constexpr explicit FLoreRepositoryListEntryEventDataView(
		const lore_repository_list_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetId() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->id.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

private:
	const lore_repository_list_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STATE_DUMP event: the
 * revision a dumped state belongs to, and the size of its node tree.
 */
class FLoreRepositoryStateDumpEventDataView
{
public:
	constexpr FLoreRepositoryStateDumpEventDataView() = default;

	constexpr explicit FLoreRepositoryStateDumpEventDataView(
		const lore_repository_state_dump_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreHash GetTreeHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->tree_hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint64 GetTreeSize() const { return Payload ? Payload->tree_size : 0ull; }

private:
	const lore_repository_state_dump_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STATE_DUMP_NODE event:
 * one node of a dumped state tree, of which Lore emits one per node.
 *
 * The tree arrives flattened: the identifiers are what reconstruct its shape, not the arrival
 * order.
 */
class FLoreRepositoryStateDumpNodeEventDataView
{
public:
	constexpr FLoreRepositoryStateDumpNodeEventDataView() = default;

	constexpr explicit FLoreRepositoryStateDumpNodeEventDataView(
		const lore_repository_state_dump_node_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	uint32 GetId() const { return Payload ? Payload->id : 0u; }

	uint32 GetParent() const { return Payload ? Payload->parent : 0u; }

	/** The next node under the same parent. */
	uint32 GetSibling() const { return Payload ? Payload->sibling : 0u; }

	uint16 GetMode() const { return Payload ? Payload->mode : 0u; }

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	uint16 GetFlags() const { return Payload ? Payload->flags : 0u; }

	/** Detail whose meaning depends on the kind of node this is. */
	FLoreStringView GetTypeData() const
	{
		return Payload ? FLoreStringView(Payload->type_data) : FLoreStringView();
	}

private:
	const lore_repository_state_dump_node_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STATUS_COUNT event: how
 * many directories and files the reported state holds, emitted only when the status was asked to
 * count them.
 */
class FLoreRepositoryStatusCountEventDataView
{
public:
	constexpr FLoreRepositoryStatusCountEventDataView() = default;

	constexpr explicit FLoreRepositoryStatusCountEventDataView(
		const lore_repository_status_count_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Directories in the tree, after view filtering. */
	uint64 GetDirectories() const { return Payload ? Payload->directories : 0ull; }

	/** Files in the tree, after view filtering. */
	uint64 GetFiles() const { return Payload ? Payload->files : 0ull; }

private:
	const lore_repository_status_count_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STATUS_FILE event: one
 * file the status has something to say about, of which Lore emits one per file.
 */
class FLoreRepositoryStatusFileEventDataView
{
public:
	constexpr FLoreRepositoryStatusFileEventDataView() = default;

	constexpr explicit FLoreRepositoryStatusFileEventDataView(
		const lore_repository_status_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	/** Whether this is a file, a directory, or a link. A falsy view answers the directory kind. */
	lore_node_type_t GetType() const
	{
		return Payload ? Payload->type : LORE_NODE_TYPE_DIRECTORY;
	}

	bool IsStaged() const { return Payload && Payload->flag_staged != 0; }

	bool IsMerged() const { return Payload && Payload->flag_merged != 0; }

	bool IsConflict() const { return Payload && Payload->flag_conflict != 0; }

	bool IsConflictUnresolved() const { return Payload && Payload->flag_conflict_unresolved != 0; }

	bool IsConflictAutomerged() const { return Payload && Payload->flag_conflict_automerged != 0; }

	/** Whether the local side was chosen to resolve the conflict. */
	bool IsConflictMine() const { return Payload && Payload->flag_conflict_mine != 0; }

	/** Whether the incoming side was chosen to resolve the conflict. */
	bool IsConflictTheirs() const { return Payload && Payload->flag_conflict_theirs != 0; }

	bool IsDirty() const { return Payload && Payload->flag_dirty != 0; }

	/** Where the file came from, for a move or a copy. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Payload ? FLoreStringView(Payload->from_path) : FLoreStringView();
	}

private:
	const lore_repository_status_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STATUS_REVISION event:
 * where the active branch stands locally and remotely.
 *
 * The zero hashes are meaningful here rather than merely absent: they are how Lore says nothing is
 * staged, no merge is pending, or the remote could not answer.
 */
class FLoreRepositoryStatusRevisionEventDataView
{
public:
	constexpr FLoreRepositoryStatusRevisionEventDataView() = default;

	constexpr explicit FLoreRepositoryStatusRevisionEventDataView(
		const lore_repository_status_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetBranchName() const
	{
		return Payload ? FLoreStringView(Payload->branch_name) : FLoreStringView();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	/** Zero when nothing is staged. */
	FLoreHash GetRevisionStaged() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision_staged.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The incoming side of a pending merge. Zero when there is none. */
	FLoreHash GetRevisionMerged() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision_merged.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The last revision merged in from the parent branch, reported only when the sync point was asked for. */
	FLoreHash GetRevisionMergedParentBranch() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(
				Payload->revision_merged_parent_branch.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreHash GetRevisionLocal() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision_local.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint64 GetRevisionLocalNumber() const { return Payload ? Payload->revision_local_number : 0ull; }

	/** Zero when the remote is unavailable or does not hold the branch. */
	FLoreHash GetRevisionRemote() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision_remote.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint64 GetRevisionRemoteNumber() const { return Payload ? Payload->revision_remote_number : 0ull; }

	/** Whether the local side holds revisions that are not on the remote history line. */
	bool IsLocalAhead() const { return Payload && Payload->is_local_ahead != 0; }

	/** Whether the remote holds revisions that are not present locally. */
	bool IsRemoteAhead() const { return Payload && Payload->is_remote_ahead != 0; }

	/** Whether the remote is configured and reachable. Connectivity only, not authorization. */
	bool IsRemoteAvailable() const { return Payload && Payload->remote_available != 0; }

	/** Whether the identity is authorized, which is what makes the remote's answer authoritative. */
	bool IsRemoteAuthorized() const { return Payload && Payload->remote_authorized != 0; }

	/** Whether the branch exists on the remote. */
	bool IsRemoteBranchExist() const { return Payload && Payload->remote_branch_exist != 0; }

private:
	const lore_repository_status_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STATUS_SUMMARY event:
 * the dirty nodes tallied by action, emitted once at the end of a status that reconciled against
 * the file system.
 *
 * What the counts mean depends on which reconciliation ran: for a full scan they are the changes
 * found against the file system, and for a dirty check they are the nodes that stayed dirty.
 */
class FLoreRepositoryStatusSummaryEventDataView
{
public:
	constexpr FLoreRepositoryStatusSummaryEventDataView() = default;

	constexpr explicit FLoreRepositoryStatusSummaryEventDataView(
		const lore_repository_status_summary_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetAdds() const { return Payload ? Payload->adds : 0ull; }

	uint64 GetDeletes() const { return Payload ? Payload->deletes : 0ull; }

	uint64 GetModifies() const { return Payload ? Payload->modifies : 0ull; }

	uint64 GetMoves() const { return Payload ? Payload->moves : 0ull; }

	uint64 GetCopies() const { return Payload ? Payload->copies : 0ull; }

	/** Files the answer required reading, including any that could not be read. */
	uint64 GetHashChecks() const { return Payload ? Payload->hash_checks : 0ull; }

	/** Files a recorded modified time answered for, sparing them a hash check. */
	uint64 GetMtimeMatches() const { return Payload ? Payload->mtime_matches : 0ull; }

private:
	const lore_repository_status_summary_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_STORE_IMMUTABLE_QUERY
 * event: what the store holds for one fragment, of which Lore emits one per fragment queried.
 */
class FLoreRepositoryStoreImmutableQueryEventDataView
{
public:
	constexpr FLoreRepositoryStoreImmutableQueryEventDataView() = default;

	constexpr explicit FLoreRepositoryStoreImmutableQueryEventDataView(
		const lore_repository_store_immutable_query_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Whether the answer came from the remote store rather than the local one. */
	bool IsRemote() const { return Payload && Payload->remote != 0; }

	/**
	 * How well the store matched, as Lore's own code: 0 the exact address exists, 1 the hash exists
	 * in this repository, 2 the hash exists in another one, 3 the hash does not exist.
	 *
	 * A falsy view answers MAX_uint32 rather than 0, because 0 is the found-it code and would read
	 * as a verdict this view is in no position to give.
	 */
	uint32 GetStatus() const { return Payload ? Payload->status : MAX_uint32; }

	/** Whether the payload data itself is in the store, as opposed to only the entry. */
	bool HasPayload() const { return Payload && Payload->payload != 0; }

	/** Whether this fragment was reached by recursing rather than being the one asked for. */
	bool IsSubfragment() const { return Payload && Payload->subfragment != 0; }

	uint32 GetFlags() const { return Payload ? Payload->flags : 0u; }

	uint32 GetPayloadSize() const { return Payload ? Payload->payload_size : 0u; }

	uint64 GetContentSize() const { return Payload ? Payload->content_size : 0ull; }

private:
	const lore_repository_store_immutable_query_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT_MATCH
 * event: one stored copy of a fragment that verification found.
 */
class FLoreRepositoryVerifyFragmentMatchEventDataView
{
public:
	constexpr FLoreRepositoryVerifyFragmentMatchEventDataView() = default;

	constexpr explicit FLoreRepositoryVerifyFragmentMatchEventDataView(
		const lore_repository_verify_fragment_match_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The slot the copy was found in. */
	uint32 GetSlot() const { return Payload ? Payload->slot : 0u; }

	/** Where within that slot. */
	uint32 GetIndex() const { return Payload ? Payload->index : 0u; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** Assembled from the two halves Lore reports the address in. */
	FLoreAddress GetAddress() const
	{
		return Payload
			? FLoreAddress(
				FLoreHash(TConstArrayView<uint8>(Payload->address_hash.data, FLoreHash::NumBytes)),
				FLoreContext(TConstArrayView<uint8>(Payload->address_context.data, FLoreContext::NumBytes)))
			: FLoreAddress();
	}

	uint32 GetFlags() const { return Payload ? Payload->flags : 0u; }

	/** Stored size of the payload in bytes. */
	uint32 GetSizePayload() const { return Payload ? Payload->size_payload : 0u; }

	/** Size of the content in bytes. */
	uint64 GetSizeContent() const { return Payload ? Payload->size_content : 0ull; }

	uint32 GetPackOffset() const { return Payload ? Payload->pack_offset : 0u; }

	uint32 GetPackFile() const { return Payload ? Payload->pack_file : 0u; }

	/** When the fragment was last accessed, in seconds since the Unix epoch. */
	uint64 GetLastAccess() const { return Payload ? Payload->last_access : 0ull; }

private:
	const lore_repository_verify_fragment_match_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the stored copies a fragment verification found.
 *
 * The lifetime rule extends to the elements: indexing or iterating hands back views into the very
 * same buffer, so they die with the event that carried it.
 */
class FLoreRepositoryVerifyFragmentMatchEventDataArrayView
{
public:
	/** Yields the element view by value; there is no element object to hand back a reference to. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const lore_repository_verify_fragment_match_event_data_t* InElement)
			: Element(InElement)
		{
		}

		FLoreRepositoryVerifyFragmentMatchEventDataView operator*() const
		{
			return FLoreRepositoryVerifyFragmentMatchEventDataView(*Element);
		}

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const lore_repository_verify_fragment_match_event_data_t* Element;
	};

	constexpr FLoreRepositoryVerifyFragmentMatchEventDataArrayView() = default;

	constexpr explicit FLoreRepositoryVerifyFragmentMatchEventDataArrayView(
		const lore_repository_verify_fragment_match_event_data_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape, because the count drives the
	 * pointer arithmetic here and so has to agree with IsEmpty().
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	FLoreRepositoryVerifyFragmentMatchEventDataView operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return FLoreRepositoryVerifyFragmentMatchEventDataView(Data.ptr[Index]);
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

private:
	lore_repository_verify_fragment_match_event_data_array_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT event:
 * what verifying one fragment in the local store turned up, including every stored copy of it.
 */
class FLoreRepositoryVerifyFragmentEventDataView
{
public:
	constexpr FLoreRepositoryVerifyFragmentEventDataView() = default;

	constexpr explicit FLoreRepositoryVerifyFragmentEventDataView(
		const lore_repository_verify_fragment_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint32 GetGroupIndex() const { return Payload ? Payload->group_index : 0u; }

	uint32 GetBucketIndex() const { return Payload ? Payload->bucket_index : 0u; }

	/** The index file examined for the fragment. */
	FLoreStringView GetIndexPath() const
	{
		return Payload ? FLoreStringView(Payload->index_path) : FLoreStringView();
	}

	uint32 GetEntryCount() const { return Payload ? Payload->entry_count : 0u; }

	uint32 GetPackfileEntryCount() const { return Payload ? Payload->packfile_entry_count : 0u; }

	uint32 GetMatchCount() const { return Payload ? Payload->match_count : 0u; }

	FLoreRepositoryVerifyFragmentMatchEventDataArrayView GetMatches() const
	{
		return Payload
			? FLoreRepositoryVerifyFragmentMatchEventDataArrayView(Payload->matches)
			: FLoreRepositoryVerifyFragmentMatchEventDataArrayView();
	}

	/** What went wrong. Empty when nothing did. */
	FLoreStringView GetError() const
	{
		return Payload ? FLoreStringView(Payload->error) : FLoreStringView();
	}

private:
	const lore_repository_verify_fragment_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT_REMOTE
 * event: what checking one fragment against the remote store turned up.
 */
class FLoreRepositoryVerifyFragmentRemoteEventDataView
{
public:
	constexpr FLoreRepositoryVerifyFragmentRemoteEventDataView() = default;

	constexpr explicit FLoreRepositoryVerifyFragmentRemoteEventDataView(
		const lore_repository_verify_fragment_remote_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Assembled from the two halves Lore reports the address in. */
	FLoreAddress GetAddress() const
	{
		return Payload
			? FLoreAddress(
				FLoreHash(TConstArrayView<uint8>(Payload->address_hash.data, FLoreHash::NumBytes)),
				FLoreContext(TConstArrayView<uint8>(Payload->address_context.data, FLoreContext::NumBytes)))
			: FLoreAddress();
	}

	bool IsCorrupted() const { return Payload && Payload->corrupted != 0; }

	bool IsHealed() const { return Payload && Payload->healed != 0; }

	/** What went wrong. Empty when nothing did. */
	FLoreStringView GetError() const
	{
		return Payload ? FLoreStringView(Payload->error) : FLoreStringView();
	}

private:
	const lore_repository_verify_fragment_remote_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_VERIFY_STATE_BEGIN
 * event, which marks the start of a verification and carries nothing else.
 */
class FLoreRepositoryVerifyStateBeginEventDataView
{
public:
	constexpr FLoreRepositoryVerifyStateBeginEventDataView() = default;

	constexpr explicit FLoreRepositoryVerifyStateBeginEventDataView(
		const lore_repository_verify_state_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_repository_verify_state_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REPOSITORY_VERIFY_STATE_END event,
 * which Lore emits once a verification finishes, whether or not it found anything wrong.
 */
class FLoreRepositoryVerifyStateEndEventDataView
{
public:
	constexpr FLoreRepositoryVerifyStateEndEventDataView() = default;

	constexpr explicit FLoreRepositoryVerifyStateEndEventDataView(
		const lore_repository_verify_state_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The staged state left behind by healing. Zero when nothing was healed. */
	FLoreHash GetHealedStagedState() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->healed_staged_state.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_repository_verify_state_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_SYNC_FILE event: one file
 * a sync changed, of which Lore emits one per file.
 */
class FLoreRevisionSyncFileEventDataView
{
public:
	constexpr FLoreRevisionSyncFileEventDataView() = default;

	constexpr explicit FLoreRevisionSyncFileEventDataView(
		const lore_revision_sync_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	/** Whether the entry is a file rather than a directory. */
	bool IsFile() const { return Payload && Payload->flag_file != 0; }

private:
	const lore_revision_sync_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_SYNC_PROGRESS event, which
 * Lore emits periodically while a sync updates the working files.
 */
class FLoreRevisionSyncProgressEventDataView
{
public:
	constexpr FLoreRevisionSyncProgressEventDataView() = default;

	constexpr explicit FLoreRevisionSyncProgressEventDataView(
		const lore_revision_sync_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFileUpdate() const { return Payload ? StaticCast<uint64>(Payload->file_update) : 0ull; }

	/** Only the total once discovery has finished. */
	uint64 GetFileUpdateTotal() const
	{
		return Payload ? StaticCast<uint64>(Payload->file_update_total) : 0ull;
	}

	uint64 GetFileDelete() const { return Payload ? StaticCast<uint64>(Payload->file_delete) : 0ull; }

	/** Only the total once discovery has finished. */
	uint64 GetFileDeleteTotal() const
	{
		return Payload ? StaticCast<uint64>(Payload->file_delete_total) : 0ull;
	}

	uint64 GetFileAutomerge() const
	{
		return Payload ? StaticCast<uint64>(Payload->file_automerge) : 0ull;
	}

	uint64 GetFileConflict() const
	{
		return Payload ? StaticCast<uint64>(Payload->file_conflict) : 0ull;
	}

	uint64 GetBytesUpdate() const { return Payload ? Payload->bytes_update : 0ull; }

	uint64 GetBytesUpdateTotal() const { return Payload ? Payload->bytes_update_total : 0ull; }

	/** Whether discovery of the work to do has finished, and so whether the totals are final. */
	bool IsDiscoveryComplete() const { return Payload && Payload->discovery_complete != 0; }

private:
	const lore_revision_sync_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_SYNC_REVISION event: the
 * revision a sync ended up at.
 */
class FLoreRevisionSyncRevisionEventDataView
{
public:
	constexpr FLoreRevisionSyncRevisionEventDataView() = default;

	constexpr explicit FLoreRevisionSyncRevisionEventDataView(
		const lore_revision_sync_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Zero when the sync produced a merge rather than landing on a numbered revision. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	/** Whether the sync left a staged merge revision behind. */
	bool IsMerge() const { return Payload && Payload->flag_merge != 0; }

	/** Whether that staged merge has conflicts in it. */
	bool IsConflict() const { return Payload && Payload->flag_conflict != 0; }

private:
	const lore_revision_sync_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_SYNC_TARGET event: the
 * revisions a sync resolved to, emitted once it knows where it is going.
 */
class FLoreRevisionSyncTargetEventDataView
{
public:
	constexpr FLoreRevisionSyncTargetEventDataView() = default;

	constexpr explicit FLoreRevisionSyncTargetEventDataView(
		const lore_revision_sync_target_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetRemote() const
	{
		return Payload ? FLoreStringView(Payload->remote) : FLoreStringView();
	}

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetBranchName() const
	{
		return Payload ? FLoreStringView(Payload->branch_name) : FLoreStringView();
	}

	/** Where the sync starts from. */
	FLoreHash GetSourceRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->source_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint64 GetSourceRevisionNumber() const { return Payload ? Payload->source_revision_number : 0ull; }

	/** Where the sync is headed. */
	FLoreHash GetTargetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->target_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	uint64 GetTargetRevisionNumber() const { return Payload ? Payload->target_revision_number : 0ull; }

	/** Whether the target is the branch's latest revision. */
	bool IsLatest() const { return Payload && Payload->is_latest != 0; }

	/** Whether the target came from local revision history rather than the remote. */
	bool IsLocal() const { return Payload && Payload->local != 0; }

	/** Whether a remote is configured for the repository. */
	bool IsRemoteAvailable() const { return Payload && Payload->remote_available != 0; }

	/**
	 * Whether the remote branch query gave an authoritative answer, meaning the identity is
	 * authorized to access the repository.
	 */
	bool IsRemoteAuthorized() const { return Payload && Payload->remote_authorized != 0; }

private:
	const lore_revision_sync_target_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_CREATE event: the branch that
 * was created and the revision it starts at.
 */
class FLoreBranchCreateEventDataView
{
public:
	constexpr FLoreBranchCreateEventDataView() = default;

	constexpr explicit FLoreBranchCreateEventDataView(const lore_branch_create_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	/** The revision the new branch points at. */
	FLoreHash GetLatest() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->latest.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Whether creating the branch also produced a new commit. */
	bool IsCommit() const { return Payload && Payload->is_commit != 0; }

private:
	const lore_branch_create_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LAYER_ADD event: the layer that
 * was added.
 */
class FLoreLayerAddEventDataView
{
public:
	constexpr FLoreLayerAddEventDataView() = default;

	constexpr explicit FLoreLayerAddEventDataView(const lore_layer_add_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Path in the outer repository where the layer is placed. */
	FLoreStringView GetTargetPath() const
	{
		return Payload ? FLoreStringView(Payload->target_path) : FLoreStringView();
	}

	/** The repository the layer comes from. */
	FLoreRepositoryId GetSourceRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->source_repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** Path inside the source repository where the layer starts. */
	FLoreStringView GetSourcePath() const
	{
		return Payload ? FLoreStringView(Payload->source_path) : FLoreStringView();
	}

	/** Metadata used to match revisions between the repositories. */
	FLoreStringView GetMetadata() const
	{
		return Payload ? FLoreStringView(Payload->metadata) : FLoreStringView();
	}

	/** Revision of the source repository. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_layer_add_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LAYER_ENTRY event: one layer
 * configured in the repository, of which Lore emits one per layer.
 */
class FLoreLayerEntryEventDataView
{
public:
	constexpr FLoreLayerEntryEventDataView() = default;

	constexpr explicit FLoreLayerEntryEventDataView(const lore_layer_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Path in the outer repository where the layer is placed. */
	FLoreStringView GetTargetPath() const
	{
		return Payload ? FLoreStringView(Payload->target_path) : FLoreStringView();
	}

	/** The repository the layer comes from. */
	FLoreRepositoryId GetSourceRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->source_repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** Path inside the source repository where the layer starts. */
	FLoreStringView GetSourcePath() const
	{
		return Payload ? FLoreStringView(Payload->source_path) : FLoreStringView();
	}

	/** Metadata used to match revisions between the repositories. */
	FLoreStringView GetMetadata() const
	{
		return Payload ? FLoreStringView(Payload->metadata) : FLoreStringView();
	}

	/** Revision of the source repository. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_layer_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LAYER_REMOVE event: the layer that
 * was removed, and what removing it touched.
 */
class FLoreLayerRemoveEventDataView
{
public:
	constexpr FLoreLayerRemoveEventDataView() = default;

	constexpr explicit FLoreLayerRemoveEventDataView(const lore_layer_remove_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Path in the outer repository where the layer was placed. */
	FLoreStringView GetTargetPath() const
	{
		return Payload ? FLoreStringView(Payload->target_path) : FLoreStringView();
	}

	/** The repository the layer came from. */
	FLoreRepositoryId GetSourceRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->source_repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** Path inside the source repository where the layer started. */
	FLoreStringView GetSourcePath() const
	{
		return Payload ? FLoreStringView(Payload->source_path) : FLoreStringView();
	}

	/** Revision of the source repository. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Whether removal was forced. */
	bool IsForced() const { return Payload && Payload->forced != 0; }

	/** Whether the layer files were purged from disk. */
	bool IsPurged() const { return Payload && Payload->purged != 0; }

	/** How many files were removed. */
	uint64 GetFileCount() const { return Payload ? Payload->file_count : 0ull; }

	/** How many directories were removed. */
	uint64 GetDirectoryCount() const { return Payload ? Payload->directory_count : 0ull; }

	/** How many modified files were encountered. */
	uint64 GetModifiedCount() const { return Payload ? Payload->modified_count : 0ull; }

private:
	const lore_layer_remove_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LAYER_STAGED_ENTRY event: one layer
 * that has staged changes, of which Lore emits one per layer.
 */
class FLoreLayerStagedEntryEventDataView
{
public:
	constexpr FLoreLayerStagedEntryEventDataView() = default;

	constexpr explicit FLoreLayerStagedEntryEventDataView(
		const lore_layer_staged_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Path in the outer repository where the layer is placed. */
	FLoreStringView GetTargetPath() const
	{
		return Payload ? FLoreStringView(Payload->target_path) : FLoreStringView();
	}

	/** The repository the layer comes from. */
	FLoreRepositoryId GetSourceRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->source_repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** How many files are staged inside the layer. */
	uint64 GetStagedFileCount() const { return Payload ? Payload->staged_file_count : 0ull; }

private:
	const lore_layer_staged_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LINK_BRANCH_CREATE event: how one
 * link's branch was resolved in the linked repository, of which Lore emits one per link.
 */
class FLoreLinkBranchCreateEventDataView
{
public:
	constexpr FLoreLinkBranchCreateEventDataView() = default;

	constexpr explicit FLoreLinkBranchCreateEventDataView(
		const lore_link_branch_create_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/**
	 * The link's path within the parent repository.
	 *
	 * A repository can be linked at more than one path, so identifying the link takes this together
	 * with GetLinkRepository().
	 */
	FLoreStringView GetLinkPath() const
	{
		return Payload ? FLoreStringView(Payload->link_path) : FLoreStringView();
	}

	/** The repository the link points to. */
	FLoreRepositoryId GetLinkRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->link_repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The branch in the linked repository. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The latest revision on that branch. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Whether a branch with this identifier was already there and was reused rather than created. */
	bool IsReused() const { return Payload && Payload->reused != 0; }

private:
	const lore_link_branch_create_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LINK_CHANGE event: a change applied
 * to one link.
 */
class FLoreLinkChangeEventDataView
{
public:
	constexpr FLoreLinkChangeEventDataView() = default;

	constexpr explicit FLoreLinkChangeEventDataView(const lore_link_change_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The link's path within the parent repository. */
	FLoreStringView GetLinkPath() const
	{
		return Payload ? FLoreStringView(Payload->link_path) : FLoreStringView();
	}

	/** The repository the link points to. */
	FLoreRepositoryId GetLinkRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->link_repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The branch the link is pinned to. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The revision the link is pinned to. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The kind of change applied to the link. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

private:
	const lore_link_change_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LINK_ENTRY event: one link in a
 * repository, of which Lore emits one per link.
 *
 * Carries the branch identifier rather than its name, so listing links costs no branch metadata
 * reads; a caller that wants the name resolves it.
 */
class FLoreLinkEntryEventDataView
{
public:
	constexpr FLoreLinkEntryEventDataView() = default;

	constexpr explicit FLoreLinkEntryEventDataView(const lore_link_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The repository the link points to. */
	FLoreRepositoryId GetLink() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->link.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The link node in the parent repository. */
	uint32 GetLinkNode() const { return Payload ? Payload->link_node : 0u; }

	/** The link's path within the parent repository. */
	FLoreStringView GetLinkPath() const
	{
		return Payload ? FLoreStringView(Payload->link_path) : FLoreStringView();
	}

	/** The source node in the linked repository. */
	uint32 GetSourceNode() const { return Payload ? Payload->source_node : 0u; }

	/** The source's path within the linked repository. */
	FLoreStringView GetSourcePath() const
	{
		return Payload ? FLoreStringView(Payload->source_path) : FLoreStringView();
	}

	/** The branch the link is pinned to. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/**
	 * Whether the link follows its parent's branch instead of being pinned to an explicit one, in
	 * which case GetBranch() is the branch it resolved to.
	 */
	bool IsTracking() const { return Payload && Payload->tracking != 0; }

	/** The revision the link is pinned to. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The link flags, as Lore gives them. */
	uint32 GetFlags() const { return Payload ? Payload->flags : 0u; }

private:
	const lore_link_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LINK_INFO event: everything
 * LinkEntry reports about one link, plus the state only `link info` gathers.
 */
class FLoreLinkInfoEventDataView
{
public:
	constexpr FLoreLinkInfoEventDataView() = default;

	constexpr explicit FLoreLinkInfoEventDataView(const lore_link_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The link as LinkEntry reports it. */
	FLoreLinkEntryEventDataView GetEntry() const
	{
		return Payload ? FLoreLinkEntryEventDataView(Payload->entry) : FLoreLinkEntryEventDataView();
	}

	/** The remote latest revision of the pinned branch. Zero when the remote was not consulted. */
	FLoreHash GetRemoteRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->remote_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The staged change to the link itself. A falsy view answers no staged change. */
	lore_link_staged_state_t GetStagedState() const
	{
		return Payload ? Payload->staged_state : LORE_LINK_STAGED_STATE_NONE;
	}

	/** How many files are staged inside the linked repository. */
	uint64 GetStagedFileCount() const { return Payload ? Payload->staged_file_count : 0ull; }

private:
	const lore_link_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_LINK_STAGED_ENTRY event: one link
 * that has staged changes, of which Lore emits one per link.
 */
class FLoreLinkStagedEntryEventDataView
{
public:
	constexpr FLoreLinkStagedEntryEventDataView() = default;

	constexpr explicit FLoreLinkStagedEntryEventDataView(
		const lore_link_staged_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The link's path within the parent repository. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The repository the link points to. */
	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** How many files are staged inside the link. */
	uint64 GetStagedFileCount() const { return Payload ? Payload->staged_file_count : 0ull; }

private:
	const lore_link_staged_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_INFO event: everything Lore
 * records about one branch.
 */
class FLoreBranchInfoEventDataView
{
public:
	constexpr FLoreBranchInfoEventDataView() = default;

	constexpr explicit FLoreBranchInfoEventDataView(const lore_branch_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetId() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->id.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	FLoreStringView GetCategory() const
	{
		return Payload ? FLoreStringView(Payload->category) : FLoreStringView();
	}

	/** Latest revision known locally for the branch. */
	FLoreHash GetLatest() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->latest.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Latest revision known on the remote for the branch. */
	FLoreHash GetLatestRemote() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->latest_remote.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreBranchId GetParent() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->parent.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The revision on the parent branch this branch was created at. */
	FLoreHash GetBranchPoint() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->branch_point.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The user who created the branch. */
	FLoreStringView GetCreator() const
	{
		return Payload ? FLoreStringView(Payload->creator) : FLoreStringView();
	}

	/** When the branch was created, in Lore's own units. */
	uint64 GetCreated() const { return Payload ? Payload->created : 0ull; }

	/** The stack of branch points the branch was created from. */
	FLoreBranchPointArrayView GetStack() const
	{
		return Payload ? FLoreBranchPointArrayView(Payload->stack) : FLoreBranchPointArrayView();
	}

	bool IsArchived() const { return Payload && Payload->archived != 0; }

private:
	const lore_branch_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_BEGIN event, which marks
 * the start of a branch diff: the two branch tips being compared, and the common base between them.
 */
class FLoreBranchDiffBeginEventDataView
{
public:
	constexpr FLoreBranchDiffBeginEventDataView() = default;

	constexpr explicit FLoreBranchDiffBeginEventDataView(
		const lore_branch_diff_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetSourceBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->source_branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetSourceBranchName() const
	{
		return Payload ? FLoreStringView(Payload->source_branch_name) : FLoreStringView();
	}

	/** The source branch tip the diff is taken from. */
	FLoreHash GetSourceRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->source_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreBranchId GetTargetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->target_branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetTargetBranchName() const
	{
		return Payload ? FLoreStringView(Payload->target_branch_name) : FLoreStringView();
	}

	/** The target branch tip the diff is taken against. */
	FLoreHash GetTargetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->target_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The common ancestor of the two tips, which the per-change actions are relative to. */
	FLoreHash GetBaseRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->base_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_diff_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_CHANGE_BEGIN event: how
 * many changes the diff found, emitted once before the per-change events stream.
 */
class FLoreBranchDiffChangeBeginEventDataView
{
public:
	constexpr FLoreBranchDiffChangeBeginEventDataView() = default;

	constexpr explicit FLoreBranchDiffChangeBeginEventDataView(
		const lore_branch_diff_change_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_BRANCH_DIFF_CHANGE events follow this one. */
	uint64 GetChangesCount() const
	{
		return Payload ? StaticCast<uint64>(Payload->changes_count) : 0ull;
	}

private:
	const lore_branch_diff_change_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_CHANGE event: one node
 * the diff found changed, of which Lore emits one per change.
 */
class FLoreBranchDiffChangeEventDataView
{
public:
	constexpr FLoreBranchDiffChangeEventDataView() = default;

	constexpr explicit FLoreBranchDiffChangeEventDataView(
		const lore_branch_diff_change_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchDiffNodeView GetChange() const
	{
		return Payload ? FLoreBranchDiffNodeView(Payload->change) : FLoreBranchDiffNodeView();
	}

private:
	const lore_branch_diff_change_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_CHANGE_END event, which
 * marks the end of the diff's changes and carries nothing else.
 */
class FLoreBranchDiffChangeEndEventDataView
{
public:
	constexpr FLoreBranchDiffChangeEndEventDataView() = default;

	constexpr explicit FLoreBranchDiffChangeEndEventDataView(
		const lore_branch_diff_change_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_branch_diff_change_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_CONFLICT_BEGIN event: how
 * many conflicts the diff found, emitted once before the per-conflict events stream.
 */
class FLoreBranchDiffConflictBeginEventDataView
{
public:
	constexpr FLoreBranchDiffConflictBeginEventDataView() = default;

	constexpr explicit FLoreBranchDiffConflictBeginEventDataView(
		const lore_branch_diff_conflict_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_BRANCH_DIFF_CONFLICT events follow this one. */
	uint64 GetConflictsCount() const
	{
		return Payload ? StaticCast<uint64>(Payload->conflicts_count) : 0ull;
	}

private:
	const lore_branch_diff_conflict_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_CONFLICT event: one
 * conflict as the change on each side of it, of which Lore emits one per conflict.
 */
class FLoreBranchDiffConflictEventDataView
{
public:
	constexpr FLoreBranchDiffConflictEventDataView() = default;

	constexpr explicit FLoreBranchDiffConflictEventDataView(
		const lore_branch_diff_conflict_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The change on the source side. */
	FLoreBranchDiffNodeView GetSourceChange() const
	{
		return Payload ? FLoreBranchDiffNodeView(Payload->source_change) : FLoreBranchDiffNodeView();
	}

	/** The change on the target side. */
	FLoreBranchDiffNodeView GetTargetChange() const
	{
		return Payload ? FLoreBranchDiffNodeView(Payload->target_change) : FLoreBranchDiffNodeView();
	}

private:
	const lore_branch_diff_conflict_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_CONFLICT_END event, which
 * marks the end of the diff's conflicts and carries nothing else.
 */
class FLoreBranchDiffConflictEndEventDataView
{
public:
	constexpr FLoreBranchDiffConflictEndEventDataView() = default;

	constexpr explicit FLoreBranchDiffConflictEndEventDataView(
		const lore_branch_diff_conflict_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_branch_diff_conflict_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_DIFF_END event, which marks
 * the end of a branch diff and carries nothing else.
 */
class FLoreBranchDiffEndEventDataView
{
public:
	constexpr FLoreBranchDiffEndEventDataView() = default;

	constexpr explicit FLoreBranchDiffEndEventDataView(const lore_branch_diff_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_branch_diff_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_LIST_BEGIN event: where the
 * listed branches come from, emitted once before the per-branch events stream.
 */
class FLoreBranchListBeginEventDataView
{
public:
	constexpr FLoreBranchListBeginEventDataView() = default;

	constexpr explicit FLoreBranchListBeginEventDataView(
		const lore_branch_list_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Where the listed branches come from. A falsy view answers the local location. */
	lore_branch_location_t GetLocation() const
	{
		return Payload ? Payload->location : LORE_BRANCH_LOCATION_LOCAL;
	}

private:
	const lore_branch_list_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_LIST_ENTRY event: one branch
 * in a listing, of which Lore emits one per branch.
 */
class FLoreBranchListEntryEventDataView
{
public:
	constexpr FLoreBranchListEntryEventDataView() = default;

	constexpr explicit FLoreBranchListEntryEventDataView(
		const lore_branch_list_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Where this branch comes from. A falsy view answers the local location. */
	lore_branch_location_t GetLocation() const
	{
		return Payload ? Payload->location : LORE_BRANCH_LOCATION_LOCAL;
	}

	FLoreBranchId GetId() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->id.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	FLoreStringView GetCategory() const
	{
		return Payload ? FLoreStringView(Payload->category) : FLoreStringView();
	}

	/** The latest revision the branch points at. */
	FLoreHash GetLatest() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->latest.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The stack of branch points the branch was created from. */
	FLoreBranchPointArrayView GetStack() const
	{
		return Payload ? FLoreBranchPointArrayView(Payload->stack) : FLoreBranchPointArrayView();
	}

	/** The user who created the branch. */
	FLoreStringView GetCreator() const
	{
		return Payload ? FLoreStringView(Payload->creator) : FLoreStringView();
	}

	/** When the branch was created, in Lore's own units. */
	uint64 GetCreated() const { return Payload ? Payload->created : 0ull; }

	/** Whether this branch is the one currently checked out. */
	bool IsCurrent() const { return Payload && Payload->is_current != 0; }

	bool IsArchived() const { return Payload && Payload->archived != 0; }

private:
	const lore_branch_list_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_LIST_END event: how many
 * branches were listed, emitted once the per-branch events have stopped.
 */
class FLoreBranchListEndEventDataView
{
public:
	constexpr FLoreBranchListEndEventDataView() = default;

	constexpr explicit FLoreBranchListEndEventDataView(const lore_branch_list_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Where the listed branches came from. A falsy view answers the local location. */
	lore_branch_location_t GetLocation() const
	{
		return Payload ? Payload->location : LORE_BRANCH_LOCATION_LOCAL;
	}

	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

private:
	const lore_branch_list_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_LATEST_LIST_ENTRY event: one
 * revision a branch's LATEST has held, of which Lore emits one per entry, most recent first.
 */
class FLoreBranchLatestListEntryEventDataView
{
public:
	constexpr FLoreBranchLatestListEntryEventDataView() = default;

	constexpr explicit FLoreBranchLatestListEntryEventDataView(
		const lore_branch_latest_list_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_latest_list_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PROTECT event: the branch that
 * was protected.
 */
class FLoreBranchProtectEventDataView
{
public:
	constexpr FLoreBranchProtectEventDataView() = default;

	constexpr explicit FLoreBranchProtectEventDataView(const lore_branch_protect_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

private:
	const lore_branch_protect_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_UNPROTECT event: the branch
 * that was unprotected.
 */
class FLoreBranchUnprotectEventDataView
{
public:
	constexpr FLoreBranchUnprotectEventDataView() = default;

	constexpr explicit FLoreBranchUnprotectEventDataView(
		const lore_branch_unprotect_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

private:
	const lore_branch_unprotect_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_ARCHIVE event: the branch that
 * was archived.
 */
class FLoreBranchArchiveEventDataView
{
public:
	constexpr FLoreBranchArchiveEventDataView() = default;

	constexpr explicit FLoreBranchArchiveEventDataView(const lore_branch_archive_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

private:
	const lore_branch_archive_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_RESET event: the branch that
 * was reset and the revision it was reset to.
 */
class FLoreBranchResetEventDataView
{
public:
	constexpr FLoreBranchResetEventDataView() = default;

	constexpr explicit FLoreBranchResetEventDataView(const lore_branch_reset_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetId() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->id.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_reset_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_SWITCH_BEGIN event: the branch
 * being switched to, emitted once before the switch starts.
 */
class FLoreBranchSwitchBeginEventDataView
{
public:
	constexpr FLoreBranchSwitchBeginEventDataView() = default;

	constexpr explicit FLoreBranchSwitchBeginEventDataView(
		const lore_branch_switch_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchSwitchDataView GetBranch() const
	{
		return Payload ? FLoreBranchSwitchDataView(Payload->branch) : FLoreBranchSwitchDataView();
	}

private:
	const lore_branch_switch_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_SWITCH_END event: the branch
 * that was switched to, emitted once the switch is done.
 */
class FLoreBranchSwitchEndEventDataView
{
public:
	constexpr FLoreBranchSwitchEndEventDataView() = default;

	constexpr explicit FLoreBranchSwitchEndEventDataView(
		const lore_branch_switch_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchSwitchDataView GetBranch() const
	{
		return Payload ? FLoreBranchSwitchDataView(Payload->branch) : FLoreBranchSwitchDataView();
	}

private:
	const lore_branch_switch_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MULTIPLE_INSTANCE event: a
 * warning that other local instances have the same branch checked out.
 *
 * The instance id and path arrays are parallel, one entry per other instance.
 */
class FLoreBranchMultipleInstanceEventDataView
{
public:
	constexpr FLoreBranchMultipleInstanceEventDataView() = default;

	constexpr explicit FLoreBranchMultipleInstanceEventDataView(
		const lore_branch_multiple_instance_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The branch checked out by more than one instance. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreInstanceIdArrayView GetInstanceIds() const
	{
		return Payload ? FLoreInstanceIdArrayView(Payload->instance_ids) : FLoreInstanceIdArrayView();
	}

	FLoreStringArrayView GetInstancePaths() const
	{
		return Payload ? FLoreStringArrayView(Payload->instance_paths) : FLoreStringArrayView();
	}

private:
	const lore_branch_multiple_instance_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESOLVE event: what a
 * revision is being resolved from, and which side it is resolved against.
 */
class FLoreRevisionResolveEventDataView
{
public:
	constexpr FLoreRevisionResolveEventDataView() = default;

	constexpr explicit FLoreRevisionResolveEventDataView(
		const lore_revision_resolve_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The branch the resolution is done on. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** Which of GetRevisionNumber() and GetRevision() names the revision. LATEST on a falsy view. */
	lore_revision_resolve_target_t GetTarget() const
	{
		return Payload ? Payload->target : LORE_REVISION_RESOLVE_TARGET_LATEST;
	}

	/** The revision number being resolved. Zero unless the target is a revision number. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	/** The revision hash being resolved. Zero unless the target is a hash signature. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Whether remote data is being resolved against. */
	bool IsRemote() const { return Payload && Payload->remote != 0; }

	/** Whether local data is being resolved against. */
	bool IsLocal() const { return Payload && Payload->local != 0; }

private:
	const lore_revision_resolve_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH event: what a push is
 * about to move, and how far the two ends are apart.
 */
class FLoreBranchPushEventDataView
{
public:
	constexpr FLoreBranchPushEventDataView() = default;

	constexpr explicit FLoreBranchPushEventDataView(const lore_branch_push_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The remote being pushed to. */
	FLoreStringView GetRemote() const
	{
		return Payload ? FLoreStringView(Payload->remote) : FLoreStringView();
	}

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetBranchName() const
	{
		return Payload ? FLoreStringView(Payload->branch_name) : FLoreStringView();
	}

	/** The branch's latest revision on the remote. */
	FLoreHash GetRemoteRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->remote_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The branch's latest revision in the local repository. */
	FLoreHash GetLocalRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->local_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** How many revisions the remote has that are missing locally. */
	uint64 GetRemoteHistory() const { return Payload ? Payload->remote_history : 0ull; }

	/** How many local revisions there are to push. */
	uint64 GetLocalHistory() const { return Payload ? Payload->local_history : 0ull; }

	/** Whether the local revision is already on the remote, leaving the push nothing to move. */
	bool IsAlreadyPushed() const { return Payload && Payload->flag_already_pushed != 0; }

	/** Whether the branch is the repository's default branch. */
	bool IsDefault() const { return Payload && Payload->flag_default != 0; }

	/** Whether the repository is a linked repository. */
	bool IsLink() const { return Payload && Payload->flag_link != 0; }

	/** Whether the repository is a layer. */
	bool IsLayer() const { return Payload && Payload->flag_layer != 0; }

private:
	const lore_branch_push_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_BRANCH_CREATE_BEGIN
 * event: the branch the push is creating on the remote, emitted once before it is created.
 */
class FLoreBranchPushBranchCreateBeginEventDataView
{
public:
	constexpr FLoreBranchPushBranchCreateBeginEventDataView() = default;

	constexpr explicit FLoreBranchPushBranchCreateBeginEventDataView(
		const lore_branch_push_branch_create_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The repository the branch is created in. */
	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The local revision the branch starts from. */
	FLoreHash GetLocalRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->local_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_push_branch_create_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_BRANCH_CREATE_END event:
 * the revision the new remote branch points at, emitted once it has been created.
 */
class FLoreBranchPushBranchCreateEndEventDataView
{
public:
	constexpr FLoreBranchPushBranchCreateEndEventDataView() = default;

	constexpr explicit FLoreBranchPushBranchCreateEndEventDataView(
		const lore_branch_push_branch_create_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRemoteRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->remote_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_push_branch_create_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_REVISION_UPDATE_BEGIN
 * event: the revision whose parent the push is rewriting, emitted once before the rewrite.
 */
class FLoreBranchPushRevisionUpdateBeginEventDataView
{
public:
	constexpr FLoreBranchPushRevisionUpdateBeginEventDataView() = default;

	constexpr explicit FLoreBranchPushRevisionUpdateBeginEventDataView(
		const lore_branch_push_revision_update_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreHash GetOldParent() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->old_parent.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreHash GetNewParent() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->new_parent.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_push_revision_update_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_REVISION_UPDATE_END
 * event: the revision whose parent the push rewrote, emitted once the rewrite is done.
 */
class FLoreBranchPushRevisionUpdateEndEventDataView
{
public:
	constexpr FLoreBranchPushRevisionUpdateEndEventDataView() = default;

	constexpr explicit FLoreBranchPushRevisionUpdateEndEventDataView(
		const lore_branch_push_revision_update_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_push_revision_update_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_FRAGMENT_BEGIN event: how
 * much fragment data the push has to transfer, emitted once before the transfer starts.
 */
class FLoreBranchPushFragmentBeginEventDataView
{
public:
	constexpr FLoreBranchPushFragmentBeginEventDataView() = default;

	constexpr explicit FLoreBranchPushFragmentBeginEventDataView(
		const lore_branch_push_fragment_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFragments() const { return Payload ? Payload->fragments : 0ull; }

	uint64 GetBytesTotal() const { return Payload ? Payload->bytes_total : 0ull; }

private:
	const lore_branch_push_fragment_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_FRAGMENT_PROGRESS event,
 * which Lore emits periodically while the push transfers fragments.
 */
class FLoreBranchPushFragmentProgressEventDataView
{
public:
	constexpr FLoreBranchPushFragmentProgressEventDataView() = default;

	constexpr explicit FLoreBranchPushFragmentProgressEventDataView(
		const lore_branch_push_fragment_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Fragments transferred so far. */
	uint64 GetComplete() const { return Payload ? Payload->complete : 0ull; }

	/** Fragments to transfer in total. */
	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

	uint64 GetBytesTransferred() const { return Payload ? Payload->bytes_transferred : 0ull; }

	uint64 GetBytesTotal() const { return Payload ? Payload->bytes_total : 0ull; }

private:
	const lore_branch_push_fragment_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_FRAGMENT_END event: how
 * much fragment data the push transferred, emitted once the transfer is done.
 */
class FLoreBranchPushFragmentEndEventDataView
{
public:
	constexpr FLoreBranchPushFragmentEndEventDataView() = default;

	constexpr explicit FLoreBranchPushFragmentEndEventDataView(
		const lore_branch_push_fragment_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFragments() const { return Payload ? Payload->fragments : 0ull; }

	uint64 GetBytesTransferred() const { return Payload ? Payload->bytes_transferred : 0ull; }

private:
	const lore_branch_push_fragment_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_STATS event: what a push
 * cost, emitted once when the push finishes, at stats level one and above. The counts are cumulative
 * across every revision, link and layer the push registers.
 */
class FLoreBranchPushStatsEventDataView
{
public:
	constexpr FLoreBranchPushStatsEventDataView() = default;

	constexpr explicit FLoreBranchPushStatsEventDataView(
		const lore_branch_push_stats_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Fragments the peer already held, so nothing was registered for them. */
	uint64 GetDeduplicated() const { return Payload ? Payload->deduplicated : 0ull; }

	/** Fragments the peer duplicated an association for, sending no payload. */
	uint64 GetCopied() const { return Payload ? Payload->copied : 0ull; }

	/** Fragments whose payload was uploaded. */
	uint64 GetPut() const { return Payload ? Payload->put : 0ull; }

private:
	const lore_branch_push_stats_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_BEGIN
 * event: the revision being pushed and the remote branch it is headed for, emitted once before the
 * push.
 */
class FLoreBranchPushRevisionPushBeginEventDataView
{
public:
	constexpr FLoreBranchPushRevisionPushBeginEventDataView() = default;

	constexpr explicit FLoreBranchPushRevisionPushBeginEventDataView(
		const lore_branch_push_revision_push_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The branch being pushed to. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The branch's latest revision on the remote. */
	FLoreHash GetRemoteRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->remote_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The local revision being pushed. */
	FLoreHash GetLocalRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->local_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_push_revision_push_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_UPDATE
 * event: the identity the remote gave a pushed revision, in place of the one it was pushed under.
 */
class FLoreBranchPushRevisionPushUpdateEventDataView
{
public:
	constexpr FLoreBranchPushRevisionPushUpdateEventDataView() = default;

	constexpr explicit FLoreBranchPushRevisionPushUpdateEventDataView(
		const lore_branch_push_revision_push_update_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetOldRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->old_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreHash GetNewRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->new_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The new revision's sequence number, as opposed to its hash. */
	uint64 GetNewRevisionNumber() const { return Payload ? Payload->new_revision_number : 0ull; }

private:
	const lore_branch_push_revision_push_update_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_END event:
 * where the remote branch ended up, emitted once the revision has been pushed.
 */
class FLoreBranchPushRevisionPushEndEventDataView
{
public:
	constexpr FLoreBranchPushRevisionPushEndEventDataView() = default;

	constexpr explicit FLoreBranchPushRevisionPushEndEventDataView(
		const lore_branch_push_revision_push_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The branch that was pushed to. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The branch's revision on the remote before the push. */
	FLoreHash GetOldRemoteRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->old_remote_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The branch's revision on the remote after the push. */
	FLoreHash GetNewRemoteRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->new_remote_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The new remote revision's sequence number, as opposed to its hash. */
	uint64 GetNewRemoteRevisionNumber() const
	{
		return Payload ? Payload->new_remote_revision_number : 0ull;
	}

	/** What the remote had to say about the push. */
	FLoreStringView GetMessage() const
	{
		return Payload ? FLoreStringView(Payload->message) : FLoreStringView();
	}

	/** Whether the remote fast-forward merged the push rather than taking it as given. */
	bool IsFastForwardMerged() const { return Payload && Payload->fast_forward_merged != 0; }

private:
	const lore_branch_push_revision_push_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_ABORT_BEGIN event: the
 * revisions an abort moves the working state between, emitted once before it starts.
 */
class FLoreBranchMergeAbortBeginEventDataView
{
public:
	constexpr FLoreBranchMergeAbortBeginEventDataView() = default;

	constexpr explicit FLoreBranchMergeAbortBeginEventDataView(
		const lore_branch_merge_abort_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The staged revision being discarded. */
	FLoreHash GetStateStagedRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->state_staged_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision the working state returns to. */
	FLoreHash GetStateCurrentRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->state_current_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_merge_abort_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_ABORT_END event, which
 * marks the end of an abort and carries nothing else.
 */
class FLoreBranchMergeAbortEndEventDataView
{
public:
	constexpr FLoreBranchMergeAbortEndEventDataView() = default;

	constexpr explicit FLoreBranchMergeAbortEndEventDataView(
		const lore_branch_merge_abort_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_branch_merge_abort_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_CONFLICT_FILE event:
 * one file the merge left in conflict, of which Lore emits one per file.
 */
class FLoreBranchMergeConflictFileEventDataView
{
public:
	constexpr FLoreBranchMergeConflictFileEventDataView() = default;

	constexpr explicit FLoreBranchMergeConflictFileEventDataView(
		const lore_branch_merge_conflict_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_branch_merge_conflict_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_FILE_BEGIN event:
 * how much file work the merge found, emitted once before the per-file events stream.
 */
class FLoreBranchMergeIntoFileBeginEventDataView
{
public:
	constexpr FLoreBranchMergeIntoFileBeginEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoFileBeginEventDataView(
		const lore_branch_merge_into_file_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many LORE_EVENT_BRANCH_MERGE_INTO_FILE events follow this one. */
	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_branch_merge_into_file_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_FILE event: one
 * file the merge carried into the target branch, of which Lore emits one per file.
 */
class FLoreBranchMergeIntoFileEventDataView
{
public:
	constexpr FLoreBranchMergeIntoFileEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoFileEventDataView(
		const lore_branch_merge_into_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	bool IsFile() const { return Payload && Payload->is_file != 0; }

	bool IsDirectory() const { return Payload && Payload->is_directory != 0; }

	bool IsLink() const { return Payload && Payload->is_link != 0; }

private:
	const lore_branch_merge_into_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_FILE_END event:
 * how much file work the merge did, emitted once the per-file events have stopped.
 */
class FLoreBranchMergeIntoFileEndEventDataView
{
public:
	constexpr FLoreBranchMergeIntoFileEndEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoFileEndEventDataView(
		const lore_branch_merge_into_file_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_branch_merge_into_file_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_BEGIN
 * event: how many fragments the merge has to transfer, emitted once before the transfer starts.
 */
class FLoreBranchMergeIntoFragmentBeginEventDataView
{
public:
	constexpr FLoreBranchMergeIntoFragmentBeginEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoFragmentBeginEventDataView(
		const lore_branch_merge_into_fragment_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFragments() const { return Payload ? Payload->fragments : 0ull; }

private:
	const lore_branch_merge_into_fragment_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_PROGRESS
 * event, which Lore emits periodically while the merge transfers fragments.
 */
class FLoreBranchMergeIntoFragmentProgressEventDataView
{
public:
	constexpr FLoreBranchMergeIntoFragmentProgressEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoFragmentProgressEventDataView(
		const lore_branch_merge_into_fragment_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Fragments transferred so far. */
	uint64 GetComplete() const { return Payload ? Payload->complete : 0ull; }

	/** Fragments to transfer in total. */
	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

private:
	const lore_branch_merge_into_fragment_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_END
 * event: how many fragments the merge transferred, emitted once the transfer is done.
 */
class FLoreBranchMergeIntoFragmentEndEventDataView
{
public:
	constexpr FLoreBranchMergeIntoFragmentEndEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoFragmentEndEventDataView(
		const lore_branch_merge_into_fragment_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFragments() const { return Payload ? Payload->fragments : 0ull; }

private:
	const lore_branch_merge_into_fragment_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_REVISION event:
 * the revision the merge produced on the target branch.
 */
class FLoreBranchMergeIntoRevisionEventDataView
{
public:
	constexpr FLoreBranchMergeIntoRevisionEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoRevisionEventDataView(
		const lore_branch_merge_into_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

private:
	const lore_branch_merge_into_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_SYNC_BEGIN event:
 * how many revisions the merge has to apply, emitted once before it applies them.
 */
class FLoreBranchMergeIntoSyncBeginEventDataView
{
public:
	constexpr FLoreBranchMergeIntoSyncBeginEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoSyncBeginEventDataView(
		const lore_branch_merge_into_sync_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_branch_merge_into_sync_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_INTO_SYNC_END event:
 * how many revisions the merge applied, emitted once it has applied them.
 */
class FLoreBranchMergeIntoSyncEndEventDataView
{
public:
	constexpr FLoreBranchMergeIntoSyncEndEventDataView() = default;

	constexpr explicit FLoreBranchMergeIntoSyncEndEventDataView(
		const lore_branch_merge_into_sync_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_branch_merge_into_sync_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_LINK_SKIPPED event: a
 * link the merge left out.
 */
class FLoreBranchMergeLinkSkippedEventDataView
{
public:
	constexpr FLoreBranchMergeLinkSkippedEventDataView() = default;

	constexpr explicit FLoreBranchMergeLinkSkippedEventDataView(
		const lore_branch_merge_link_skipped_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The mount path of the skipped link. */
	FLoreStringView GetLinkPath() const
	{
		return Payload ? FLoreStringView(Payload->link_path) : FLoreStringView();
	}

	/** The repository of the skipped link. */
	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The reason the link was skipped, as Lore's raw code. */
	uint8 GetReason() const { return Payload ? Payload->reason : 0u; }

private:
	const lore_branch_merge_link_skipped_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_RESOLVE_FILE event: one
 * file marked resolved, of which Lore emits one per file.
 */
class FLoreBranchMergeResolveFileEventDataView
{
public:
	constexpr FLoreBranchMergeResolveFileEventDataView() = default;

	constexpr explicit FLoreBranchMergeResolveFileEventDataView(
		const lore_branch_merge_resolve_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_branch_merge_resolve_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_RESOLVE_REVISION event:
 * the staged revision left behind once the files have been marked resolved.
 */
class FLoreBranchMergeResolveRevisionEventDataView
{
public:
	constexpr FLoreBranchMergeResolveRevisionEventDataView() = default;

	constexpr explicit FLoreBranchMergeResolveRevisionEventDataView(
		const lore_branch_merge_resolve_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_merge_resolve_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_START_BEGIN event: what
 * the merge is bringing in, emitted once before the work starts.
 */
class FLoreBranchMergeStartBeginEventDataView
{
public:
	constexpr FLoreBranchMergeStartBeginEventDataView() = default;

	constexpr explicit FLoreBranchMergeStartBeginEventDataView(
		const lore_branch_merge_start_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The branch supplying the changes. */
	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

private:
	const lore_branch_merge_start_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_START_END event: what
 * the merge ended up doing, emitted once the work is done.
 */
class FLoreBranchMergeStartEndEventDataView
{
public:
	constexpr FLoreBranchMergeStartEndEventDataView() = default;

	constexpr explicit FLoreBranchMergeStartEndEventDataView(
		const lore_branch_merge_start_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The totals collected while the merge was applied. */
	FLoreRevisionSyncProgressEventDataView GetStats() const
	{
		return Payload
			? FLoreRevisionSyncProgressEventDataView(Payload->stats)
			: FLoreRevisionSyncProgressEventDataView();
	}

	/** The revision the merge produced. */
	FLoreHash GetSignature() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->signature.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Whether the merge left file conflicts behind, which is what holds back the auto commit. */
	bool HasConflicts() const { return Payload && Payload->has_conflicts != 0; }

private:
	const lore_branch_merge_start_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_UNRESOLVE_FILE event:
 * one file marked unresolved, of which Lore emits one per file.
 */
class FLoreBranchMergeUnresolveFileEventDataView
{
public:
	constexpr FLoreBranchMergeUnresolveFileEventDataView() = default;

	constexpr explicit FLoreBranchMergeUnresolveFileEventDataView(
		const lore_branch_merge_unresolve_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_branch_merge_unresolve_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_BRANCH_MERGE_UNRESOLVE_REVISION
 * event: the staged revision left behind once the files have been marked unresolved.
 */
class FLoreBranchMergeUnresolveRevisionEventDataView
{
public:
	constexpr FLoreBranchMergeUnresolveRevisionEventDataView() = default;

	constexpr explicit FLoreBranchMergeUnresolveRevisionEventDataView(
		const lore_branch_merge_unresolve_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_branch_merge_unresolve_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_ADD_BEGIN event:
 * how much work a dependency add is about to do, emitted once before the per-entry events stream.
 */
class FLoreFileDependencyAddBeginEventDataView
{
public:
	constexpr FLoreFileDependencyAddBeginEventDataView() = default;

	constexpr explicit FLoreFileDependencyAddBeginEventDataView(
		const lore_file_dependency_add_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The source files being processed. */
	uint64 GetPathCount() const { return Payload ? Payload->path_count : 0ull; }

	/** The dependency edges being added. */
	uint64 GetDependencyCount() const { return Payload ? Payload->dependency_count : 0ull; }

private:
	const lore_file_dependency_add_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_ADD_ENTRY event: one
 * dependency edge being added, of which Lore emits one per edge.
 */
class FLoreFileDependencyAddEntryEventDataView
{
public:
	constexpr FLoreFileDependencyAddEntryEventDataView() = default;

	constexpr explicit FLoreFileDependencyAddEntryEventDataView(
		const lore_file_dependency_add_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The source file that gains the dependency. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The file being depended on. */
	FLoreStringView GetDependency() const
	{
		return Payload ? FLoreStringView(Payload->dependency) : FLoreStringView();
	}

	FLoreStringArrayView GetTags() const
	{
		return Payload ? FLoreStringArrayView(Payload->tags) : FLoreStringArrayView();
	}

private:
	const lore_file_dependency_add_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_ADD_END event: how
 * many dependency edges the add created, emitted once the work is done.
 */
class FLoreFileDependencyAddEndEventDataView
{
public:
	constexpr FLoreFileDependencyAddEndEventDataView() = default;

	constexpr explicit FLoreFileDependencyAddEndEventDataView(
		const lore_file_dependency_add_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetAddedCount() const { return Payload ? Payload->added_count : 0ull; }

private:
	const lore_file_dependency_add_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_REMOVE_BEGIN event:
 * how much work a dependency remove is about to do, emitted once before the per-entry events stream.
 */
class FLoreFileDependencyRemoveBeginEventDataView
{
public:
	constexpr FLoreFileDependencyRemoveBeginEventDataView() = default;

	constexpr explicit FLoreFileDependencyRemoveBeginEventDataView(
		const lore_file_dependency_remove_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The source files being processed. */
	uint64 GetPathCount() const { return Payload ? Payload->path_count : 0ull; }

	/** The dependency edges being removed. */
	uint64 GetDependencyCount() const { return Payload ? Payload->dependency_count : 0ull; }

private:
	const lore_file_dependency_remove_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_REMOVE_ENTRY event:
 * one dependency edge being removed, of which Lore emits one per edge.
 */
class FLoreFileDependencyRemoveEntryEventDataView
{
public:
	constexpr FLoreFileDependencyRemoveEntryEventDataView() = default;

	constexpr explicit FLoreFileDependencyRemoveEntryEventDataView(
		const lore_file_dependency_remove_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The source file that loses the dependency. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The file that was depended on. */
	FLoreStringView GetDependency() const
	{
		return Payload ? FLoreStringView(Payload->dependency) : FLoreStringView();
	}

	FLoreStringArrayView GetTags() const
	{
		return Payload ? FLoreStringArrayView(Payload->tags) : FLoreStringArrayView();
	}

private:
	const lore_file_dependency_remove_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_REMOVE_END event: how
 * many dependency edges the remove took away, emitted once the work is done.
 */
class FLoreFileDependencyRemoveEndEventDataView
{
public:
	constexpr FLoreFileDependencyRemoveEndEventDataView() = default;

	constexpr explicit FLoreFileDependencyRemoveEndEventDataView(
		const lore_file_dependency_remove_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetRemovedCount() const { return Payload ? Payload->removed_count : 0ull; }

private:
	const lore_file_dependency_remove_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_LIST_BEGIN event: how
 * many files a dependency listing covers, emitted once before the per-file events stream.
 */
class FLoreFileDependencyListBeginEventDataView
{
public:
	constexpr FLoreFileDependencyListBeginEventDataView() = default;

	constexpr explicit FLoreFileDependencyListBeginEventDataView(
		const lore_file_dependency_list_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFileCount() const { return Payload ? Payload->file_count : 0ull; }

private:
	const lore_file_dependency_list_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_LIST_FILE event: the
 * head of one listed file's dependencies, emitted once before that file's entries stream.
 */
class FLoreFileDependencyListFileEventDataView
{
public:
	constexpr FLoreFileDependencyListFileEventDataView() = default;

	constexpr explicit FLoreFileDependencyListFileEventDataView(
		const lore_file_dependency_list_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The file whose dependencies are being listed. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** How many LORE_EVENT_FILE_DEPENDENCY_LIST_ENTRY events follow this one. */
	uint64 GetEntryCount() const { return Payload ? Payload->entry_count : 0ull; }

private:
	const lore_file_dependency_list_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_LIST_ENTRY event: one
 * dependency of the file being listed, of which Lore emits one per entry.
 */
class FLoreFileDependencyListEntryEventDataView
{
public:
	constexpr FLoreFileDependencyListEntryEventDataView() = default;

	constexpr explicit FLoreFileDependencyListEntryEventDataView(
		const lore_file_dependency_list_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The file being depended on. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	FLoreStringArrayView GetTags() const
	{
		return Payload ? FLoreStringArrayView(Payload->tags) : FLoreStringArrayView();
	}

	/** How far the listing had to walk to reach the entry. Zero for a direct dependency. */
	uint32 GetDepth() const { return Payload ? Payload->depth : 0u; }

private:
	const lore_file_dependency_list_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_LIST_FILE_END event,
 * which marks the end of one listed file's dependencies.
 */
class FLoreFileDependencyListFileEndEventDataView
{
public:
	constexpr FLoreFileDependencyListFileEndEventDataView() = default;

	constexpr explicit FLoreFileDependencyListFileEndEventDataView(
		const lore_file_dependency_list_file_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The file whose dependencies were listed. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_file_dependency_list_file_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DEPENDENCY_LIST_END event: how
 * many dependency entries the listing produced, emitted once it is done.
 */
class FLoreFileDependencyListEndEventDataView
{
public:
	constexpr FLoreFileDependencyListEndEventDataView() = default;

	constexpr explicit FLoreFileDependencyListEndEventDataView(
		const lore_file_dependency_list_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The entries across every file listed, not just the last one. */
	uint64 GetTotalEntryCount() const { return Payload ? Payload->total_entry_count : 0ull; }

private:
	const lore_file_dependency_list_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DIFF event: the change to one
 * file as diff text, of which Lore emits one per file.
 */
class FLoreFileDiffEventDataView
{
public:
	constexpr FLoreFileDiffEventDataView() = default;

	constexpr explicit FLoreFileDiffEventDataView(const lore_file_diff_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The change as unified-diff text. */
	FLoreStringView GetPatch() const
	{
		return Payload ? FLoreStringView(Payload->patch) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

private:
	const lore_file_diff_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_DUMP event: how one piece of
 * file content is held in the store.
 */
class FLoreFileDumpEventDataView
{
public:
	constexpr FLoreFileDumpEventDataView() = default;

	constexpr explicit FLoreFileDumpEventDataView(const lore_file_dump_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Storage flags recorded for the content. */
	uint32 GetFlags() const { return Payload ? Payload->flags : 0u; }

	/** Stored size of the payload in bytes. */
	uint32 GetSizePayload() const { return Payload ? Payload->size_payload : 0u; }

	/** Size of the content in bytes. */
	uint64 GetSizeContent() const { return Payload ? Payload->size_content : 0ull; }

	/** Whether a matching stored object was found, which is what makes the sizes meaningful. */
	bool HasMatch() const { return Payload && Payload->match_made != 0; }

private:
	const lore_file_dump_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_HASH event: the content hash of
 * one file, of which Lore emits one per file.
 */
class FLoreFileHashEventDataView
{
public:
	constexpr FLoreFileHashEventDataView() = default;

	constexpr explicit FLoreFileHashEventDataView(const lore_file_hash_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	FLoreHash GetHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_file_hash_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_HISTORY event: one revision that
 * touched the file, of which Lore emits one per revision.
 */
class FLoreFileHistoryEventDataView
{
public:
	constexpr FLoreFileHistoryEventDataView() = default;

	constexpr explicit FLoreFileHistoryEventDataView(const lore_file_history_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path the file had at this revision. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	FLoreHash GetParent() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[0].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The second parent, which only a merge revision has. Zero otherwise. */
	FLoreHash GetParentOther() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[1].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Where the file's content sits in the store at this revision. */
	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	/** Where the file came from, for a move at this revision. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Payload ? FLoreStringView(Payload->from_path) : FLoreStringView();
	}

private:
	const lore_file_history_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_AUDIT event: one range of
 * consecutive lines and the revision that last changed them, of which Lore emits one per range.
 *
 * Ranges arrive most recently changed first rather than in line order, and each is complete on its
 * own. Read the completion status before treating the ranges received as the whole answer.
 */
class FLoreFileAuditEventDataView
{
public:
	constexpr FLoreFileAuditEventDataView() = default;

	constexpr explicit FLoreFileAuditEventDataView(const lore_file_audit_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The repository the range came from, which is a linked one when the walk followed the file into it. */
	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	/** The revision that last changed the range. Zero unless the outcome is attributed. */
	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** First line of the range, 1-based. */
	uint32 GetLineFirst() const { return Payload ? Payload->line_first : 0u; }

	/** Last line of the range, 1-based and inclusive. */
	uint32 GetLineLast() const { return Payload ? Payload->line_last : 0u; }

	/** What the range resolved to, or why it did not. A falsy view answers the unresolved outcome. */
	lore_file_audit_outcome_t GetOutcome() const
	{
		return Payload ? Payload->outcome : LORE_FILE_AUDIT_OUTCOME_UNRESOLVED;
	}

private:
	const lore_file_audit_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_INFO event: what Lore knows
 * about one file or directory, both as recorded and as found on the local file system.
 */
class FLoreFileInfoEventDataView
{
public:
	constexpr FLoreFileInfoEventDataView() = default;

	constexpr explicit FLoreFileInfoEventDataView(const lore_file_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	FLoreContext GetContext() const
	{
		return Payload
			? FLoreContext(TConstArrayView<uint8>(Payload->context.data, FLoreContext::NumBytes))
			: FLoreContext();
	}

	FLoreHash GetHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	bool IsFile() const { return Payload && Payload->is_file != 0; }

	bool IsDirectory() const { return Payload && Payload->is_dir != 0; }

	bool IsModified() const { return Payload && Payload->flag_modified != 0; }

	bool IsDeleted() const { return Payload && Payload->flag_deleted != 0; }

	bool IsAdded() const { return Payload && Payload->flag_added != 0; }

	bool IsConflict() const { return Payload && Payload->flag_conflict != 0; }

	/** File mode bits. */
	uint16 GetMode() const { return Payload ? Payload->mode : 0u; }

	/** Size in the repository, in bytes. */
	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** Size on the local file system, in bytes. */
	uint64 GetLocalSize() const { return Payload ? Payload->local_size : 0ull; }

	/** Content hash of what is on the local file system. */
	FLoreHash GetLocalHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->local_hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Size once filters are applied, in bytes. */
	uint64 GetFilterSize() const { return Payload ? Payload->filter_size : 0ull; }

private:
	const lore_file_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_OBLITERATE event: the content
 * that was obliterated, and how much of the store went with it.
 */
class FLoreFileObliterateEventDataView
{
public:
	constexpr FLoreFileObliterateEventDataView() = default;

	constexpr explicit FLoreFileObliterateEventDataView(
		const lore_file_obliterate_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	uint64 GetNumFragments() const
	{
		return Payload ? StaticCast<uint64>(Payload->num_fragments) : 0ull;
	}

	uint64 GetNumPayloads() const
	{
		return Payload ? StaticCast<uint64>(Payload->num_payloads) : 0ull;
	}

private:
	const lore_file_obliterate_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_file_reset_count_data_t: how far a reset has got, counted in
 * the directories and files it reset and deleted.
 */
class FLoreFileResetCountDataView
{
public:
	constexpr FLoreFileResetCountDataView() = default;

	constexpr explicit FLoreFileResetCountDataView(const lore_file_reset_count_data_t& InCount)
		: Count(&InCount)
	{
	}

	constexpr explicit operator bool() const { return Count != nullptr; }

	uint64 GetDirectoryResetCount() const { return Count ? Count->directory_reset_count : 0ull; }

	uint64 GetDirectoryDeleteCount() const { return Count ? Count->directory_delete_count : 0ull; }

	uint64 GetFileResetCount() const { return Count ? Count->file_reset_count : 0ull; }

	uint64 GetFileDeleteCount() const { return Count ? Count->file_delete_count : 0ull; }

private:
	const lore_file_reset_count_data_t* Count = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_RESET_BEGIN event: how many
 * paths a reset was asked for, emitted once before the work starts.
 */
class FLoreFileResetBeginEventDataView
{
public:
	constexpr FLoreFileResetBeginEventDataView() = default;

	constexpr explicit FLoreFileResetBeginEventDataView(
		const lore_file_reset_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetPathCount() const { return Payload ? StaticCast<uint64>(Payload->path_count) : 0ull; }

private:
	const lore_file_reset_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_RESET_PROGRESS event, which Lore
 * emits periodically while a reset runs.
 */
class FLoreFileResetProgressEventDataView
{
public:
	constexpr FLoreFileResetProgressEventDataView() = default;

	constexpr explicit FLoreFileResetProgressEventDataView(
		const lore_file_reset_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreFileResetCountDataView GetCount() const
	{
		return Payload
			? FLoreFileResetCountDataView(Payload->count)
			: FLoreFileResetCountDataView();
	}

private:
	const lore_file_reset_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_RESET_END event: what a reset
 * ended up doing, emitted once the work is done.
 */
class FLoreFileResetEndEventDataView
{
public:
	constexpr FLoreFileResetEndEventDataView() = default;

	constexpr explicit FLoreFileResetEndEventDataView(
		const lore_file_reset_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The final counts. */
	FLoreFileResetCountDataView GetCount() const
	{
		return Payload
			? FLoreFileResetCountDataView(Payload->count)
			: FLoreFileResetCountDataView();
	}

private:
	const lore_file_reset_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_RESET_FILE event: one file a
 * reset put back, of which Lore emits one per file.
 */
class FLoreFileResetFileEventDataView
{
public:
	constexpr FLoreFileResetFileEventDataView() = default;

	constexpr explicit FLoreFileResetFileEventDataView(
		const lore_file_reset_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	/** Where the file came from, for a move. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Payload ? FLoreStringView(Payload->from_path) : FLoreStringView();
	}

private:
	const lore_file_reset_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_file_stage_count_data_t: how far a stage has got, counted in
 * directories and files by the change staged for each.
 */
class FLoreFileStageCountDataView
{
public:
	constexpr FLoreFileStageCountDataView() = default;

	constexpr explicit FLoreFileStageCountDataView(const lore_file_stage_count_data_t& InCount)
		: Count(&InCount)
	{
	}

	constexpr explicit operator bool() const { return Count != nullptr; }

	uint64 GetDirectoryModifyCount() const { return Count ? Count->directory_modify_count : 0ull; }

	uint64 GetDirectoryAddCount() const { return Count ? Count->directory_add_count : 0ull; }

	uint64 GetDirectoryDeleteCount() const { return Count ? Count->directory_delete_count : 0ull; }

	uint64 GetDirectoryMoveCount() const { return Count ? Count->directory_move_count : 0ull; }

	uint64 GetFileModifyCount() const { return Count ? Count->file_modify_count : 0ull; }

	uint64 GetFileAddCount() const { return Count ? Count->file_add_count : 0ull; }

	uint64 GetFileDeleteCount() const { return Count ? Count->file_delete_count : 0ull; }

	uint64 GetFileMoveCount() const { return Count ? Count->file_move_count : 0ull; }

	/** Items processed in total, directories and files together. */
	uint64 GetTotalCount() const { return Count ? Count->total_count : 0ull; }

private:
	const lore_file_stage_count_data_t* Count = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_STAGE_BEGIN event: how many
 * paths a stage was asked for, emitted once before the work starts.
 */
class FLoreFileStageBeginEventDataView
{
public:
	constexpr FLoreFileStageBeginEventDataView() = default;

	constexpr explicit FLoreFileStageBeginEventDataView(
		const lore_file_stage_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetPathCount() const { return Payload ? StaticCast<uint64>(Payload->path_count) : 0ull; }

private:
	const lore_file_stage_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_STAGE_PROGRESS event, which Lore
 * emits periodically while a stage runs.
 */
class FLoreFileStageProgressEventDataView
{
public:
	constexpr FLoreFileStageProgressEventDataView() = default;

	constexpr explicit FLoreFileStageProgressEventDataView(
		const lore_file_stage_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreFileStageCountDataView GetCount() const
	{
		return Payload
			? FLoreFileStageCountDataView(Payload->count)
			: FLoreFileStageCountDataView();
	}

private:
	const lore_file_stage_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_STAGE_END event: what a stage
 * ended up taking in, emitted once the work is done.
 */
class FLoreFileStageEndEventDataView
{
public:
	constexpr FLoreFileStageEndEventDataView() = default;

	constexpr explicit FLoreFileStageEndEventDataView(
		const lore_file_stage_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The final counts. */
	FLoreFileStageCountDataView GetCount() const
	{
		return Payload
			? FLoreFileStageCountDataView(Payload->count)
			: FLoreFileStageCountDataView();
	}

private:
	const lore_file_stage_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_STAGE_REVISION event: the
 * revision the files are staged against.
 */
class FLoreFileStageRevisionEventDataView
{
public:
	constexpr FLoreFileStageRevisionEventDataView() = default;

	constexpr explicit FLoreFileStageRevisionEventDataView(
		const lore_file_stage_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_file_stage_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_STAGE_FILE event: one file a
 * stage operation took in, of which Lore emits one per file.
 */
class FLoreFileStageFileEventDataView
{
public:
	constexpr FLoreFileStageFileEventDataView() = default;

	constexpr explicit FLoreFileStageFileEventDataView(
		const lore_file_stage_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** Where the file came from, for a move. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Payload ? FLoreStringView(Payload->from_path) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

private:
	const lore_file_stage_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_file_unstage_count_data_t: how far an unstage has got,
 * counted in the directories and files it unstaged and discarded.
 */
class FLoreFileUnstageCountDataView
{
public:
	constexpr FLoreFileUnstageCountDataView() = default;

	constexpr explicit FLoreFileUnstageCountDataView(const lore_file_unstage_count_data_t& InCount)
		: Count(&InCount)
	{
	}

	constexpr explicit operator bool() const { return Count != nullptr; }

	uint64 GetDirectoryUnstagedCount() const
	{
		return Count ? Count->directory_unstaged_count : 0ull;
	}

	uint64 GetDirectoryDiscardedCount() const
	{
		return Count ? Count->directory_discarded_count : 0ull;
	}

	uint64 GetFileUnstagedCount() const { return Count ? Count->file_unstaged_count : 0ull; }

	uint64 GetFileDiscardedCount() const { return Count ? Count->file_discarded_count : 0ull; }

	/** Items processed in total, directories and files together. */
	uint64 GetTotalCount() const { return Count ? Count->total_count : 0ull; }

private:
	const lore_file_unstage_count_data_t* Count = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_UNSTAGE_BEGIN event: how many
 * paths an unstage was asked for, emitted once before the work starts.
 */
class FLoreFileUnstageBeginEventDataView
{
public:
	constexpr FLoreFileUnstageBeginEventDataView() = default;

	constexpr explicit FLoreFileUnstageBeginEventDataView(
		const lore_file_unstage_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetPathCount() const { return Payload ? StaticCast<uint64>(Payload->path_count) : 0ull; }

private:
	const lore_file_unstage_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_UNSTAGE_PROGRESS event, which
 * Lore emits periodically while an unstage runs.
 */
class FLoreFileUnstageProgressEventDataView
{
public:
	constexpr FLoreFileUnstageProgressEventDataView() = default;

	constexpr explicit FLoreFileUnstageProgressEventDataView(
		const lore_file_unstage_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreFileUnstageCountDataView GetCount() const
	{
		return Payload
			? FLoreFileUnstageCountDataView(Payload->count)
			: FLoreFileUnstageCountDataView();
	}

private:
	const lore_file_unstage_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_UNSTAGE_END event: what an
 * unstage ended up taking back out, emitted once the work is done.
 */
class FLoreFileUnstageEndEventDataView
{
public:
	constexpr FLoreFileUnstageEndEventDataView() = default;

	constexpr explicit FLoreFileUnstageEndEventDataView(
		const lore_file_unstage_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The final counts. */
	FLoreFileUnstageCountDataView GetCount() const
	{
		return Payload
			? FLoreFileUnstageCountDataView(Payload->count)
			: FLoreFileUnstageCountDataView();
	}

private:
	const lore_file_unstage_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_UNSTAGE_REVISION event: the
 * revision the files are unstaged against.
 */
class FLoreFileUnstageRevisionEventDataView
{
public:
	constexpr FLoreFileUnstageRevisionEventDataView() = default;

	constexpr explicit FLoreFileUnstageRevisionEventDataView(
		const lore_file_unstage_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_file_unstage_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_UNSTAGE_FILE event: one file an
 * unstage took back out, of which Lore emits one per file.
 */
class FLoreFileUnstageFileEventDataView
{
public:
	constexpr FLoreFileUnstageFileEventDataView() = default;

	constexpr explicit FLoreFileUnstageFileEventDataView(
		const lore_file_unstage_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

private:
	const lore_file_unstage_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_FILE_WRITE event: one path file
 * content was written to, of which Lore emits one per path.
 */
class FLoreFileWriteEventDataView
{
public:
	constexpr FLoreFileWriteEventDataView() = default;

	constexpr explicit FLoreFileWriteEventDataView(const lore_file_write_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_file_write_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_COMMIT_BEGIN event, which
 * marks the start of a commit and carries nothing else.
 */
class FLoreRevisionCommitBeginEventDataView
{
public:
	constexpr FLoreRevisionCommitBeginEventDataView() = default;

	constexpr explicit FLoreRevisionCommitBeginEventDataView(
		const lore_revision_commit_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_revision_commit_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_revision_commit_count_data_t: how far a commit has got,
 * counted in directories, files, and bytes.
 */
class FLoreRevisionCommitCountDataView
{
public:
	constexpr FLoreRevisionCommitCountDataView() = default;

	constexpr explicit FLoreRevisionCommitCountDataView(
		const lore_revision_commit_count_data_t& InCount)
		: Count(&InCount)
	{
	}

	constexpr explicit operator bool() const { return Count != nullptr; }

	uint64 GetDirectoryCount() const { return Count ? Count->directory_count : 0ull; }

	/** Only the total once discovery has finished. */
	uint64 GetDirectoryTotal() const { return Count ? Count->directory_total : 0ull; }

	uint64 GetFileCount() const { return Count ? Count->file_count : 0ull; }

	/** Only the total once discovery has finished. */
	uint64 GetFileTotal() const { return Count ? Count->file_total : 0ull; }

	uint64 GetDirectoryDeleteCount() const { return Count ? Count->directory_delete_count : 0ull; }

	uint64 GetFileModifyCount() const { return Count ? Count->file_modify_count : 0ull; }

	uint64 GetFileDeleteCount() const { return Count ? Count->file_delete_count : 0ull; }

	uint64 GetBytesTransferred() const { return Count ? Count->bytes_transferred : 0ull; }

	uint64 GetBytesTotal() const { return Count ? Count->bytes_total : 0ull; }

	/** Whether discovery has finished, and so whether the totals are final. */
	bool IsDiscoveryComplete() const { return Count && Count->discovery_complete != 0; }

private:
	const lore_revision_commit_count_data_t* Count = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_COMMIT_PROGRESS event,
 * which Lore emits periodically while a commit processes files.
 */
class FLoreRevisionCommitProgressEventDataView
{
public:
	constexpr FLoreRevisionCommitProgressEventDataView() = default;

	constexpr explicit FLoreRevisionCommitProgressEventDataView(
		const lore_revision_commit_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRevisionCommitCountDataView GetCount() const
	{
		return Payload
			? FLoreRevisionCommitCountDataView(Payload->count)
			: FLoreRevisionCommitCountDataView();
	}

private:
	const lore_revision_commit_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_COMMIT_END event: what a
 * commit ended up processing, emitted once the file work is done.
 */
class FLoreRevisionCommitEndEventDataView
{
public:
	constexpr FLoreRevisionCommitEndEventDataView() = default;

	constexpr explicit FLoreRevisionCommitEndEventDataView(
		const lore_revision_commit_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The final counts. */
	FLoreRevisionCommitCountDataView GetCount() const
	{
		return Payload
			? FLoreRevisionCommitCountDataView(Payload->count)
			: FLoreRevisionCommitCountDataView();
	}

private:
	const lore_revision_commit_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_COMMIT_REVISION event: the
 * revision a commit produced, and where it sits in the history.
 */
class FLoreRevisionCommitRevisionEventDataView
{
public:
	constexpr FLoreRevisionCommitRevisionEventDataView() = default;

	constexpr explicit FLoreRevisionCommitRevisionEventDataView(
		const lore_revision_commit_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	FLoreHash GetParent() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The second parent, which only a merge revision has. Zero otherwise. */
	FLoreHash GetParentOther() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent_other.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revision_commit_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_commit_file_stats_data_t: how many files a commit wrote,
 * split by the action each was staged with. A file is counted once, under one action.
 */
class FLoreCommitFileStatsDataView
{
public:
	constexpr FLoreCommitFileStatsDataView() = default;

	constexpr explicit FLoreCommitFileStatsDataView(const lore_commit_file_stats_data_t& InStats)
		: Stats(&InStats)
	{
	}

	constexpr explicit operator bool() const { return Stats != nullptr; }

	/** Files staged as new additions. */
	uint64 GetAdded() const { return Stats ? Stats->added : 0ull; }

	/** Files whose content or mode changed. */
	uint64 GetModified() const { return Stats ? Stats->modified : 0ull; }

	/** Files staged for deletion. */
	uint64 GetDeleted() const { return Stats ? Stats->deleted : 0ull; }

	/** Files staged as moves. */
	uint64 GetMoved() const { return Stats ? Stats->moved : 0ull; }

	/** Files staged as copies. */
	uint64 GetCopied() const { return Stats ? Stats->copied : 0ull; }

	/** Directories staged for deletion. */
	uint64 GetDirectoriesDeleted() const { return Stats ? Stats->directories_deleted : 0ull; }

	/**
	 * Files the commit read off disk and fragmented. A different set from GetFiles(): a file whose
	 * content matches its revision is read and committed as nothing, and an in-memory commit reads none.
	 */
	uint64 GetFilesRead() const { return Stats ? Stats->files_read : 0ull; }

	/** Uncompressed content bytes of the files read. */
	uint64 GetBytesTransferred() const { return Stats ? Stats->bytes_transferred : 0ull; }

	/** Files whose content the commit wrote: added, modified, moved and copied. */
	uint64 GetFiles() const { return Stats ? Stats->files : 0ull; }

	/** Uncompressed content size of exactly those files. A delete contributes none. */
	uint64 GetFileBytes() const { return Stats ? Stats->file_bytes : 0ull; }

private:
	const lore_commit_file_stats_data_t* Stats = nullptr;
};

/**
 * A borrowed, read-only view over a lore_fragment_stats_data_t: what an operation's fragment writes
 * cost, as plain numbers.
 *
 * Only the data, fragment list and no-payload counts split by what a payload is; every other count
 * covers a fragment whatever its payload.
 */
class FLoreFragmentStatsDataView
{
public:
	constexpr FLoreFragmentStatsDataView() = default;

	constexpr explicit FLoreFragmentStatsDataView(const lore_fragment_stats_data_t& InStats)
		: Stats(&InStats)
	{
	}

	constexpr explicit operator bool() const { return Stats != nullptr; }

	/** Fragments handed to the store, whatever came of them. */
	uint64 GetFragmentsProduced() const { return Stats ? Stats->fragments_produced : 0ull; }

	/** Uncompressed content bytes the produced fragments stand for. */
	uint64 GetFragmentContentBytes() const { return Stats ? Stats->fragment_content_bytes : 0ull; }

	/** Fragments the stores already held in the form the write wanted, so no payload was handled. */
	uint64 GetFragmentsDeduplicated() const { return Stats ? Stats->fragments_deduplicated : 0ull; }

	/** Content bytes of the deduplicated fragments. */
	uint64 GetDeduplicatedContentBytes() const { return Stats ? Stats->deduplicated_content_bytes : 0ull; }

	/** Fragments that entered the write pipeline. */
	uint64 GetFragmentsProcessed() const { return Stats ? Stats->fragments_processed : 0ull; }

	/** Content bytes of the processed fragments. */
	uint64 GetProcessedContentBytes() const { return Stats ? Stats->processed_content_bytes : 0ull; }

	/** Of the processed fragments, those that produced a stored payload of content. */
	uint64 GetDataFragments() const { return Stats ? Stats->data_fragments : 0ull; }

	/** Stored payload bytes of the data fragments, after compression where the pipeline compressed them. */
	uint64 GetDataPayloadBytes() const { return Stats ? Stats->data_payload_bytes : 0ull; }

	/** Uncompressed content bytes the data fragments stand for. Compare with GetDataPayloadBytes() for the compression ratio. */
	uint64 GetDataContentBytes() const { return Stats ? Stats->data_content_bytes : 0ull; }

	/** Of the processed fragments, those that produced a stored fragment list. */
	uint64 GetFragmentLists() const { return Stats ? Stats->fragmentlists : 0ull; }

	/** Stored payload bytes of the fragment lists. */
	uint64 GetFragmentListPayloadBytes() const { return Stats ? Stats->fragmentlist_payload_bytes : 0ull; }

	/** Of the processed fragments, those that needed no payload, so none was prepared. */
	uint64 GetNoPayloadFragments() const { return Stats ? Stats->no_payload_fragments : 0ull; }

	/** Content bytes the no-payload fragments stand for. */
	uint64 GetNoPayloadContentBytes() const { return Stats ? Stats->no_payload_content_bytes : 0ull; }

	/** Terminal entries written to the local store. */
	uint64 GetLocalWrites() const { return Stats ? Stats->local_writes : 0ull; }

	/** Of the local writes, those that recorded only the fragment header. */
	uint64 GetLocalMetadataWrites() const { return Stats ? Stats->local_metadata_writes : 0ull; }

	/** Of the local writes, those that also wrote a payload. */
	uint64 GetLocalPayloadWrites() const { return Stats ? Stats->local_payload_writes : 0ull; }

	/** Payload bytes written by the local payload writes. */
	uint64 GetLocalPayloadBytes() const { return Stats ? Stats->local_payload_bytes : 0ull; }

	/** Fragments registered with the remote. */
	uint64 GetRemoteWrites() const { return Stats ? Stats->remote_writes : 0ull; }

	/** Of the remote writes, those the remote duplicated from an association it already held. */
	uint64 GetRemoteCopyWrites() const { return Stats ? Stats->remote_copy_writes : 0ull; }

	/** Of the remote writes, those whose payload was uploaded. */
	uint64 GetRemotePutWrites() const { return Stats ? Stats->remote_put_writes : 0ull; }

	/** Payload bytes uploaded by the remote puts. */
	uint64 GetRemotePutBytes() const { return Stats ? Stats->remote_put_bytes : 0ull; }

	/** Fragments the remote already held under this very address. */
	uint64 GetRemoteAlreadyDurable() const { return Stats ? Stats->remote_already_durable : 0ull; }

	/** Fragments written with no remote consulted, a local-only write having been asked for. */
	uint64 GetLocalOnlyWrites() const { return Stats ? Stats->local_only_writes : 0ull; }

	/** Fragments whose upload did not land, leaving them stored only locally for a later push. */
	uint64 GetRemoteUploadFailed() const { return Stats ? Stats->remote_upload_failed : 0ull; }

private:
	const lore_fragment_stats_data_t* Stats = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_COMMIT_STATS event: what a
 * commit cost, emitted once when the commit has drained every background write, at stats level one
 * and above. A commit that failed reports what it had done by then.
 */
class FLoreRevisionCommitStatsEventDataView
{
public:
	constexpr FLoreRevisionCommitStatsEventDataView() = default;

	constexpr explicit FLoreRevisionCommitStatsEventDataView(
		const lore_revision_commit_stats_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Files committed, by action. */
	FLoreCommitFileStatsDataView GetFiles() const
	{
		return Payload ? FLoreCommitFileStatsDataView(Payload->files) : FLoreCommitFileStatsDataView();
	}

	/** What the commit's fragment writes cost. */
	FLoreFragmentStatsDataView GetFragments() const
	{
		return Payload ? FLoreFragmentStatsDataView(Payload->fragments) : FLoreFragmentStatsDataView();
	}

private:
	const lore_revision_commit_stats_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_INFO event: one revision's
 * identity, number, and parents.
 */
class FLoreRevisionInfoEventDataView
{
public:
	constexpr FLoreRevisionInfoEventDataView() = default;

	constexpr explicit FLoreRevisionInfoEventDataView(
		const lore_revision_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	/** The direct parent revision. */
	FLoreHash GetParentFirst() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[0].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The second parent, which only a merge revision has. Zero otherwise. */
	FLoreHash GetParentOther() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[1].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revision_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_INFO_DELTA event: one file
 * that changed between a revision and its parent, of which Lore emits one per file.
 */
class FLoreRevisionInfoDeltaEventDataView
{
public:
	constexpr FLoreRevisionInfoDeltaEventDataView() = default;

	constexpr explicit FLoreRevisionInfoDeltaEventDataView(
		const lore_revision_info_delta_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	/** Whether the file's content changed. */
	bool IsModified() const { return Payload && Payload->flag_modify != 0; }

	/** Whether the change came from a merge. */
	bool IsMerged() const { return Payload && Payload->flag_merged != 0; }

	/** Whether the entry is a file rather than a directory. */
	bool IsFile() const { return Payload && Payload->flag_file != 0; }

	/** Where the file was before it was moved. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Payload ? FLoreStringView(Payload->from_path) : FLoreStringView();
	}

private:
	const lore_revision_info_delta_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_DIFF_FILE event: one file
 * that differs between two revisions, of which Lore emits one per file.
 */
class FLoreRevisionDiffFileEventDataView
{
public:
	constexpr FLoreRevisionDiffFileEventDataView() = default;

	constexpr explicit FLoreRevisionDiffFileEventDataView(
		const lore_revision_diff_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The path, as Lore gives it: relative to the repository root. */
	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	/** Whether the entry on the source side is a file rather than a directory. */
	bool IsOldFile() const { return Payload && Payload->old_is_file != 0; }

	/** Whether the entry on the target side is a file rather than a directory. */
	bool IsNewFile() const { return Payload && Payload->new_is_file != 0; }

	/** Where the content sits on the source side. */
	FLoreAddress GetOldAddress() const
	{
		return Payload ? FLoreAddress(Payload->old_address) : FLoreAddress();
	}

	/** Where the content sits on the target side. */
	FLoreAddress GetNewAddress() const
	{
		return Payload ? FLoreAddress(Payload->new_address) : FLoreAddress();
	}

	/** Where the file was before it was moved or copied. Empty otherwise. */
	FLoreStringView GetFromPath() const
	{
		return Payload ? FLoreStringView(Payload->from_path) : FLoreStringView();
	}

private:
	const lore_revision_diff_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_FIND event: the revision a
 * search matched.
 */
class FLoreRevisionFindEventDataView
{
public:
	constexpr FLoreRevisionFindEventDataView() = default;

	constexpr explicit FLoreRevisionFindEventDataView(
		const lore_revision_find_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetSignature() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->signature.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revision_find_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_HISTORY event: what a
 * history listing covers, emitted once before the entries stream.
 */
class FLoreRevisionHistoryEventDataView
{
public:
	constexpr FLoreRevisionHistoryEventDataView() = default;

	constexpr explicit FLoreRevisionHistoryEventDataView(
		const lore_revision_history_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

private:
	const lore_revision_history_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_HISTORY_ENTRY event: one
 * revision in a history listing, of which Lore emits one per revision.
 */
class FLoreRevisionHistoryEntryEventDataView
{
public:
	constexpr FLoreRevisionHistoryEntryEventDataView() = default;

	constexpr explicit FLoreRevisionHistoryEntryEventDataView(
		const lore_revision_history_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	/** The direct parent revision. */
	FLoreHash GetParentFirst() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[0].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The second parent, which only a merge revision has. Zero otherwise. */
	FLoreHash GetParentOther() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[1].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revision_history_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_FILE_BEGIN event:
 * how many files a restore has to process, emitted once before the file phase runs.
 */
class FLoreRevisionRestoreFileBeginEventDataView
{
public:
	constexpr FLoreRevisionRestoreFileBeginEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreFileBeginEventDataView(
		const lore_revision_restore_file_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_revision_restore_file_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_FILE event: one
 * file a restore processed, of which Lore emits one per file.
 */
class FLoreRevisionRestoreFileEventDataView
{
public:
	constexpr FLoreRevisionRestoreFileEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreFileEventDataView(
		const lore_revision_restore_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The change applied to the file. A falsy view answers the unchanged action. */
	lore_file_action_t GetAction() const
	{
		return Payload ? Payload->action : LORE_FILE_ACTION_KEEP;
	}

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	bool IsFile() const { return Payload && Payload->is_file != 0; }

	bool IsDirectory() const { return Payload && Payload->is_directory != 0; }

	bool IsModule() const { return Payload && Payload->is_module != 0; }

private:
	const lore_revision_restore_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_FILE_END event: how
 * many files a restore processed, emitted once the file phase is done.
 */
class FLoreRevisionRestoreFileEndEventDataView
{
public:
	constexpr FLoreRevisionRestoreFileEndEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreFileEndEventDataView(
		const lore_revision_restore_file_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_revision_restore_file_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_FRAGMENT_BEGIN
 * event: how many fragments a restore has to transfer, emitted once before the fragment phase runs.
 */
class FLoreRevisionRestoreFragmentBeginEventDataView
{
public:
	constexpr FLoreRevisionRestoreFragmentBeginEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreFragmentBeginEventDataView(
		const lore_revision_restore_fragment_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFragments() const { return Payload ? Payload->fragments : 0ull; }

private:
	const lore_revision_restore_fragment_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_FRAGMENT_PROGRESS
 * event, which Lore emits periodically while a restore transfers fragments.
 */
class FLoreRevisionRestoreFragmentProgressEventDataView
{
public:
	constexpr FLoreRevisionRestoreFragmentProgressEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreFragmentProgressEventDataView(
		const lore_revision_restore_fragment_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** How many fragments are done so far. */
	uint64 GetComplete() const { return Payload ? Payload->complete : 0ull; }

	uint64 GetCount() const { return Payload ? Payload->count : 0ull; }

private:
	const lore_revision_restore_fragment_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_FRAGMENT_END event:
 * how many fragments a restore transferred, emitted once the fragment phase is done.
 */
class FLoreRevisionRestoreFragmentEndEventDataView
{
public:
	constexpr FLoreRevisionRestoreFragmentEndEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreFragmentEndEventDataView(
		const lore_revision_restore_fragment_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetFragments() const { return Payload ? Payload->fragments : 0ull; }

private:
	const lore_revision_restore_fragment_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_REVISION event: the
 * revision a restore produced.
 */
class FLoreRevisionRestoreRevisionEventDataView
{
public:
	constexpr FLoreRevisionRestoreRevisionEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreRevisionEventDataView(
		const lore_revision_restore_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

private:
	const lore_revision_restore_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_SYNC_BEGIN event:
 * how many changes a restore has to apply, emitted once before the sync phase runs.
 */
class FLoreRevisionRestoreSyncBeginEventDataView
{
public:
	constexpr FLoreRevisionRestoreSyncBeginEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreSyncBeginEventDataView(
		const lore_revision_restore_sync_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_revision_restore_sync_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_RESTORE_SYNC_END event: how
 * many changes a restore applied, emitted once the sync phase is done.
 */
class FLoreRevisionRestoreSyncEndEventDataView
{
public:
	constexpr FLoreRevisionRestoreSyncEndEventDataView() = default;

	constexpr explicit FLoreRevisionRestoreSyncEndEventDataView(
		const lore_revision_restore_sync_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetCount() const { return Payload ? StaticCast<uint64>(Payload->count) : 0ull; }

private:
	const lore_revision_restore_sync_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_METADATA_CLEAR_REVISION event: the
 * revision whose metadata was cleared.
 */
class FLoreMetadataClearRevisionEventDataView
{
public:
	constexpr FLoreMetadataClearRevisionEventDataView() = default;

	constexpr explicit FLoreMetadataClearRevisionEventDataView(
		const lore_metadata_clear_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_metadata_clear_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_START_BEGIN event: the
 * revision a revert is undoing, emitted once before the work starts.
 */
class FLoreRevertStartBeginEventDataView
{
public:
	constexpr FLoreRevertStartBeginEventDataView() = default;

	constexpr explicit FLoreRevertStartBeginEventDataView(
		const lore_revert_start_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

private:
	const lore_revert_start_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_START_END event: what a
 * revert applied and the revision it produced, emitted once the work is done.
 */
class FLoreRevertStartEndEventDataView
{
public:
	constexpr FLoreRevertStartEndEventDataView() = default;

	constexpr explicit FLoreRevertStartEndEventDataView(
		const lore_revert_start_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The counts for the changes the revert applied. */
	FLoreRevisionSyncProgressEventDataView GetStats() const
	{
		return Payload
			? FLoreRevisionSyncProgressEventDataView(Payload->stats)
			: FLoreRevisionSyncProgressEventDataView();
	}

	/** The revision the revert produced. */
	FLoreHash GetSignature() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->signature.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	bool HasConflicts() const { return Payload && Payload->has_conflicts != 0; }

private:
	const lore_revert_start_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_CONFLICT_FILE event: one file
 * a revert left in conflict, of which Lore emits one per file.
 */
class FLoreRevertConflictFileEventDataView
{
public:
	constexpr FLoreRevertConflictFileEventDataView() = default;

	constexpr explicit FLoreRevertConflictFileEventDataView(
		const lore_revert_conflict_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_revert_conflict_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_ABORT_BEGIN event: the
 * revisions an abort discards and restores, emitted once before the work starts.
 */
class FLoreRevertAbortBeginEventDataView
{
public:
	constexpr FLoreRevertAbortBeginEventDataView() = default;

	constexpr explicit FLoreRevertAbortBeginEventDataView(
		const lore_revert_abort_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The staged revision being discarded. */
	FLoreHash GetStateStagedRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->state_staged_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The current revision being restored. */
	FLoreHash GetStateCurrentRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->state_current_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revert_abort_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_ABORT_END event, which marks
 * the end of aborting a revert and carries nothing else.
 */
class FLoreRevertAbortEndEventDataView
{
public:
	constexpr FLoreRevertAbortEndEventDataView() = default;

	constexpr explicit FLoreRevertAbortEndEventDataView(
		const lore_revert_abort_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_revert_abort_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_UNRESOLVE_FILE event: one
 * file a revert put back into conflict, of which Lore emits one per file.
 */
class FLoreRevertUnresolveFileEventDataView
{
public:
	constexpr FLoreRevertUnresolveFileEventDataView() = default;

	constexpr explicit FLoreRevertUnresolveFileEventDataView(
		const lore_revert_unresolve_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_revert_unresolve_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_UNRESOLVE_REVISION event: the
 * revision a revert unresolved against.
 */
class FLoreRevertUnresolveRevisionEventDataView
{
public:
	constexpr FLoreRevertUnresolveRevisionEventDataView() = default;

	constexpr explicit FLoreRevertUnresolveRevisionEventDataView(
		const lore_revert_unresolve_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revert_unresolve_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_RESOLVE_FILE event: one file
 * a revert resolved, of which Lore emits one per file.
 */
class FLoreRevertResolveFileEventDataView
{
public:
	constexpr FLoreRevertResolveFileEventDataView() = default;

	constexpr explicit FLoreRevertResolveFileEventDataView(
		const lore_revert_resolve_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_revert_resolve_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVERT_RESOLVE_REVISION event: the
 * revision a revert resolved against.
 */
class FLoreRevertResolveRevisionEventDataView
{
public:
	constexpr FLoreRevertResolveRevisionEventDataView() = default;

	constexpr explicit FLoreRevertResolveRevisionEventDataView(
		const lore_revert_resolve_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_revert_resolve_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_BISECT event: the range a
 * bisect step narrowed to, emitted once the working directory is synchronized to the revision
 * selected.
 */
class FLoreRevisionBisectEventDataView
{
public:
	constexpr FLoreRevisionBisectEventDataView() = default;

	constexpr explicit FLoreRevisionBisectEventDataView(
		const lore_revision_bisect_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Revision number at the start of the search range. */
	uint64 GetStartRevisionNumber() const { return Payload ? Payload->start_revision_number : 0ull; }

	/** Revision number selected to test next. */
	uint64 GetTargetRevisionNumber() const { return Payload ? Payload->target_revision_number : 0ull; }

	/** Revision number at the end of the search range. */
	uint64 GetEndRevisionNumber() const { return Payload ? Payload->end_revision_number : 0ull; }

	/** Whether the search has finished. */
	bool IsDone() const { return Payload && Payload->done != 0; }

private:
	const lore_revision_bisect_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_START_BEGIN event: the
 * revision a cherry-pick is applying, emitted once before the work starts.
 */
class FLoreCherryPickStartBeginEventDataView
{
public:
	constexpr FLoreCherryPickStartBeginEventDataView() = default;

	constexpr explicit FLoreCherryPickStartBeginEventDataView(
		const lore_cherry_pick_start_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The revision's sequence number, as opposed to its hash. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

private:
	const lore_cherry_pick_start_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_START_END event: what a
 * cherry-pick applied and the revision it produced, emitted once the work is done.
 */
class FLoreCherryPickStartEndEventDataView
{
public:
	constexpr FLoreCherryPickStartEndEventDataView() = default;

	constexpr explicit FLoreCherryPickStartEndEventDataView(
		const lore_cherry_pick_start_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The counts for the changes the cherry-pick applied. */
	FLoreRevisionSyncProgressEventDataView GetStats() const
	{
		return Payload
			? FLoreRevisionSyncProgressEventDataView(Payload->stats)
			: FLoreRevisionSyncProgressEventDataView();
	}

	/** The revision the cherry-pick produced. */
	FLoreHash GetSignature() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->signature.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	bool HasConflicts() const { return Payload && Payload->has_conflicts != 0; }

private:
	const lore_cherry_pick_start_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_CONFLICT_FILE event: one
 * file a cherry-pick left in conflict, of which Lore emits one per file.
 */
class FLoreCherryPickConflictFileEventDataView
{
public:
	constexpr FLoreCherryPickConflictFileEventDataView() = default;

	constexpr explicit FLoreCherryPickConflictFileEventDataView(
		const lore_cherry_pick_conflict_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_cherry_pick_conflict_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_ABORT_BEGIN event: the
 * revisions an abort discards and restores, emitted once before the work starts.
 */
class FLoreCherryPickAbortBeginEventDataView
{
public:
	constexpr FLoreCherryPickAbortBeginEventDataView() = default;

	constexpr explicit FLoreCherryPickAbortBeginEventDataView(
		const lore_cherry_pick_abort_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** The staged revision being discarded. */
	FLoreHash GetStateStagedRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->state_staged_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The current revision being restored. */
	FLoreHash GetStateCurrentRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->state_current_revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_cherry_pick_abort_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_ABORT_END event, which
 * marks the end of aborting a cherry-pick and carries nothing else.
 */
class FLoreCherryPickAbortEndEventDataView
{
public:
	constexpr FLoreCherryPickAbortEndEventDataView() = default;

	constexpr explicit FLoreCherryPickAbortEndEventDataView(
		const lore_cherry_pick_abort_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

private:
	const lore_cherry_pick_abort_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_UNRESOLVE_FILE event: one
 * file a cherry-pick put back into conflict, of which Lore emits one per file.
 */
class FLoreCherryPickUnresolveFileEventDataView
{
public:
	constexpr FLoreCherryPickUnresolveFileEventDataView() = default;

	constexpr explicit FLoreCherryPickUnresolveFileEventDataView(
		const lore_cherry_pick_unresolve_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_cherry_pick_unresolve_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_UNRESOLVE_REVISION event:
 * the revision a cherry-pick unresolved against.
 */
class FLoreCherryPickUnresolveRevisionEventDataView
{
public:
	constexpr FLoreCherryPickUnresolveRevisionEventDataView() = default;

	constexpr explicit FLoreCherryPickUnresolveRevisionEventDataView(
		const lore_cherry_pick_unresolve_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_cherry_pick_unresolve_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_RESOLVE_FILE event: one
 * file a cherry-pick resolved, of which Lore emits one per file.
 */
class FLoreCherryPickResolveFileEventDataView
{
public:
	constexpr FLoreCherryPickResolveFileEventDataView() = default;

	constexpr explicit FLoreCherryPickResolveFileEventDataView(
		const lore_cherry_pick_resolve_file_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_cherry_pick_resolve_file_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_CHERRY_PICK_RESOLVE_REVISION event:
 * the revision a cherry-pick resolved against.
 */
class FLoreCherryPickResolveRevisionEventDataView
{
public:
	constexpr FLoreCherryPickResolveRevisionEventDataView() = default;

	constexpr explicit FLoreCherryPickResolveRevisionEventDataView(
		const lore_cherry_pick_resolve_revision_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_cherry_pick_resolve_revision_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_LOADED event: the
 * registry id the later revision tree verbs take.
 */
class FLoreRevisionTreeLoadedEventDataView
{
public:
	constexpr FLoreRevisionTreeLoadedEventDataView() = default;

	constexpr explicit FLoreRevisionTreeLoadedEventDataView(
		const lore_revision_tree_loaded_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetHandleId() const { return Payload ? Payload->handle_id : 0ull; }

private:
	const lore_revision_tree_loaded_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_REVISION_TREE_RESOLVE_PATH_COMPLETE event: the node a path resolved to, and the tree
 * that node belongs to.
 */
class FLoreRevisionTreeResolvePathCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeResolvePathCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeResolvePathCompleteEventDataView(
		const lore_revision_tree_resolve_path_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The resolved node. Undefined when the outcome names a failure. */
	uint32 GetNodeId() const { return Payload ? Payload->node_id : 0u; }

	/** The repository the resolved node belongs to, which differs from the handle's across a link. */
	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_resolve_path_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_CHILD event: one entry
 * of a child listing, of which Lore emits one per child.
 */
class FLoreRevisionTreeChildEventDataView
{
public:
	constexpr FLoreRevisionTreeChildEventDataView() = default;

	constexpr explicit FLoreRevisionTreeChildEventDataView(
		const lore_revision_tree_child_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	uint32 GetNodeId() const { return Payload ? Payload->node_id : 0u; }

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	uint32 GetParentId() const { return Payload ? Payload->parent_id : 0u; }

	/** The kind of node, as Lore's own code. */
	uint32 GetKind() const { return Payload ? Payload->kind : 0u; }

	/** The change staged on the node, as a LoreNodeStagedAction. */
	uint32 GetStagedAction() const { return Payload ? Payload->staged_action : 0u; }

	/** The file mode bits. */
	uint16 GetMode() const { return Payload ? Payload->mode : 0u; }

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** Where the node's content sits. */
	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_child_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_NODE_INFO event: the
 * record of one queried node.
 */
class FLoreRevisionTreeNodeInfoEventDataView
{
public:
	constexpr FLoreRevisionTreeNodeInfoEventDataView() = default;

	constexpr explicit FLoreRevisionTreeNodeInfoEventDataView(
		const lore_revision_tree_node_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	uint32 GetNodeId() const { return Payload ? Payload->node_id : 0u; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreStringView GetName() const
	{
		return Payload ? FLoreStringView(Payload->name) : FLoreStringView();
	}

	uint32 GetParentId() const { return Payload ? Payload->parent_id : 0u; }

	/** The kind of node, as Lore's own code. */
	uint32 GetKind() const { return Payload ? Payload->kind : 0u; }

	/** The change staged on the node, as a LoreNodeStagedAction. */
	uint32 GetStagedAction() const { return Payload ? Payload->staged_action : 0u; }

	/** The file mode bits. */
	uint16 GetMode() const { return Payload ? Payload->mode : 0u; }

	uint64 GetSize() const { return Payload ? Payload->size : 0ull; }

	/** Where the node's content sits. */
	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** The node's file id, preserved from the add that created it. */
	FLoreContext GetFileId() const
	{
		return Payload
			? FLoreContext(TConstArrayView<uint8>(Payload->file_id.data, FLoreContext::NumBytes))
			: FLoreContext();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_node_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_NODE_PATH event: the
 * path reconstructed from the root to a queried node.
 */
class FLoreRevisionTreeNodePathEventDataView
{
public:
	constexpr FLoreRevisionTreeNodePathEventDataView() = default;

	constexpr explicit FLoreRevisionTreeNodePathEventDataView(
		const lore_revision_tree_node_path_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_node_path_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_ADD_COMPLETE event:
 * the outcome of one add entry, of which Lore emits one per entry.
 */
class FLoreRevisionTreeAddCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeAddCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeAddCompleteEventDataView(
		const lore_revision_tree_add_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	/** The newly-added node. The invalid-node sentinel on failure, since nothing was created. */
	uint32 GetNodeId() const { return Payload ? Payload->node_id : 0u; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_add_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_DELETE_COMPLETE event:
 * the outcome of one delete entry, of which Lore emits one per entry.
 */
class FLoreRevisionTreeDeleteCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeDeleteCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeDeleteCompleteEventDataView(
		const lore_revision_tree_delete_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	/** How many nodes the entry's subtree removed. Zero on failure, since nothing was removed. */
	uint64 GetNodeCount() const { return Payload ? Payload->node_count : 0ull; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_delete_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_MODIFY_COMPLETE event:
 * the outcome of one modify entry, of which Lore emits one per entry.
 */
class FLoreRevisionTreeModifyCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeModifyCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeModifyCompleteEventDataView(
		const lore_revision_tree_modify_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	/** The rewritten node. The invalid-node sentinel on failure, since nothing was rewritten. */
	uint32 GetNodeId() const { return Payload ? Payload->node_id : 0u; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_modify_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_MOVE_COMPLETE event:
 * the outcome of one move entry, of which Lore emits one per entry.
 */
class FLoreRevisionTreeMoveCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeMoveCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeMoveCompleteEventDataView(
		const lore_revision_tree_move_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	/** The moved node. */
	uint32 GetNodeId() const { return Payload ? Payload->node_id : 0u; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_move_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_REVISION_TREE_METADATA_SET_COMPLETE event: the outcome of one metadata set entry, of
 * which Lore emits one per entry.
 */
class FLoreRevisionTreeMetadataSetCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeMetadataSetCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeMetadataSetCompleteEventDataView(
		const lore_revision_tree_metadata_set_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_metadata_set_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_REVISION_TREE_METADATA_GET_COMPLETE event: one metadata key and the value read for it.
 */
class FLoreRevisionTreeMetadataGetCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeMetadataGetCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeMetadataGetCompleteEventDataView(
		const lore_revision_tree_metadata_get_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	FLoreStringView GetKey() const
	{
		return Payload ? FLoreStringView(Payload->key) : FLoreStringView();
	}

	FLoreMetadataView GetValue() const
	{
		return Payload ? FLoreMetadataView(Payload->value) : FLoreMetadataView();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_metadata_get_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_REVISION_TREE_METADATA_CLEAR_COMPLETE event: the outcome of one metadata clear entry,
 * and whether the key was there to begin with.
 */
class FLoreRevisionTreeMetadataClearCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeMetadataClearCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeMetadataClearCompleteEventDataView(
		const lore_revision_tree_metadata_clear_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the entry this reports, not of the call. */
	uint64 GetEntryId() const { return Payload ? Payload->entry_id : 0ull; }

	/** Whether the key was present and has been removed, as opposed to the entry being a no-op. */
	bool IsRemoved() const { return Payload && Payload->removed != 0; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_metadata_clear_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_COMMIT_COMPLETE event:
 * the revision a commit produced, and the branch tip to reload from when the branch had advanced.
 */
class FLoreRevisionTreeCommitCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeCommitCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeCommitCompleteEventDataView(
		const lore_revision_tree_commit_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreHash GetRevisionHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision_hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/**
	 * The tip observed when the branch had advanced past the revision the handle was built on, which
	 * is the only signal for that case. Zero otherwise.
	 */
	FLoreHash GetNewTipHash() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->new_tip_hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_commit_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_CLOSE_COMPLETE event:
 * the outcome of closing a revision tree.
 */
class FLoreRevisionTreeCloseCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeCloseCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeCloseCompleteEventDataView(
		const lore_revision_tree_close_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_close_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_REVISION_TREE_LIST_CHILDREN_BEGIN event: which tree a child listing targets, emitted
 * once before the child events stream.
 */
class FLoreRevisionTreeListChildrenBeginEventDataView
{
public:
	constexpr FLoreRevisionTreeListChildrenBeginEventDataView() = default;

	constexpr explicit FLoreRevisionTreeListChildrenBeginEventDataView(
		const lore_revision_tree_list_children_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The repository the listed children belong to, which differs from the handle's across a link. */
	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_list_children_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_INFO event: the loaded
 * revision's own record, as opposed to anything about a node in it.
 */
class FLoreRevisionTreeInfoEventDataView
{
public:
	constexpr FLoreRevisionTreeInfoEventDataView() = default;

	constexpr explicit FLoreRevisionTreeInfoEventDataView(
		const lore_revision_tree_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the originating call. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The direct parent revision. */
	FLoreHash GetParentFirst() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[0].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The second parent, which only a merge revision has. Zero otherwise. */
	FLoreHash GetParentOther() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->parent[1].data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** When the revision was created, in Lore's own units. */
	int64 GetCreationTimestamp() const { return Payload ? Payload->creation_timestamp : 0; }

	FLoreStringView GetAuthorIdentity() const
	{
		return Payload ? FLoreStringView(Payload->author_identity) : FLoreStringView();
	}

	uint32 GetMetadataKeyCount() const { return Payload ? Payload->metadata_key_count : 0u; }

	/** The outcome of the call. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_REVISION_TREE_BATCH_COMPLETE event:
 * the outcome of a batch write call as a whole, as opposed to any one of its entries.
 */
class FLoreRevisionTreeBatchCompleteEventDataView
{
public:
	constexpr FLoreRevisionTreeBatchCompleteEventDataView() = default;

	constexpr explicit FLoreRevisionTreeBatchCompleteEventDataView(
		const lore_revision_tree_batch_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id the call was submitted under, not that of any entry. */
	uint64 GetBatchId() const { return Payload ? Payload->batch_id : 0ull; }

	/** The outcome of the call as a whole. A falsy view answers LORE_ERROR_CODE_INTERNAL, never the success code. */
	lore_error_code_t GetErrorCode() const
	{
		return Payload ? Payload->error_code : LORE_ERROR_CODE_INTERNAL;
	}

private:
	const lore_revision_tree_batch_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_OPENED event: the handle id
 * the later storage ops take.
 */
class FLoreStorageOpenedEventDataView
{
public:
	constexpr FLoreStorageOpenedEventDataView() = default;

	constexpr explicit FLoreStorageOpenedEventDataView(
		const lore_storage_opened_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	uint64 GetHandleId() const { return Payload ? Payload->handle_id : 0ull; }

private:
	const lore_storage_opened_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_PUT_ITEM_COMPLETE event: the
 * address one stored item landed at, and which sides hold it. A remote write that failed still
 * answers the no-error code as long as the local write succeeded, so the flags are what tell the two
 * cases apart.
 */
class FLoreStoragePutItemCompleteEventDataView
{
public:
	constexpr FLoreStoragePutItemCompleteEventDataView() = default;

	constexpr explicit FLoreStoragePutItemCompleteEventDataView(
		const lore_storage_put_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The computed content address of the stored item. Zero when the outcome names a failure. */
	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

	/** Whether the local store holds the content. */
	bool IsStoredLocal() const { return Payload && Payload->stored_local != 0; }

	/** Whether the remote holds the content, which for fragmented content means every fragment does. */
	bool IsStoredRemote() const { return Payload && Payload->stored_remote != 0; }

private:
	const lore_storage_put_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_GET_HEADER event: the total
 * reassembled size of one get item, reported ahead of any of the item's data events.
 */
class FLoreStorageGetHeaderEventDataView
{
public:
	constexpr FLoreStorageGetHeaderEventDataView() = default;

	constexpr explicit FLoreStorageGetHeaderEventDataView(
		const lore_storage_get_header_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Size in bytes once every part has been reassembled. */
	uint64 GetSizeContent() const { return Payload ? Payload->size_content : 0ull; }

private:
	const lore_storage_get_header_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_GET_DATA event: one part of a
 * get item's content, of which Lore emits one per part. The bytes are valid only for the callback
 * invocation that carries them, so keeping them means copying them.
 */
class FLoreStorageGetDataEventDataView
{
public:
	constexpr FLoreStorageGetDataEventDataView() = default;

	constexpr explicit FLoreStorageGetDataEventDataView(
		const lore_storage_get_data_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Where this part starts within the item's content. */
	uint64 GetOffset() const { return Payload ? Payload->offset : 0ull; }

	FLoreBytesView GetBytes() const
	{
		return Payload ? FLoreBytesView(Payload->bytes) : FLoreBytesView();
	}

private:
	const lore_storage_get_data_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_GET_FRAGMENT event: one leaf
 * fragment of a get-resolved item and its payload as stored, of which Lore emits one per leaf in
 * content order.
 */
class FLoreStorageGetFragmentEventDataView
{
public:
	constexpr FLoreStorageGetFragmentEventDataView() = default;

	constexpr explicit FLoreStorageGetFragmentEventDataView(
		const lore_storage_get_fragment_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Where this leaf starts within the item's content. */
	uint64 GetOffset() const { return Payload ? Payload->offset : 0ull; }

	/** Describes the payload: its compression, stored size and the content size it expands to. */
	FLoreFragmentView GetFragment() const
	{
		return Payload ? FLoreFragmentView(Payload->fragment) : FLoreFragmentView();
	}

	/** The leaf's payload, compressed as the fragment states. */
	FLoreBytesView GetBytes() const
	{
		return Payload ? FLoreBytesView(Payload->bytes) : FLoreBytesView();
	}

private:
	const lore_storage_get_fragment_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_GET_ITEM_COMPLETE event: the
 * outcome of one get item. The file variants reach here with no header or data events before them,
 * and the resolved variants carry the address the key resolved to rather than an echo of the request.
 */
class FLoreStorageGetItemCompleteEventDataView
{
public:
	constexpr FLoreStorageGetItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageGetItemCompleteEventDataView(
		const lore_storage_get_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_get_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_STORAGE_GET_METADATA_ITEM_COMPLETE event: the metadata fragment read for one item. On a
 * miss the outcome is the address-not-found code and the fragment holds nothing meaningful.
 */
class FLoreStorageGetMetadataItemCompleteEventDataView
{
public:
	constexpr FLoreStorageGetMetadataItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageGetMetadataItemCompleteEventDataView(
		const lore_storage_get_metadata_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	FLoreFragmentView GetFragment() const
	{
		return Payload ? FLoreFragmentView(Payload->fragment) : FLoreFragmentView();
	}

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_get_metadata_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_COPY_ITEM_COMPLETE event:
 * where one copied item came from and went. A copy preserves the content hash, so only the source
 * address is carried -- the destination is that same hash under the target partition and context.
 */
class FLoreStorageCopyItemCompleteEventDataView
{
public:
	constexpr FLoreStorageCopyItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageCopyItemCompleteEventDataView(
		const lore_storage_copy_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLorePartition GetSourcePartition() const
	{
		return Payload
			? FLorePartition(TConstArrayView<uint8>(Payload->source_partition.data, FLorePartition::NumBytes))
			: FLorePartition();
	}

	FLorePartition GetTargetPartition() const
	{
		return Payload
			? FLorePartition(TConstArrayView<uint8>(Payload->target_partition.data, FLorePartition::NumBytes))
			: FLorePartition();
	}

	FLoreAddress GetSourceAddress() const
	{
		return Payload ? FLoreAddress(Payload->source_address) : FLoreAddress();
	}

	/** The context the item is stored under in the target. */
	FLoreContext GetTargetContext() const
	{
		return Payload
			? FLoreContext(TConstArrayView<uint8>(Payload->target_context.data, FLoreContext::NumBytes))
			: FLoreContext();
	}

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_copy_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_OBLITERATE_ITEM_COMPLETE
 * event: which sides of one obliterate ran, and how each fared. A side suppressed up front reports
 * its success flag as 0 rather than a misleading 1, which is what the skipped flags are for. The
 * outcome covers only the sides that did run.
 */
class FLoreStorageObliterateItemCompleteEventDataView
{
public:
	constexpr FLoreStorageObliterateItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageObliterateItemCompleteEventDataView(
		const lore_storage_obliterate_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Whether the local side ran and completed without error. */
	bool IsLocalSuccess() const { return Payload && Payload->local_success != 0; }

	/** Whether the remote side ran and completed without error. */
	bool IsRemoteSuccess() const { return Payload && Payload->remote_success != 0; }

	/** Whether the local side never ran, having been suppressed by the handle's bound flags. */
	bool IsLocalSkipped() const { return Payload && Payload->local_skipped != 0; }

	/** Whether the remote side never ran, having been suppressed by the handle's bound flags. */
	bool IsRemoteSkipped() const { return Payload && Payload->remote_skipped != 0; }

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_obliterate_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_UPLOAD_ITEM_COMPLETE event:
 * the outcome of one upload item, and whether it was already durable and so needed no upload.
 */
class FLoreStorageUploadItemCompleteEventDataView
{
public:
	constexpr FLoreStorageUploadItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageUploadItemCompleteEventDataView(
		const lore_storage_upload_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreAddress GetAddress() const
	{
		return Payload ? FLoreAddress(Payload->address) : FLoreAddress();
	}

	/** Whether the item was already durable, in which case no upload was performed. */
	bool IsAlreadyDurable() const { return Payload && Payload->already_durable != 0; }

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_upload_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_STORAGE_MUTABLE_LOAD_ITEM_COMPLETE event: the value one key held. A miss answers the
 * address-not-found code and a zero value, which is also what a key holding a null or removed value
 * answers with no error.
 */
class FLoreStorageMutableLoadItemCompleteEventDataView
{
public:
	constexpr FLoreStorageMutableLoadItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageMutableLoadItemCompleteEventDataView(
		const lore_storage_mutable_load_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The value stored for the key. */
	FLoreHash GetValue() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->value.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_mutable_load_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_STORAGE_MUTABLE_STORE_ITEM_COMPLETE event: the outcome of storing one key's value.
 */
class FLoreStorageMutableStoreItemCompleteEventDataView
{
public:
	constexpr FLoreStorageMutableStoreItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageMutableStoreItemCompleteEventDataView(
		const lore_storage_mutable_store_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_mutable_store_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_STORAGE_MUTABLE_COMPARE_AND_SWAP_ITEM_COMPLETE event: the outcome of one
 * compare-and-swap, and the value the key held going in.
 */
class FLoreStorageMutableCompareAndSwapItemCompleteEventDataView
{
public:
	constexpr FLoreStorageMutableCompareAndSwapItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageMutableCompareAndSwapItemCompleteEventDataView(
		const lore_storage_mutable_compare_and_swap_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The value the key held before the swap, which matches the expected value when the swap took. */
	FLoreHash GetPrevious() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->previous.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_mutable_compare_and_swap_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_STORAGE_MUTABLE_LIST_ENTRY event: one
 * key and the value stored for it, of which Lore emits one per entry ahead of the listing's terminal
 * event.
 */
class FLoreStorageMutableListEntryEventDataView
{
public:
	constexpr FLoreStorageMutableListEntryEventDataView() = default;

	constexpr explicit FLoreStorageMutableListEntryEventDataView(
		const lore_storage_mutable_list_entry_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the listing item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	FLoreHash GetKey() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->key.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** The value stored for the key. */
	FLoreHash GetValue() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->value.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

private:
	const lore_storage_mutable_list_entry_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one
 * LORE_EVENT_STORAGE_MUTABLE_LIST_ITEM_COMPLETE event: the outcome of one mutable listing, emitted
 * after every entry it produced.
 */
class FLoreStorageMutableListItemCompleteEventDataView
{
public:
	constexpr FLoreStorageMutableListItemCompleteEventDataView() = default;

	constexpr explicit FLoreStorageMutableListItemCompleteEventDataView(
		const lore_storage_mutable_list_item_complete_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Correlation id of the listing item. */
	uint64 GetId() const { return Payload ? Payload->id : 0ull; }

	/** The outcome for the item: the empty success detail on success, the populated one on failure. */
	FLoreErrorDetailView GetError() const
	{
		return Payload ? FLoreErrorDetailView(Payload->error) : FLoreErrorDetailView();
	}

private:
	const lore_storage_mutable_list_item_complete_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_EVICTION_BEGIN event: emitted once
 * when a store eviction pass starts.
 */
class FLoreEvictionBeginEventDataView
{
public:
	constexpr FLoreEvictionBeginEventDataView() = default;

	constexpr explicit FLoreEvictionBeginEventDataView(const lore_eviction_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Fragment capacity the pass is reducing the store toward. */
	uint64 GetTargetFragments() const { return Payload ? Payload->target_fragments : 0ull; }

private:
	const lore_eviction_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_EVICTION_PROGRESS event: one bucket
 * evicted during an eviction pass.
 */
class FLoreEvictionProgressEventDataView
{
public:
	constexpr FLoreEvictionProgressEventDataView() = default;

	constexpr explicit FLoreEvictionProgressEventDataView(
		const lore_eviction_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Fragments evicted from this bucket. */
	uint64 GetEvicted() const { return Payload ? Payload->evicted : 0ull; }

private:
	const lore_eviction_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_EVICTION_END event: emitted once
 * when a store eviction pass ends.
 */
class FLoreEvictionEndEventDataView
{
public:
	constexpr FLoreEvictionEndEventDataView() = default;

	constexpr explicit FLoreEvictionEndEventDataView(const lore_eviction_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Total fragments evicted across the pass. */
	uint64 GetTotalEvicted() const { return Payload ? Payload->total_evicted : 0ull; }

private:
	const lore_eviction_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_COMPACTION_BEGIN event: emitted once
 * when a store compaction pass starts.
 */
class FLoreCompactionBeginEventDataView
{
public:
	constexpr FLoreCompactionBeginEventDataView() = default;

	constexpr explicit FLoreCompactionBeginEventDataView(
		const lore_compaction_begin_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Store size in bytes the pass is reducing the store toward. */
	uint64 GetTargetBytes() const { return Payload ? Payload->target_bytes : 0ull; }

private:
	const lore_compaction_begin_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_COMPACTION_PROGRESS event: one group
 * compacted during a compaction pass.
 */
class FLoreCompactionProgressEventDataView
{
public:
	constexpr FLoreCompactionProgressEventDataView() = default;

	constexpr explicit FLoreCompactionProgressEventDataView(
		const lore_compaction_progress_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Bytes reclaimed from this group. */
	uint64 GetCompactedBytes() const { return Payload ? Payload->compacted_bytes : 0ull; }

private:
	const lore_compaction_progress_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_COMPACTION_END event: emitted once
 * when a store compaction pass ends.
 */
class FLoreCompactionEndEventDataView
{
public:
	constexpr FLoreCompactionEndEventDataView() = default;

	constexpr explicit FLoreCompactionEndEventDataView(const lore_compaction_end_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Total bytes reclaimed across the pass. */
	uint64 GetTotalCompactedBytes() const { return Payload ? Payload->total_compacted_bytes : 0ull; }

private:
	const lore_compaction_end_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_BRANCH_CREATED event: the
 * branch that was created.
 */
class FLoreNotificationBranchCreatedEventDataView
{
public:
	constexpr FLoreNotificationBranchCreatedEventDataView() = default;

	constexpr explicit FLoreNotificationBranchCreatedEventDataView(
		const lore_notification_branch_created_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

private:
	const lore_notification_branch_created_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_BRANCH_DELETED event: the
 * branch that was deleted.
 */
class FLoreNotificationBranchDeletedEventDataView
{
public:
	constexpr FLoreNotificationBranchDeletedEventDataView() = default;

	constexpr explicit FLoreNotificationBranchDeletedEventDataView(
		const lore_notification_branch_deleted_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

private:
	const lore_notification_branch_deleted_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_BRANCH_PUSHED event: the
 * revision a branch received, and who pushed it.
 */
class FLoreNotificationBranchPushedEventDataView
{
public:
	constexpr FLoreNotificationBranchPushedEventDataView() = default;

	constexpr explicit FLoreNotificationBranchPushedEventDataView(
		const lore_notification_branch_pushed_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreHash GetRevision() const
	{
		return Payload
			? FLoreHash(TConstArrayView<uint8>(Payload->revision.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** Sequence number of the pushed revision. */
	uint64 GetRevisionNumber() const { return Payload ? Payload->revision_number : 0ull; }

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	FLoreStringView GetUserId() const
	{
		return Payload ? FLoreStringView(Payload->user_id) : FLoreStringView();
	}

private:
	const lore_notification_branch_pushed_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_RESOURCE_LOCKED event: the
 * resources that were locked, and who locked them.
 */
class FLoreNotificationResourceLockedEventDataView
{
public:
	constexpr FLoreNotificationResourceLockedEventDataView() = default;

	constexpr explicit FLoreNotificationResourceLockedEventDataView(
		const lore_notification_resource_locked_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetUserId() const
	{
		return Payload ? FLoreStringView(Payload->user_id) : FLoreStringView();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The locked paths, as Lore gives them: relative to the repository root. */
	FLoreStringArrayView GetPaths() const
	{
		return Payload ? FLoreStringArrayView(Payload->paths) : FLoreStringArrayView();
	}

private:
	const lore_notification_resource_locked_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_RESOURCE_UNLOCKED event:
 * the resources that were unlocked, and who unlocked them.
 */
class FLoreNotificationResourceUnlockedEventDataView
{
public:
	constexpr FLoreNotificationResourceUnlockedEventDataView() = default;

	constexpr explicit FLoreNotificationResourceUnlockedEventDataView(
		const lore_notification_resource_unlocked_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetUserId() const
	{
		return Payload ? FLoreStringView(Payload->user_id) : FLoreStringView();
	}

	FLoreBranchId GetBranch() const
	{
		return Payload
			? FLoreBranchId(TConstArrayView<uint8>(Payload->branch.data, FLoreBranchId::NumBytes))
			: FLoreBranchId();
	}

	/** The unlocked paths, as Lore gives them: relative to the repository root. */
	FLoreStringArrayView GetPaths() const
	{
		return Payload ? FLoreStringArrayView(Payload->paths) : FLoreStringArrayView();
	}

private:
	const lore_notification_resource_unlocked_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_SUBSCRIBED event: the
 * repository the subscription was established on.
 */
class FLoreNotificationSubscribedEventDataView
{
public:
	constexpr FLoreNotificationSubscribedEventDataView() = default;

	constexpr explicit FLoreNotificationSubscribedEventDataView(
		const lore_notification_subscribed_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

private:
	const lore_notification_subscribed_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_NOTIFICATION_UNSUBSCRIBED event: the
 * repository the subscription was removed from.
 */
class FLoreNotificationUnsubscribedEventDataView
{
public:
	constexpr FLoreNotificationUnsubscribedEventDataView() = default;

	constexpr explicit FLoreNotificationUnsubscribedEventDataView(
		const lore_notification_unsubscribed_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreRepositoryId GetRepository() const
	{
		return Payload
			? FLoreRepositoryId(TConstArrayView<uint8>(Payload->repository.data, FLoreRepositoryId::NumBytes))
			: FLoreRepositoryId();
	}

private:
	const lore_notification_unsubscribed_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_SHARED_STORE_CREATE event: the
 * shared store that was created.
 */
class FLoreSharedStoreCreateEventDataView
{
public:
	constexpr FLoreSharedStoreCreateEventDataView() = default;

	constexpr explicit FLoreSharedStoreCreateEventDataView(
		const lore_shared_store_create_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreStringView GetPath() const
	{
		return Payload ? FLoreStringView(Payload->path) : FLoreStringView();
	}

private:
	const lore_shared_store_create_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_SHARED_STORE_INFO event: the
 * configured shared stores, as parallel arrays indexed in lockstep.
 */
class FLoreSharedStoreInfoEventDataView
{
public:
	constexpr FLoreSharedStoreInfoEventDataView() = default;

	constexpr explicit FLoreSharedStoreInfoEventDataView(
		const lore_shared_store_info_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	/** Whether a shared store is used automatically for the repository. */
	bool IsUseAutomatically() const { return Payload && Payload->use_automatically != 0; }

	FLoreStringArrayView GetRemoteUrls() const
	{
		return Payload ? FLoreStringArrayView(Payload->remote_urls) : FLoreStringArrayView();
	}

	FLoreStringArrayView GetPaths() const
	{
		return Payload ? FLoreStringArrayView(Payload->paths) : FLoreStringArrayView();
	}

	/** Whether each store exists on disk, one entry per store, aligned with the urls and paths. */
	FLoreUint8ArrayView GetExists() const
	{
		return Payload ? FLoreUint8ArrayView(Payload->exists) : FLoreUint8ArrayView();
	}

private:
	const lore_shared_store_info_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over a lore_shared_store_list_item_t: one registered shared store and
 * the instances using it.
 *
 * The instance path and id arrays are parallel, one entry per instance, and empty unless the list
 * was asked to include instances.
 */
class FLoreSharedStoreListItemView
{
public:
	constexpr FLoreSharedStoreListItemView() = default;

	constexpr explicit FLoreSharedStoreListItemView(const lore_shared_store_list_item_t& InItem)
		: Item(&InItem)
	{
	}

	constexpr explicit operator bool() const { return Item != nullptr; }

	/** Remote URL the shared store is for. */
	FLoreStringView GetRemoteUrl() const
	{
		return Item ? FLoreStringView(Item->remote_url) : FLoreStringView();
	}

	/** Path to the shared store on disk. */
	FLoreStringView GetStorePath() const
	{
		return Item ? FLoreStringView(Item->store_path) : FLoreStringView();
	}

	FLoreStringArrayView GetInstancePaths() const
	{
		return Item ? FLoreStringArrayView(Item->instance_paths) : FLoreStringArrayView();
	}

	FLoreInstanceIdArrayView GetInstanceIds() const
	{
		return Item ? FLoreInstanceIdArrayView(Item->instance_ids) : FLoreInstanceIdArrayView();
	}

private:
	const lore_shared_store_list_item_t* Item = nullptr;
};

/**
 * A borrowed, read-only view over a lore_shared_store_list_item_array_t.
 *
 * Same lifetime rule as the view it came from, and it extends to the elements: indexing or iterating
 * hands back FLoreSharedStoreListItemViews into the very same buffer, so they die with it.
 */
class FLoreSharedStoreListItemArrayView
{
public:
	/** Yields FLoreSharedStoreListItemView by value; there is no element object to hand back a reference to. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const lore_shared_store_list_item_t* InElement)
			: Element(InElement)
		{
		}

		FLoreSharedStoreListItemView operator*() const { return FLoreSharedStoreListItemView(*Element); }

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const lore_shared_store_list_item_t* Element;
	};

	constexpr FLoreSharedStoreListItemArrayView() = default;

	constexpr explicit FLoreSharedStoreListItemArrayView(const lore_shared_store_list_item_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape. The count drives pointer
	 * arithmetic here, so it has to agree with IsEmpty() rather than be checked at every use.
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	FLoreSharedStoreListItemView operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return FLoreSharedStoreListItemView(Data.ptr[Index]);
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

private:
	lore_shared_store_list_item_array_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_SHARED_STORE_LIST event: every
 * registered shared store, emitted once on success.
 */
class FLoreSharedStoreListEventDataView
{
public:
	constexpr FLoreSharedStoreListEventDataView() = default;

	constexpr explicit FLoreSharedStoreListEventDataView(
		const lore_shared_store_list_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	FLoreSharedStoreListItemArrayView GetStores() const
	{
		return Payload
			? FLoreSharedStoreListItemArrayView(Payload->stores)
			: FLoreSharedStoreListItemArrayView();
	}

private:
	const lore_shared_store_list_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_SERVICE_STATUS event: whether the
 * Lore background service is running, and its metadata.
 */
class FLoreServiceStatusEventDataView
{
public:
	constexpr FLoreServiceStatusEventDataView() = default;

	constexpr explicit FLoreServiceStatusEventDataView(
		const lore_service_status_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	bool IsRunning() const { return Payload && Payload->running != 0; }

	/** Path to the service binary. */
	FLoreStringView GetBinaryPath() const
	{
		return Payload ? FLoreStringView(Payload->binary_path) : FLoreStringView();
	}

	/** Milliseconds since the service started. */
	uint64 GetUptimeMs() const { return Payload ? Payload->uptime_ms : 0ull; }

	/** Number of active client connections. */
	uint32 GetConnectionCount() const { return Payload ? Payload->connection_count : 0u; }

	/** Number of SWFS mounts currently active. */
	uint32 GetSwfsMountCount() const { return Payload ? Payload->swfs_mount_count : 0u; }

private:
	const lore_service_status_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over the payload of one LORE_EVENT_SERVICE_MESSAGE event: one log
 * message the service buffered while no command was running.
 */
class FLoreServiceMessageEventDataView
{
public:
	constexpr FLoreServiceMessageEventDataView() = default;

	constexpr explicit FLoreServiceMessageEventDataView(
		const lore_service_message_event_data_t& InPayload)
		: Payload(&InPayload)
	{
	}

	constexpr explicit operator bool() const { return Payload != nullptr; }

	lore_log_level_t GetLevel() const { return Payload ? Payload->level : LORE_LOG_LEVEL_NONE; }

	FLoreStringView GetMessage() const
	{
		return Payload ? FLoreStringView(Payload->message) : FLoreStringView();
	}

private:
	const lore_service_message_event_data_t* Payload = nullptr;
};

/**
 * A borrowed, read-only view over one Lore event.
 *
 * Lifetime: a view is valid for exactly one handler invocation.
 * The event it points at belong to Lore and die when the callback returns.
 * Store a copy of the data a handler needs, never the view or the event.
 */
class FLoreEventView
{
public:
	constexpr explicit FLoreEventView(const lore_event_t& InEvent)
		: Event(&InEvent)
	{}

	constexpr lore_event_id_t GetTag() const
	{
		return static_cast<lore_event_id_t>(Event->tag);
	}

	/**
	 * The payload sub-views, each guarded by the tag it belongs to.
	 *
	 * lore_event_t is a tagged union, so reading a member that does not match the active tag is
	 * undefined.
	 * The falsy view they return in that case is safe to call getters on; see FLoreLogView.
	 */
	FLoreLogEventDataView AsLog() const
	{
		return GetTag() == LORE_EVENT_LOG ? FLoreLogEventDataView(Event->log) : FLoreLogEventDataView();
	}

	FLoreErrorEventDataView AsError() const
	{
		return GetTag() == LORE_EVENT_ERROR ? FLoreErrorEventDataView(Event->error) : FLoreErrorEventDataView();
	}

	FLoreCompleteEventDataView AsComplete() const
	{
		return GetTag() == LORE_EVENT_COMPLETE ? FLoreCompleteEventDataView(Event->complete) : FLoreCompleteEventDataView();
	}

	FLoreEndEventDataView AsEnd() const
	{
		return GetTag() == LORE_EVENT_END ? FLoreEndEventDataView(Event->end) : FLoreEndEventDataView();
	}

	FLoreMaintenanceEventDataView AsMaintenance() const
	{
		return GetTag() == LORE_EVENT_MAINTENANCE
			? FLoreMaintenanceEventDataView(Event->maintenance)
			: FLoreMaintenanceEventDataView();
	}

	FLoreProgressEventDataView AsProgress() const
	{
		return GetTag() == LORE_EVENT_PROGRESS
			? FLoreProgressEventDataView(Event->progress)
			: FLoreProgressEventDataView();
	}

	FLoreAuthIdentityEventDataView AsAuthIdentity() const
	{
		return GetTag() == LORE_EVENT_AUTH_IDENTITY
			? FLoreAuthIdentityEventDataView(Event->auth_identity)
			: FLoreAuthIdentityEventDataView();
	}

	FLoreAuthUrlEventDataView AsAuthUrl() const
	{
		return GetTag() == LORE_EVENT_AUTH_URL
			? FLoreAuthUrlEventDataView(Event->auth_url)
			: FLoreAuthUrlEventDataView();
	}

	FLoreAuthUserInfoEventDataView AsAuthUserInfo() const
	{
		return GetTag() == LORE_EVENT_AUTH_USER_INFO
			? FLoreAuthUserInfoEventDataView(Event->auth_user_info)
			: FLoreAuthUserInfoEventDataView();
	}

	FLoreAuthUserTokenEventDataView AsAuthUserToken() const
	{
		return GetTag() == LORE_EVENT_AUTH_USER_TOKEN
			? FLoreAuthUserTokenEventDataView(Event->auth_user_token)
			: FLoreAuthUserTokenEventDataView();
	}

	FLoreAuthPendingEventDataView AsAuthPending() const
	{
		return GetTag() == LORE_EVENT_AUTH_PENDING
			? FLoreAuthPendingEventDataView(Event->auth_pending)
			: FLoreAuthPendingEventDataView();
	}

	FLoreBranchCreateEventDataView AsBranchCreate() const
	{
		return GetTag() == LORE_EVENT_BRANCH_CREATE
			? FLoreBranchCreateEventDataView(Event->branch_create)
			: FLoreBranchCreateEventDataView();
	}

	FLoreLayerAddEventDataView AsLayerAdd() const
	{
		return GetTag() == LORE_EVENT_LAYER_ADD
			? FLoreLayerAddEventDataView(Event->layer_add)
			: FLoreLayerAddEventDataView();
	}

	FLoreLayerEntryEventDataView AsLayerEntry() const
	{
		return GetTag() == LORE_EVENT_LAYER_ENTRY
			? FLoreLayerEntryEventDataView(Event->layer_entry)
			: FLoreLayerEntryEventDataView();
	}

	FLoreLayerRemoveEventDataView AsLayerRemove() const
	{
		return GetTag() == LORE_EVENT_LAYER_REMOVE
			? FLoreLayerRemoveEventDataView(Event->layer_remove)
			: FLoreLayerRemoveEventDataView();
	}

	FLoreLayerStagedEntryEventDataView AsLayerStagedEntry() const
	{
		return GetTag() == LORE_EVENT_LAYER_STAGED_ENTRY
			? FLoreLayerStagedEntryEventDataView(Event->layer_staged_entry)
			: FLoreLayerStagedEntryEventDataView();
	}

	FLoreLinkBranchCreateEventDataView AsLinkBranchCreate() const
	{
		return GetTag() == LORE_EVENT_LINK_BRANCH_CREATE
			? FLoreLinkBranchCreateEventDataView(Event->link_branch_create)
			: FLoreLinkBranchCreateEventDataView();
	}

	FLoreLinkChangeEventDataView AsLinkChange() const
	{
		return GetTag() == LORE_EVENT_LINK_CHANGE
			? FLoreLinkChangeEventDataView(Event->link_change)
			: FLoreLinkChangeEventDataView();
	}

	FLoreLinkEntryEventDataView AsLinkEntry() const
	{
		return GetTag() == LORE_EVENT_LINK_ENTRY
			? FLoreLinkEntryEventDataView(Event->link_entry)
			: FLoreLinkEntryEventDataView();
	}

	FLoreLinkInfoEventDataView AsLinkInfo() const
	{
		return GetTag() == LORE_EVENT_LINK_INFO
			? FLoreLinkInfoEventDataView(Event->link_info)
			: FLoreLinkInfoEventDataView();
	}

	FLoreLinkStagedEntryEventDataView AsLinkStagedEntry() const
	{
		return GetTag() == LORE_EVENT_LINK_STAGED_ENTRY
			? FLoreLinkStagedEntryEventDataView(Event->link_staged_entry)
			: FLoreLinkStagedEntryEventDataView();
	}

	FLoreBranchInfoEventDataView AsBranchInfo() const
	{
		return GetTag() == LORE_EVENT_BRANCH_INFO
			? FLoreBranchInfoEventDataView(Event->branch_info)
			: FLoreBranchInfoEventDataView();
	}

	FLoreBranchDiffBeginEventDataView AsBranchDiffBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_BEGIN
			? FLoreBranchDiffBeginEventDataView(Event->branch_diff_begin)
			: FLoreBranchDiffBeginEventDataView();
	}

	FLoreBranchDiffChangeBeginEventDataView AsBranchDiffChangeBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_CHANGE_BEGIN
			? FLoreBranchDiffChangeBeginEventDataView(Event->branch_diff_change_begin)
			: FLoreBranchDiffChangeBeginEventDataView();
	}

	FLoreBranchDiffChangeEventDataView AsBranchDiffChange() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_CHANGE
			? FLoreBranchDiffChangeEventDataView(Event->branch_diff_change)
			: FLoreBranchDiffChangeEventDataView();
	}

	FLoreBranchDiffChangeEndEventDataView AsBranchDiffChangeEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_CHANGE_END
			? FLoreBranchDiffChangeEndEventDataView(Event->branch_diff_change_end)
			: FLoreBranchDiffChangeEndEventDataView();
	}

	FLoreBranchDiffConflictBeginEventDataView AsBranchDiffConflictBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_CONFLICT_BEGIN
			? FLoreBranchDiffConflictBeginEventDataView(Event->branch_diff_conflict_begin)
			: FLoreBranchDiffConflictBeginEventDataView();
	}

	FLoreBranchDiffConflictEventDataView AsBranchDiffConflict() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_CONFLICT
			? FLoreBranchDiffConflictEventDataView(Event->branch_diff_conflict)
			: FLoreBranchDiffConflictEventDataView();
	}

	FLoreBranchDiffConflictEndEventDataView AsBranchDiffConflictEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_CONFLICT_END
			? FLoreBranchDiffConflictEndEventDataView(Event->branch_diff_conflict_end)
			: FLoreBranchDiffConflictEndEventDataView();
	}

	FLoreBranchDiffEndEventDataView AsBranchDiffEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_DIFF_END
			? FLoreBranchDiffEndEventDataView(Event->branch_diff_end)
			: FLoreBranchDiffEndEventDataView();
	}

	FLoreBranchListBeginEventDataView AsBranchListBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_LIST_BEGIN
			? FLoreBranchListBeginEventDataView(Event->branch_list_begin)
			: FLoreBranchListBeginEventDataView();
	}

	FLoreBranchListEntryEventDataView AsBranchListEntry() const
	{
		return GetTag() == LORE_EVENT_BRANCH_LIST_ENTRY
			? FLoreBranchListEntryEventDataView(Event->branch_list_entry)
			: FLoreBranchListEntryEventDataView();
	}

	FLoreBranchListEndEventDataView AsBranchListEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_LIST_END
			? FLoreBranchListEndEventDataView(Event->branch_list_end)
			: FLoreBranchListEndEventDataView();
	}

	FLoreBranchLatestListEntryEventDataView AsBranchLatestListEntry() const
	{
		return GetTag() == LORE_EVENT_BRANCH_LATEST_LIST_ENTRY
			? FLoreBranchLatestListEntryEventDataView(Event->branch_latest_list_entry)
			: FLoreBranchLatestListEntryEventDataView();
	}

	FLoreBranchProtectEventDataView AsBranchProtect() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PROTECT
			? FLoreBranchProtectEventDataView(Event->branch_protect)
			: FLoreBranchProtectEventDataView();
	}

	FLoreBranchUnprotectEventDataView AsBranchUnprotect() const
	{
		return GetTag() == LORE_EVENT_BRANCH_UNPROTECT
			? FLoreBranchUnprotectEventDataView(Event->branch_unprotect)
			: FLoreBranchUnprotectEventDataView();
	}

	FLoreBranchArchiveEventDataView AsBranchArchive() const
	{
		return GetTag() == LORE_EVENT_BRANCH_ARCHIVE
			? FLoreBranchArchiveEventDataView(Event->branch_archive)
			: FLoreBranchArchiveEventDataView();
	}

	FLoreBranchResetEventDataView AsBranchReset() const
	{
		return GetTag() == LORE_EVENT_BRANCH_RESET
			? FLoreBranchResetEventDataView(Event->branch_reset)
			: FLoreBranchResetEventDataView();
	}

	FLoreBranchSwitchBeginEventDataView AsBranchSwitchBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_SWITCH_BEGIN
			? FLoreBranchSwitchBeginEventDataView(Event->branch_switch_begin)
			: FLoreBranchSwitchBeginEventDataView();
	}

	FLoreBranchSwitchEndEventDataView AsBranchSwitchEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_SWITCH_END
			? FLoreBranchSwitchEndEventDataView(Event->branch_switch_end)
			: FLoreBranchSwitchEndEventDataView();
	}

	FLoreBranchMultipleInstanceEventDataView AsBranchMultipleInstance() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MULTIPLE_INSTANCE
			? FLoreBranchMultipleInstanceEventDataView(Event->branch_multiple_instance)
			: FLoreBranchMultipleInstanceEventDataView();
	}

	FLoreRevisionResolveEventDataView AsRevisionResolve() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESOLVE
			? FLoreRevisionResolveEventDataView(Event->revision_resolve)
			: FLoreRevisionResolveEventDataView();
	}

	FLoreBranchPushEventDataView AsBranchPush() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH
			? FLoreBranchPushEventDataView(Event->branch_push)
			: FLoreBranchPushEventDataView();
	}

	FLoreBranchPushBranchCreateBeginEventDataView AsBranchPushBranchCreateBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_BRANCH_CREATE_BEGIN
			? FLoreBranchPushBranchCreateBeginEventDataView(Event->branch_push_branch_create_begin)
			: FLoreBranchPushBranchCreateBeginEventDataView();
	}

	FLoreBranchPushBranchCreateEndEventDataView AsBranchPushBranchCreateEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_BRANCH_CREATE_END
			? FLoreBranchPushBranchCreateEndEventDataView(Event->branch_push_branch_create_end)
			: FLoreBranchPushBranchCreateEndEventDataView();
	}

	FLoreBranchPushRevisionUpdateBeginEventDataView AsBranchPushRevisionUpdateBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_REVISION_UPDATE_BEGIN
			? FLoreBranchPushRevisionUpdateBeginEventDataView(Event->branch_push_revision_update_begin)
			: FLoreBranchPushRevisionUpdateBeginEventDataView();
	}

	FLoreBranchPushRevisionUpdateEndEventDataView AsBranchPushRevisionUpdateEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_REVISION_UPDATE_END
			? FLoreBranchPushRevisionUpdateEndEventDataView(Event->branch_push_revision_update_end)
			: FLoreBranchPushRevisionUpdateEndEventDataView();
	}

	FLoreBranchPushFragmentBeginEventDataView AsBranchPushFragmentBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_FRAGMENT_BEGIN
			? FLoreBranchPushFragmentBeginEventDataView(Event->branch_push_fragment_begin)
			: FLoreBranchPushFragmentBeginEventDataView();
	}

	FLoreBranchPushFragmentProgressEventDataView AsBranchPushFragmentProgress() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_FRAGMENT_PROGRESS
			? FLoreBranchPushFragmentProgressEventDataView(Event->branch_push_fragment_progress)
			: FLoreBranchPushFragmentProgressEventDataView();
	}

	FLoreBranchPushFragmentEndEventDataView AsBranchPushFragmentEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_FRAGMENT_END
			? FLoreBranchPushFragmentEndEventDataView(Event->branch_push_fragment_end)
			: FLoreBranchPushFragmentEndEventDataView();
	}

	FLoreBranchPushStatsEventDataView AsBranchPushStats() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_STATS
			? FLoreBranchPushStatsEventDataView(Event->branch_push_stats)
			: FLoreBranchPushStatsEventDataView();
	}

	FLoreBranchPushRevisionPushBeginEventDataView AsBranchPushRevisionPushBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_BEGIN
			? FLoreBranchPushRevisionPushBeginEventDataView(Event->branch_push_revision_push_begin)
			: FLoreBranchPushRevisionPushBeginEventDataView();
	}

	FLoreBranchPushRevisionPushUpdateEventDataView AsBranchPushRevisionPushUpdate() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_UPDATE
			? FLoreBranchPushRevisionPushUpdateEventDataView(Event->branch_push_revision_push_update)
			: FLoreBranchPushRevisionPushUpdateEventDataView();
	}

	FLoreBranchPushRevisionPushEndEventDataView AsBranchPushRevisionPushEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_PUSH_REVISION_PUSH_END
			? FLoreBranchPushRevisionPushEndEventDataView(Event->branch_push_revision_push_end)
			: FLoreBranchPushRevisionPushEndEventDataView();
	}

	FLoreBranchMergeAbortBeginEventDataView AsBranchMergeAbortBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_ABORT_BEGIN
			? FLoreBranchMergeAbortBeginEventDataView(Event->branch_merge_abort_begin)
			: FLoreBranchMergeAbortBeginEventDataView();
	}

	FLoreBranchMergeAbortEndEventDataView AsBranchMergeAbortEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_ABORT_END
			? FLoreBranchMergeAbortEndEventDataView(Event->branch_merge_abort_end)
			: FLoreBranchMergeAbortEndEventDataView();
	}

	FLoreBranchMergeConflictFileEventDataView AsBranchMergeConflictFile() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_CONFLICT_FILE
			? FLoreBranchMergeConflictFileEventDataView(Event->branch_merge_conflict_file)
			: FLoreBranchMergeConflictFileEventDataView();
	}

	FLoreBranchMergeIntoFileBeginEventDataView AsBranchMergeIntoFileBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_FILE_BEGIN
			? FLoreBranchMergeIntoFileBeginEventDataView(Event->branch_merge_into_file_begin)
			: FLoreBranchMergeIntoFileBeginEventDataView();
	}

	FLoreBranchMergeIntoFileEventDataView AsBranchMergeIntoFile() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_FILE
			? FLoreBranchMergeIntoFileEventDataView(Event->branch_merge_into_file)
			: FLoreBranchMergeIntoFileEventDataView();
	}

	FLoreBranchMergeIntoFileEndEventDataView AsBranchMergeIntoFileEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_FILE_END
			? FLoreBranchMergeIntoFileEndEventDataView(Event->branch_merge_into_file_end)
			: FLoreBranchMergeIntoFileEndEventDataView();
	}

	FLoreBranchMergeIntoFragmentBeginEventDataView AsBranchMergeIntoFragmentBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_BEGIN
			? FLoreBranchMergeIntoFragmentBeginEventDataView(Event->branch_merge_into_fragment_begin)
			: FLoreBranchMergeIntoFragmentBeginEventDataView();
	}

	FLoreBranchMergeIntoFragmentProgressEventDataView AsBranchMergeIntoFragmentProgress() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_PROGRESS
			? FLoreBranchMergeIntoFragmentProgressEventDataView(Event->branch_merge_into_fragment_progress)
			: FLoreBranchMergeIntoFragmentProgressEventDataView();
	}

	FLoreBranchMergeIntoFragmentEndEventDataView AsBranchMergeIntoFragmentEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_FRAGMENT_END
			? FLoreBranchMergeIntoFragmentEndEventDataView(Event->branch_merge_into_fragment_end)
			: FLoreBranchMergeIntoFragmentEndEventDataView();
	}

	FLoreBranchMergeIntoRevisionEventDataView AsBranchMergeIntoRevision() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_REVISION
			? FLoreBranchMergeIntoRevisionEventDataView(Event->branch_merge_into_revision)
			: FLoreBranchMergeIntoRevisionEventDataView();
	}

	FLoreBranchMergeIntoSyncBeginEventDataView AsBranchMergeIntoSyncBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_SYNC_BEGIN
			? FLoreBranchMergeIntoSyncBeginEventDataView(Event->branch_merge_into_sync_begin)
			: FLoreBranchMergeIntoSyncBeginEventDataView();
	}

	FLoreBranchMergeIntoSyncEndEventDataView AsBranchMergeIntoSyncEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_INTO_SYNC_END
			? FLoreBranchMergeIntoSyncEndEventDataView(Event->branch_merge_into_sync_end)
			: FLoreBranchMergeIntoSyncEndEventDataView();
	}

	FLoreBranchMergeLinkSkippedEventDataView AsBranchMergeLinkSkipped() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_LINK_SKIPPED
			? FLoreBranchMergeLinkSkippedEventDataView(Event->branch_merge_link_skipped)
			: FLoreBranchMergeLinkSkippedEventDataView();
	}

	FLoreBranchMergeResolveFileEventDataView AsBranchMergeResolveFile() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_RESOLVE_FILE
			? FLoreBranchMergeResolveFileEventDataView(Event->branch_merge_resolve_file)
			: FLoreBranchMergeResolveFileEventDataView();
	}

	FLoreBranchMergeResolveRevisionEventDataView AsBranchMergeResolveRevision() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_RESOLVE_REVISION
			? FLoreBranchMergeResolveRevisionEventDataView(Event->branch_merge_resolve_revision)
			: FLoreBranchMergeResolveRevisionEventDataView();
	}

	FLoreBranchMergeStartBeginEventDataView AsBranchMergeStartBegin() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_START_BEGIN
			? FLoreBranchMergeStartBeginEventDataView(Event->branch_merge_start_begin)
			: FLoreBranchMergeStartBeginEventDataView();
	}

	FLoreBranchMergeStartEndEventDataView AsBranchMergeStartEnd() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_START_END
			? FLoreBranchMergeStartEndEventDataView(Event->branch_merge_start_end)
			: FLoreBranchMergeStartEndEventDataView();
	}

	FLoreBranchMergeUnresolveFileEventDataView AsBranchMergeUnresolveFile() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_UNRESOLVE_FILE
			? FLoreBranchMergeUnresolveFileEventDataView(Event->branch_merge_unresolve_file)
			: FLoreBranchMergeUnresolveFileEventDataView();
	}

	FLoreBranchMergeUnresolveRevisionEventDataView AsBranchMergeUnresolveRevision() const
	{
		return GetTag() == LORE_EVENT_BRANCH_MERGE_UNRESOLVE_REVISION
			? FLoreBranchMergeUnresolveRevisionEventDataView(Event->branch_merge_unresolve_revision)
			: FLoreBranchMergeUnresolveRevisionEventDataView();
	}

	FLoreLockFileAcquireBeginEventDataView AsLockFileAcquireBegin() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_ACQUIRE_BEGIN
			? FLoreLockFileAcquireBeginEventDataView(Event->lock_file_acquire_begin)
			: FLoreLockFileAcquireBeginEventDataView();
	}

	FLoreLockFileAcquireEventDataView AsLockFileAcquire() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_ACQUIRE
			? FLoreLockFileAcquireEventDataView(Event->lock_file_acquire)
			: FLoreLockFileAcquireEventDataView();
	}

	FLoreLockFileQueryBeginEventDataView AsLockFileQueryBegin() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_QUERY_BEGIN
			? FLoreLockFileQueryBeginEventDataView(Event->lock_file_query_begin)
			: FLoreLockFileQueryBeginEventDataView();
	}

	FLoreLockFileQueryEventDataView AsLockFileQuery() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_QUERY
			? FLoreLockFileQueryEventDataView(Event->lock_file_query)
			: FLoreLockFileQueryEventDataView();
	}

	FLoreLockFileReleaseBeginEventDataView AsLockFileReleaseBegin() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_RELEASE_BEGIN
			? FLoreLockFileReleaseBeginEventDataView(Event->lock_file_release_begin)
			: FLoreLockFileReleaseBeginEventDataView();
	}

	FLoreLockFileReleaseEventDataView AsLockFileRelease() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_RELEASE
			? FLoreLockFileReleaseEventDataView(Event->lock_file_release)
			: FLoreLockFileReleaseEventDataView();
	}

	FLoreLockFileStatusBeginEventDataView AsLockFileStatusBegin() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_STATUS_BEGIN
			? FLoreLockFileStatusBeginEventDataView(Event->lock_file_status_begin)
			: FLoreLockFileStatusBeginEventDataView();
	}

	FLoreLockFileStatusEventDataView AsLockFileStatus() const
	{
		return GetTag() == LORE_EVENT_LOCK_FILE_STATUS
			? FLoreLockFileStatusEventDataView(Event->lock_file_status)
			: FLoreLockFileStatusEventDataView();
	}

	FLoreFileDependencyAddBeginEventDataView AsFileDependencyAddBegin() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_ADD_BEGIN
			? FLoreFileDependencyAddBeginEventDataView(Event->file_dependency_add_begin)
			: FLoreFileDependencyAddBeginEventDataView();
	}

	FLoreFileDependencyAddEntryEventDataView AsFileDependencyAddEntry() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_ADD_ENTRY
			? FLoreFileDependencyAddEntryEventDataView(Event->file_dependency_add_entry)
			: FLoreFileDependencyAddEntryEventDataView();
	}

	FLoreFileDependencyAddEndEventDataView AsFileDependencyAddEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_ADD_END
			? FLoreFileDependencyAddEndEventDataView(Event->file_dependency_add_end)
			: FLoreFileDependencyAddEndEventDataView();
	}

	FLoreFileDependencyRemoveBeginEventDataView AsFileDependencyRemoveBegin() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_REMOVE_BEGIN
			? FLoreFileDependencyRemoveBeginEventDataView(Event->file_dependency_remove_begin)
			: FLoreFileDependencyRemoveBeginEventDataView();
	}

	FLoreFileDependencyRemoveEntryEventDataView AsFileDependencyRemoveEntry() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_REMOVE_ENTRY
			? FLoreFileDependencyRemoveEntryEventDataView(Event->file_dependency_remove_entry)
			: FLoreFileDependencyRemoveEntryEventDataView();
	}

	FLoreFileDependencyRemoveEndEventDataView AsFileDependencyRemoveEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_REMOVE_END
			? FLoreFileDependencyRemoveEndEventDataView(Event->file_dependency_remove_end)
			: FLoreFileDependencyRemoveEndEventDataView();
	}

	FLoreFileDependencyListBeginEventDataView AsFileDependencyListBegin() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_LIST_BEGIN
			? FLoreFileDependencyListBeginEventDataView(Event->file_dependency_list_begin)
			: FLoreFileDependencyListBeginEventDataView();
	}

	FLoreFileDependencyListFileEventDataView AsFileDependencyListFile() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_LIST_FILE
			? FLoreFileDependencyListFileEventDataView(Event->file_dependency_list_file)
			: FLoreFileDependencyListFileEventDataView();
	}

	FLoreFileDependencyListEntryEventDataView AsFileDependencyListEntry() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_LIST_ENTRY
			? FLoreFileDependencyListEntryEventDataView(Event->file_dependency_list_entry)
			: FLoreFileDependencyListEntryEventDataView();
	}

	FLoreFileDependencyListFileEndEventDataView AsFileDependencyListFileEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_LIST_FILE_END
			? FLoreFileDependencyListFileEndEventDataView(Event->file_dependency_list_file_end)
			: FLoreFileDependencyListFileEndEventDataView();
	}

	FLoreFileDependencyListEndEventDataView AsFileDependencyListEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_DEPENDENCY_LIST_END
			? FLoreFileDependencyListEndEventDataView(Event->file_dependency_list_end)
			: FLoreFileDependencyListEndEventDataView();
	}

	FLoreFileDiffEventDataView AsFileDiff() const
	{
		return GetTag() == LORE_EVENT_FILE_DIFF
			? FLoreFileDiffEventDataView(Event->file_diff)
			: FLoreFileDiffEventDataView();
	}

	FLoreFileDumpEventDataView AsFileDump() const
	{
		return GetTag() == LORE_EVENT_FILE_DUMP
			? FLoreFileDumpEventDataView(Event->file_dump)
			: FLoreFileDumpEventDataView();
	}

	FLoreFileHashEventDataView AsFileHash() const
	{
		return GetTag() == LORE_EVENT_FILE_HASH
			? FLoreFileHashEventDataView(Event->file_hash)
			: FLoreFileHashEventDataView();
	}

	FLoreFileHistoryEventDataView AsFileHistory() const
	{
		return GetTag() == LORE_EVENT_FILE_HISTORY
			? FLoreFileHistoryEventDataView(Event->file_history)
			: FLoreFileHistoryEventDataView();
	}

	FLoreFileAuditEventDataView AsFileAudit() const
	{
		return GetTag() == LORE_EVENT_FILE_AUDIT
			? FLoreFileAuditEventDataView(Event->file_audit)
			: FLoreFileAuditEventDataView();
	}

	FLoreFileInfoEventDataView AsFileInfo() const
	{
		return GetTag() == LORE_EVENT_FILE_INFO
			? FLoreFileInfoEventDataView(Event->file_info)
			: FLoreFileInfoEventDataView();
	}

	FLoreFileObliterateEventDataView AsFileObliterate() const
	{
		return GetTag() == LORE_EVENT_FILE_OBLITERATE
			? FLoreFileObliterateEventDataView(Event->file_obliterate)
			: FLoreFileObliterateEventDataView();
	}

	FLoreFileResetBeginEventDataView AsFileResetBegin() const
	{
		return GetTag() == LORE_EVENT_FILE_RESET_BEGIN
			? FLoreFileResetBeginEventDataView(Event->file_reset_begin)
			: FLoreFileResetBeginEventDataView();
	}

	FLoreFileResetProgressEventDataView AsFileResetProgress() const
	{
		return GetTag() == LORE_EVENT_FILE_RESET_PROGRESS
			? FLoreFileResetProgressEventDataView(Event->file_reset_progress)
			: FLoreFileResetProgressEventDataView();
	}

	FLoreFileResetEndEventDataView AsFileResetEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_RESET_END
			? FLoreFileResetEndEventDataView(Event->file_reset_end)
			: FLoreFileResetEndEventDataView();
	}

	FLoreFileResetFileEventDataView AsFileResetFile() const
	{
		return GetTag() == LORE_EVENT_FILE_RESET_FILE
			? FLoreFileResetFileEventDataView(Event->file_reset_file)
			: FLoreFileResetFileEventDataView();
	}

	FLoreFileStageBeginEventDataView AsFileStageBegin() const
	{
		return GetTag() == LORE_EVENT_FILE_STAGE_BEGIN
			? FLoreFileStageBeginEventDataView(Event->file_stage_begin)
			: FLoreFileStageBeginEventDataView();
	}

	FLoreFileStageProgressEventDataView AsFileStageProgress() const
	{
		return GetTag() == LORE_EVENT_FILE_STAGE_PROGRESS
			? FLoreFileStageProgressEventDataView(Event->file_stage_progress)
			: FLoreFileStageProgressEventDataView();
	}

	FLoreFileStageEndEventDataView AsFileStageEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_STAGE_END
			? FLoreFileStageEndEventDataView(Event->file_stage_end)
			: FLoreFileStageEndEventDataView();
	}

	FLoreFileStageRevisionEventDataView AsFileStageRevision() const
	{
		return GetTag() == LORE_EVENT_FILE_STAGE_REVISION
			? FLoreFileStageRevisionEventDataView(Event->file_stage_revision)
			: FLoreFileStageRevisionEventDataView();
	}

	FLoreFileStageFileEventDataView AsFileStageFile() const
	{
		return GetTag() == LORE_EVENT_FILE_STAGE_FILE
			? FLoreFileStageFileEventDataView(Event->file_stage_file)
			: FLoreFileStageFileEventDataView();
	}

	FLoreFileUnstageBeginEventDataView AsFileUnstageBegin() const
	{
		return GetTag() == LORE_EVENT_FILE_UNSTAGE_BEGIN
			? FLoreFileUnstageBeginEventDataView(Event->file_unstage_begin)
			: FLoreFileUnstageBeginEventDataView();
	}

	FLoreFileUnstageProgressEventDataView AsFileUnstageProgress() const
	{
		return GetTag() == LORE_EVENT_FILE_UNSTAGE_PROGRESS
			? FLoreFileUnstageProgressEventDataView(Event->file_unstage_progress)
			: FLoreFileUnstageProgressEventDataView();
	}

	FLoreFileUnstageEndEventDataView AsFileUnstageEnd() const
	{
		return GetTag() == LORE_EVENT_FILE_UNSTAGE_END
			? FLoreFileUnstageEndEventDataView(Event->file_unstage_end)
			: FLoreFileUnstageEndEventDataView();
	}

	FLoreFileUnstageRevisionEventDataView AsFileUnstageRevision() const
	{
		return GetTag() == LORE_EVENT_FILE_UNSTAGE_REVISION
			? FLoreFileUnstageRevisionEventDataView(Event->file_unstage_revision)
			: FLoreFileUnstageRevisionEventDataView();
	}

	FLoreFileUnstageFileEventDataView AsFileUnstageFile() const
	{
		return GetTag() == LORE_EVENT_FILE_UNSTAGE_FILE
			? FLoreFileUnstageFileEventDataView(Event->file_unstage_file)
			: FLoreFileUnstageFileEventDataView();
	}

	FLoreFileWriteEventDataView AsFileWrite() const
	{
		return GetTag() == LORE_EVENT_FILE_WRITE
			? FLoreFileWriteEventDataView(Event->file_write)
			: FLoreFileWriteEventDataView();
	}

	FLoreFilterExcludeEventDataView AsFilterExclude() const
	{
		return GetTag() == LORE_EVENT_FILTER_EXCLUDE
			? FLoreFilterExcludeEventDataView(Event->filter_exclude)
			: FLoreFilterExcludeEventDataView();
	}

	FLoreFragmentWriteEventDataView AsFragmentWrite() const
	{
		return GetTag() == LORE_EVENT_FRAGMENT_WRITE
			? FLoreFragmentWriteEventDataView(Event->fragment_write)
			: FLoreFragmentWriteEventDataView();
	}

	FLoreMetadataEventDataView AsMetadata() const
	{
		return GetTag() == LORE_EVENT_METADATA
			? FLoreMetadataEventDataView(Event->metadata)
			: FLoreMetadataEventDataView();
	}

	FLoreMetadataClearFileEventDataView AsMetadataClearFile() const
	{
		return GetTag() == LORE_EVENT_METADATA_CLEAR_FILE
			? FLoreMetadataClearFileEventDataView(Event->metadata_clear_file)
			: FLoreMetadataClearFileEventDataView();
	}

	FLorePathIgnoreEventDataView AsPathIgnore() const
	{
		return GetTag() == LORE_EVENT_PATH_IGNORE
			? FLorePathIgnoreEventDataView(Event->path_ignore)
			: FLorePathIgnoreEventDataView();
	}

	FLoreRepositoryCloneBeginEventDataView AsRepositoryCloneBegin() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_CLONE_BEGIN
			? FLoreRepositoryCloneBeginEventDataView(Event->repository_clone_begin)
			: FLoreRepositoryCloneBeginEventDataView();
	}

	FLoreRepositoryCloneEndEventDataView AsRepositoryCloneEnd() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_CLONE_END
			? FLoreRepositoryCloneEndEventDataView(Event->repository_clone_end)
			: FLoreRepositoryCloneEndEventDataView();
	}

	FLoreRepositoryCloneProgressEventDataView AsRepositoryCloneProgress() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_CLONE_PROGRESS
			? FLoreRepositoryCloneProgressEventDataView(Event->repository_clone_progress)
			: FLoreRepositoryCloneProgressEventDataView();
	}

	FLoreDependencyResolveBeginEventDataView AsDependencyResolveBegin() const
	{
		return GetTag() == LORE_EVENT_DEPENDENCY_RESOLVE_BEGIN
			? FLoreDependencyResolveBeginEventDataView(Event->dependency_resolve_begin)
			: FLoreDependencyResolveBeginEventDataView();
	}

	FLoreDependencyResolveItemEventDataView AsDependencyResolveItem() const
	{
		return GetTag() == LORE_EVENT_DEPENDENCY_RESOLVE_ITEM
			? FLoreDependencyResolveItemEventDataView(Event->dependency_resolve_item)
			: FLoreDependencyResolveItemEventDataView();
	}

	FLoreDependencyResolveEndEventDataView AsDependencyResolveEnd() const
	{
		return GetTag() == LORE_EVENT_DEPENDENCY_RESOLVE_END
			? FLoreDependencyResolveEndEventDataView(Event->dependency_resolve_end)
			: FLoreDependencyResolveEndEventDataView();
	}

	FLoreRepositoryConfigGetEventDataView AsRepositoryConfigGet() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_CONFIG_GET
			? FLoreRepositoryConfigGetEventDataView(Event->repository_config_get)
			: FLoreRepositoryConfigGetEventDataView();
	}

	FLoreRepositoryCreateEventDataView AsRepositoryCreate() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_CREATE
			? FLoreRepositoryCreateEventDataView(Event->repository_create)
			: FLoreRepositoryCreateEventDataView();
	}

	FLoreRepositoryDataEventDataView AsRepositoryData() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_DATA
			? FLoreRepositoryDataEventDataView(Event->repository_data)
			: FLoreRepositoryDataEventDataView();
	}

	FLoreRepositoryDumpBeginEventDataView AsRepositoryDumpBegin() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_DUMP_BEGIN
			? FLoreRepositoryDumpBeginEventDataView(Event->repository_dump_begin)
			: FLoreRepositoryDumpBeginEventDataView();
	}

	FLoreRepositoryDumpEndEventDataView AsRepositoryDumpEnd() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_DUMP_END
			? FLoreRepositoryDumpEndEventDataView(Event->repository_dump_end)
			: FLoreRepositoryDumpEndEventDataView();
	}

	FLoreRepositoryInstanceEventDataView AsRepositoryInstance() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_INSTANCE
			? FLoreRepositoryInstanceEventDataView(Event->repository_instance)
			: FLoreRepositoryInstanceEventDataView();
	}

	FLoreRepositoryInstanceDeleteBeginEventDataView AsInstanceDeleteBegin() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_INSTANCE_DELETE_BEGIN
			? FLoreRepositoryInstanceDeleteBeginEventDataView(Event->repository_instance_delete_begin)
			: FLoreRepositoryInstanceDeleteBeginEventDataView();
	}

	FLoreRepositoryInstanceDeleteProgressEventDataView AsInstanceDeleteProgress() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_INSTANCE_DELETE_PROGRESS
			? FLoreRepositoryInstanceDeleteProgressEventDataView(Event->repository_instance_delete_progress)
			: FLoreRepositoryInstanceDeleteProgressEventDataView();
	}

	FLoreRepositoryInstanceDeleteCompleteEventDataView AsInstanceDeleteComplete() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_INSTANCE_DELETE_COMPLETE
			? FLoreRepositoryInstanceDeleteCompleteEventDataView(Event->repository_instance_delete_complete)
			: FLoreRepositoryInstanceDeleteCompleteEventDataView();
	}

	FLoreRepositoryInstanceMoveBeginEventDataView AsInstanceMoveBegin() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_INSTANCE_MOVE_BEGIN
			? FLoreRepositoryInstanceMoveBeginEventDataView(Event->repository_instance_move_begin)
			: FLoreRepositoryInstanceMoveBeginEventDataView();
	}

	FLoreRepositoryInstanceMoveCompleteEventDataView AsInstanceMoveComplete() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_INSTANCE_MOVE_COMPLETE
			? FLoreRepositoryInstanceMoveCompleteEventDataView(Event->repository_instance_move_complete)
			: FLoreRepositoryInstanceMoveCompleteEventDataView();
	}

	FLoreRepositoryListEntryEventDataView AsRepositoryListEntry() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_LIST_ENTRY
			? FLoreRepositoryListEntryEventDataView(Event->repository_list_entry)
			: FLoreRepositoryListEntryEventDataView();
	}

	FLoreRepositoryStateDumpEventDataView AsRepositoryStateDump() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STATE_DUMP
			? FLoreRepositoryStateDumpEventDataView(Event->repository_state_dump)
			: FLoreRepositoryStateDumpEventDataView();
	}

	FLoreRepositoryStateDumpNodeEventDataView AsRepositoryStateDumpNode() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STATE_DUMP_NODE
			? FLoreRepositoryStateDumpNodeEventDataView(Event->repository_state_dump_node)
			: FLoreRepositoryStateDumpNodeEventDataView();
	}

	FLoreRepositoryStatusCountEventDataView AsRepositoryStatusCount() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STATUS_COUNT
			? FLoreRepositoryStatusCountEventDataView(Event->repository_status_count)
			: FLoreRepositoryStatusCountEventDataView();
	}

	FLoreRepositoryStatusFileEventDataView AsRepositoryStatusFile() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STATUS_FILE
			? FLoreRepositoryStatusFileEventDataView(Event->repository_status_file)
			: FLoreRepositoryStatusFileEventDataView();
	}

	FLoreRepositoryStatusRevisionEventDataView AsRepositoryStatusRevision() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STATUS_REVISION
			? FLoreRepositoryStatusRevisionEventDataView(Event->repository_status_revision)
			: FLoreRepositoryStatusRevisionEventDataView();
	}

	FLoreRepositoryStatusSummaryEventDataView AsRepositoryStatusSummary() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STATUS_SUMMARY
			? FLoreRepositoryStatusSummaryEventDataView(Event->repository_status_summary)
			: FLoreRepositoryStatusSummaryEventDataView();
	}

	FLoreRepositoryStoreImmutableQueryEventDataView AsRepositoryStoreImmutableQuery() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_STORE_IMMUTABLE_QUERY
			? FLoreRepositoryStoreImmutableQueryEventDataView(Event->repository_store_immutable_query)
			: FLoreRepositoryStoreImmutableQueryEventDataView();
	}

	FLoreRepositoryVerifyFragmentEventDataView AsRepositoryVerifyFragment() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT
			? FLoreRepositoryVerifyFragmentEventDataView(Event->repository_verify_fragment)
			: FLoreRepositoryVerifyFragmentEventDataView();
	}

	/**
	 * The match as an event of its own, which is a separate thing from the matches carried inside a
	 * LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT.
	 */
	FLoreRepositoryVerifyFragmentMatchEventDataView AsRepositoryVerifyFragmentMatch() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT_MATCH
			? FLoreRepositoryVerifyFragmentMatchEventDataView(Event->repository_verify_fragment_match)
			: FLoreRepositoryVerifyFragmentMatchEventDataView();
	}

	FLoreRepositoryVerifyFragmentRemoteEventDataView AsRepositoryVerifyFragmentRemote() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_VERIFY_FRAGMENT_REMOTE
			? FLoreRepositoryVerifyFragmentRemoteEventDataView(Event->repository_verify_fragment_remote)
			: FLoreRepositoryVerifyFragmentRemoteEventDataView();
	}

	FLoreRepositoryVerifyStateBeginEventDataView AsRepositoryVerifyStateBegin() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_VERIFY_STATE_BEGIN
			? FLoreRepositoryVerifyStateBeginEventDataView(Event->repository_verify_state_begin)
			: FLoreRepositoryVerifyStateBeginEventDataView();
	}

	FLoreRepositoryVerifyStateEndEventDataView AsRepositoryVerifyStateEnd() const
	{
		return GetTag() == LORE_EVENT_REPOSITORY_VERIFY_STATE_END
			? FLoreRepositoryVerifyStateEndEventDataView(Event->repository_verify_state_end)
			: FLoreRepositoryVerifyStateEndEventDataView();
	}

	FLoreRevisionCommitBeginEventDataView AsRevisionCommitBegin() const
	{
		return GetTag() == LORE_EVENT_REVISION_COMMIT_BEGIN
			? FLoreRevisionCommitBeginEventDataView(Event->revision_commit_begin)
			: FLoreRevisionCommitBeginEventDataView();
	}

	FLoreRevisionCommitProgressEventDataView AsRevisionCommitProgress() const
	{
		return GetTag() == LORE_EVENT_REVISION_COMMIT_PROGRESS
			? FLoreRevisionCommitProgressEventDataView(Event->revision_commit_progress)
			: FLoreRevisionCommitProgressEventDataView();
	}

	FLoreRevisionCommitEndEventDataView AsRevisionCommitEnd() const
	{
		return GetTag() == LORE_EVENT_REVISION_COMMIT_END
			? FLoreRevisionCommitEndEventDataView(Event->revision_commit_end)
			: FLoreRevisionCommitEndEventDataView();
	}

	FLoreRevisionCommitRevisionEventDataView AsRevisionCommitRevision() const
	{
		return GetTag() == LORE_EVENT_REVISION_COMMIT_REVISION
			? FLoreRevisionCommitRevisionEventDataView(Event->revision_commit_revision)
			: FLoreRevisionCommitRevisionEventDataView();
	}

	FLoreRevisionCommitStatsEventDataView AsRevisionCommitStats() const
	{
		return GetTag() == LORE_EVENT_REVISION_COMMIT_STATS
			? FLoreRevisionCommitStatsEventDataView(Event->revision_commit_stats)
			: FLoreRevisionCommitStatsEventDataView();
	}

	FLoreRevisionSyncFileEventDataView AsRevisionSyncFile() const
	{
		return GetTag() == LORE_EVENT_REVISION_SYNC_FILE
			? FLoreRevisionSyncFileEventDataView(Event->revision_sync_file)
			: FLoreRevisionSyncFileEventDataView();
	}

	FLoreRevisionSyncProgressEventDataView AsRevisionSyncProgress() const
	{
		return GetTag() == LORE_EVENT_REVISION_SYNC_PROGRESS
			? FLoreRevisionSyncProgressEventDataView(Event->revision_sync_progress)
			: FLoreRevisionSyncProgressEventDataView();
	}

	FLoreRevisionSyncRevisionEventDataView AsRevisionSyncRevision() const
	{
		return GetTag() == LORE_EVENT_REVISION_SYNC_REVISION
			? FLoreRevisionSyncRevisionEventDataView(Event->revision_sync_revision)
			: FLoreRevisionSyncRevisionEventDataView();
	}

	FLoreRevisionSyncTargetEventDataView AsRevisionSyncTarget() const
	{
		return GetTag() == LORE_EVENT_REVISION_SYNC_TARGET
			? FLoreRevisionSyncTargetEventDataView(Event->revision_sync_target)
			: FLoreRevisionSyncTargetEventDataView();
	}

	FLoreRevisionInfoEventDataView AsRevisionInfo() const
	{
		return GetTag() == LORE_EVENT_REVISION_INFO
			? FLoreRevisionInfoEventDataView(Event->revision_info)
			: FLoreRevisionInfoEventDataView();
	}

	FLoreRevisionInfoDeltaEventDataView AsRevisionInfoDelta() const
	{
		return GetTag() == LORE_EVENT_REVISION_INFO_DELTA
			? FLoreRevisionInfoDeltaEventDataView(Event->revision_info_delta)
			: FLoreRevisionInfoDeltaEventDataView();
	}

	FLoreRevisionDiffFileEventDataView AsRevisionDiffFile() const
	{
		return GetTag() == LORE_EVENT_REVISION_DIFF_FILE
			? FLoreRevisionDiffFileEventDataView(Event->revision_diff_file)
			: FLoreRevisionDiffFileEventDataView();
	}

	FLoreRevisionFindEventDataView AsRevisionFind() const
	{
		return GetTag() == LORE_EVENT_REVISION_FIND
			? FLoreRevisionFindEventDataView(Event->revision_find)
			: FLoreRevisionFindEventDataView();
	}

	FLoreRevisionHistoryEventDataView AsRevisionHistory() const
	{
		return GetTag() == LORE_EVENT_REVISION_HISTORY
			? FLoreRevisionHistoryEventDataView(Event->revision_history)
			: FLoreRevisionHistoryEventDataView();
	}

	FLoreRevisionHistoryEntryEventDataView AsRevisionHistoryEntry() const
	{
		return GetTag() == LORE_EVENT_REVISION_HISTORY_ENTRY
			? FLoreRevisionHistoryEntryEventDataView(Event->revision_history_entry)
			: FLoreRevisionHistoryEntryEventDataView();
	}

	FLoreRevisionRestoreFileBeginEventDataView AsRevisionRestoreFileBegin() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_FILE_BEGIN
			? FLoreRevisionRestoreFileBeginEventDataView(Event->revision_restore_file_begin)
			: FLoreRevisionRestoreFileBeginEventDataView();
	}

	FLoreRevisionRestoreFileEventDataView AsRevisionRestoreFile() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_FILE
			? FLoreRevisionRestoreFileEventDataView(Event->revision_restore_file)
			: FLoreRevisionRestoreFileEventDataView();
	}

	FLoreRevisionRestoreFileEndEventDataView AsRevisionRestoreFileEnd() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_FILE_END
			? FLoreRevisionRestoreFileEndEventDataView(Event->revision_restore_file_end)
			: FLoreRevisionRestoreFileEndEventDataView();
	}

	FLoreRevisionRestoreFragmentBeginEventDataView AsRevisionRestoreFragmentBegin() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_FRAGMENT_BEGIN
			? FLoreRevisionRestoreFragmentBeginEventDataView(Event->revision_restore_fragment_begin)
			: FLoreRevisionRestoreFragmentBeginEventDataView();
	}

	FLoreRevisionRestoreFragmentProgressEventDataView AsRevisionRestoreFragmentProgress() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_FRAGMENT_PROGRESS
			? FLoreRevisionRestoreFragmentProgressEventDataView(Event->revision_restore_fragment_progress)
			: FLoreRevisionRestoreFragmentProgressEventDataView();
	}

	FLoreRevisionRestoreFragmentEndEventDataView AsRevisionRestoreFragmentEnd() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_FRAGMENT_END
			? FLoreRevisionRestoreFragmentEndEventDataView(Event->revision_restore_fragment_end)
			: FLoreRevisionRestoreFragmentEndEventDataView();
	}

	FLoreRevisionRestoreRevisionEventDataView AsRevisionRestoreRevision() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_REVISION
			? FLoreRevisionRestoreRevisionEventDataView(Event->revision_restore_revision)
			: FLoreRevisionRestoreRevisionEventDataView();
	}

	FLoreRevisionRestoreSyncBeginEventDataView AsRevisionRestoreSyncBegin() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_SYNC_BEGIN
			? FLoreRevisionRestoreSyncBeginEventDataView(Event->revision_restore_sync_begin)
			: FLoreRevisionRestoreSyncBeginEventDataView();
	}

	FLoreRevisionRestoreSyncEndEventDataView AsRevisionRestoreSyncEnd() const
	{
		return GetTag() == LORE_EVENT_REVISION_RESTORE_SYNC_END
			? FLoreRevisionRestoreSyncEndEventDataView(Event->revision_restore_sync_end)
			: FLoreRevisionRestoreSyncEndEventDataView();
	}

	FLoreMetadataClearRevisionEventDataView AsMetadataClearRevision() const
	{
		return GetTag() == LORE_EVENT_METADATA_CLEAR_REVISION
			? FLoreMetadataClearRevisionEventDataView(Event->metadata_clear_revision)
			: FLoreMetadataClearRevisionEventDataView();
	}

	FLoreRevertStartBeginEventDataView AsRevertStartBegin() const
	{
		return GetTag() == LORE_EVENT_REVERT_START_BEGIN
			? FLoreRevertStartBeginEventDataView(Event->revert_start_begin)
			: FLoreRevertStartBeginEventDataView();
	}

	FLoreRevertStartEndEventDataView AsRevertStartEnd() const
	{
		return GetTag() == LORE_EVENT_REVERT_START_END
			? FLoreRevertStartEndEventDataView(Event->revert_start_end)
			: FLoreRevertStartEndEventDataView();
	}

	FLoreRevertConflictFileEventDataView AsRevertConflictFile() const
	{
		return GetTag() == LORE_EVENT_REVERT_CONFLICT_FILE
			? FLoreRevertConflictFileEventDataView(Event->revert_conflict_file)
			: FLoreRevertConflictFileEventDataView();
	}

	FLoreRevertAbortBeginEventDataView AsRevertAbortBegin() const
	{
		return GetTag() == LORE_EVENT_REVERT_ABORT_BEGIN
			? FLoreRevertAbortBeginEventDataView(Event->revert_abort_begin)
			: FLoreRevertAbortBeginEventDataView();
	}

	FLoreRevertAbortEndEventDataView AsRevertAbortEnd() const
	{
		return GetTag() == LORE_EVENT_REVERT_ABORT_END
			? FLoreRevertAbortEndEventDataView(Event->revert_abort_end)
			: FLoreRevertAbortEndEventDataView();
	}

	FLoreRevertUnresolveFileEventDataView AsRevertUnresolveFile() const
	{
		return GetTag() == LORE_EVENT_REVERT_UNRESOLVE_FILE
			? FLoreRevertUnresolveFileEventDataView(Event->revert_unresolve_file)
			: FLoreRevertUnresolveFileEventDataView();
	}

	FLoreRevertUnresolveRevisionEventDataView AsRevertUnresolveRevision() const
	{
		return GetTag() == LORE_EVENT_REVERT_UNRESOLVE_REVISION
			? FLoreRevertUnresolveRevisionEventDataView(Event->revert_unresolve_revision)
			: FLoreRevertUnresolveRevisionEventDataView();
	}

	FLoreRevertResolveFileEventDataView AsRevertResolveFile() const
	{
		return GetTag() == LORE_EVENT_REVERT_RESOLVE_FILE
			? FLoreRevertResolveFileEventDataView(Event->revert_resolve_file)
			: FLoreRevertResolveFileEventDataView();
	}

	FLoreRevertResolveRevisionEventDataView AsRevertResolveRevision() const
	{
		return GetTag() == LORE_EVENT_REVERT_RESOLVE_REVISION
			? FLoreRevertResolveRevisionEventDataView(Event->revert_resolve_revision)
			: FLoreRevertResolveRevisionEventDataView();
	}

	FLoreRevisionBisectEventDataView AsRevisionBisect() const
	{
		return GetTag() == LORE_EVENT_REVISION_BISECT
			? FLoreRevisionBisectEventDataView(Event->revision_bisect)
			: FLoreRevisionBisectEventDataView();
	}

	FLoreCherryPickStartBeginEventDataView AsCherryPickStartBegin() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_START_BEGIN
			? FLoreCherryPickStartBeginEventDataView(Event->cherry_pick_start_begin)
			: FLoreCherryPickStartBeginEventDataView();
	}

	FLoreCherryPickStartEndEventDataView AsCherryPickStartEnd() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_START_END
			? FLoreCherryPickStartEndEventDataView(Event->cherry_pick_start_end)
			: FLoreCherryPickStartEndEventDataView();
	}

	FLoreCherryPickConflictFileEventDataView AsCherryPickConflictFile() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_CONFLICT_FILE
			? FLoreCherryPickConflictFileEventDataView(Event->cherry_pick_conflict_file)
			: FLoreCherryPickConflictFileEventDataView();
	}

	FLoreCherryPickAbortBeginEventDataView AsCherryPickAbortBegin() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_ABORT_BEGIN
			? FLoreCherryPickAbortBeginEventDataView(Event->cherry_pick_abort_begin)
			: FLoreCherryPickAbortBeginEventDataView();
	}

	FLoreCherryPickAbortEndEventDataView AsCherryPickAbortEnd() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_ABORT_END
			? FLoreCherryPickAbortEndEventDataView(Event->cherry_pick_abort_end)
			: FLoreCherryPickAbortEndEventDataView();
	}

	FLoreCherryPickUnresolveFileEventDataView AsCherryPickUnresolveFile() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_UNRESOLVE_FILE
			? FLoreCherryPickUnresolveFileEventDataView(Event->cherry_pick_unresolve_file)
			: FLoreCherryPickUnresolveFileEventDataView();
	}

	FLoreCherryPickUnresolveRevisionEventDataView AsCherryPickUnresolveRevision() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_UNRESOLVE_REVISION
			? FLoreCherryPickUnresolveRevisionEventDataView(Event->cherry_pick_unresolve_revision)
			: FLoreCherryPickUnresolveRevisionEventDataView();
	}

	FLoreCherryPickResolveFileEventDataView AsCherryPickResolveFile() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_RESOLVE_FILE
			? FLoreCherryPickResolveFileEventDataView(Event->cherry_pick_resolve_file)
			: FLoreCherryPickResolveFileEventDataView();
	}

	FLoreCherryPickResolveRevisionEventDataView AsCherryPickResolveRevision() const
	{
		return GetTag() == LORE_EVENT_CHERRY_PICK_RESOLVE_REVISION
			? FLoreCherryPickResolveRevisionEventDataView(Event->cherry_pick_resolve_revision)
			: FLoreCherryPickResolveRevisionEventDataView();
	}

	FLoreRevisionTreeLoadedEventDataView AsRevisionTreeLoaded() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_LOADED
			? FLoreRevisionTreeLoadedEventDataView(Event->revision_tree_loaded)
			: FLoreRevisionTreeLoadedEventDataView();
	}

	FLoreRevisionTreeResolvePathCompleteEventDataView AsRevisionTreeResolvePathComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_RESOLVE_PATH_COMPLETE
			? FLoreRevisionTreeResolvePathCompleteEventDataView(Event->revision_tree_resolve_path_complete)
			: FLoreRevisionTreeResolvePathCompleteEventDataView();
	}

	FLoreRevisionTreeChildEventDataView AsRevisionTreeChild() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_CHILD
			? FLoreRevisionTreeChildEventDataView(Event->revision_tree_child)
			: FLoreRevisionTreeChildEventDataView();
	}

	FLoreRevisionTreeNodeInfoEventDataView AsRevisionTreeNodeInfo() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_NODE_INFO
			? FLoreRevisionTreeNodeInfoEventDataView(Event->revision_tree_node_info)
			: FLoreRevisionTreeNodeInfoEventDataView();
	}

	FLoreRevisionTreeNodePathEventDataView AsRevisionTreeNodePath() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_NODE_PATH
			? FLoreRevisionTreeNodePathEventDataView(Event->revision_tree_node_path)
			: FLoreRevisionTreeNodePathEventDataView();
	}

	FLoreRevisionTreeAddCompleteEventDataView AsRevisionTreeAddComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_ADD_COMPLETE
			? FLoreRevisionTreeAddCompleteEventDataView(Event->revision_tree_add_complete)
			: FLoreRevisionTreeAddCompleteEventDataView();
	}

	FLoreRevisionTreeDeleteCompleteEventDataView AsRevisionTreeDeleteComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_DELETE_COMPLETE
			? FLoreRevisionTreeDeleteCompleteEventDataView(Event->revision_tree_delete_complete)
			: FLoreRevisionTreeDeleteCompleteEventDataView();
	}

	FLoreRevisionTreeModifyCompleteEventDataView AsRevisionTreeModifyComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_MODIFY_COMPLETE
			? FLoreRevisionTreeModifyCompleteEventDataView(Event->revision_tree_modify_complete)
			: FLoreRevisionTreeModifyCompleteEventDataView();
	}

	FLoreRevisionTreeMoveCompleteEventDataView AsRevisionTreeMoveComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_MOVE_COMPLETE
			? FLoreRevisionTreeMoveCompleteEventDataView(Event->revision_tree_move_complete)
			: FLoreRevisionTreeMoveCompleteEventDataView();
	}

	FLoreRevisionTreeMetadataSetCompleteEventDataView AsRevisionTreeMetadataSetComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_METADATA_SET_COMPLETE
			? FLoreRevisionTreeMetadataSetCompleteEventDataView(Event->revision_tree_metadata_set_complete)
			: FLoreRevisionTreeMetadataSetCompleteEventDataView();
	}

	FLoreRevisionTreeMetadataGetCompleteEventDataView AsRevisionTreeMetadataGetComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_METADATA_GET_COMPLETE
			? FLoreRevisionTreeMetadataGetCompleteEventDataView(Event->revision_tree_metadata_get_complete)
			: FLoreRevisionTreeMetadataGetCompleteEventDataView();
	}

	FLoreRevisionTreeMetadataClearCompleteEventDataView AsRevisionTreeMetadataClearComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_METADATA_CLEAR_COMPLETE
			? FLoreRevisionTreeMetadataClearCompleteEventDataView(Event->revision_tree_metadata_clear_complete)
			: FLoreRevisionTreeMetadataClearCompleteEventDataView();
	}

	FLoreRevisionTreeCommitCompleteEventDataView AsRevisionTreeCommitComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_COMMIT_COMPLETE
			? FLoreRevisionTreeCommitCompleteEventDataView(Event->revision_tree_commit_complete)
			: FLoreRevisionTreeCommitCompleteEventDataView();
	}

	FLoreRevisionTreeCloseCompleteEventDataView AsRevisionTreeCloseComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_CLOSE_COMPLETE
			? FLoreRevisionTreeCloseCompleteEventDataView(Event->revision_tree_close_complete)
			: FLoreRevisionTreeCloseCompleteEventDataView();
	}

	FLoreRevisionTreeListChildrenBeginEventDataView AsRevisionTreeListChildrenBegin() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_LIST_CHILDREN_BEGIN
			? FLoreRevisionTreeListChildrenBeginEventDataView(Event->revision_tree_list_children_begin)
			: FLoreRevisionTreeListChildrenBeginEventDataView();
	}

	FLoreRevisionTreeInfoEventDataView AsRevisionTreeInfo() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_INFO
			? FLoreRevisionTreeInfoEventDataView(Event->revision_tree_info)
			: FLoreRevisionTreeInfoEventDataView();
	}

	FLoreRevisionTreeBatchCompleteEventDataView AsRevisionTreeBatchComplete() const
	{
		return GetTag() == LORE_EVENT_REVISION_TREE_BATCH_COMPLETE
			? FLoreRevisionTreeBatchCompleteEventDataView(Event->revision_tree_batch_complete)
			: FLoreRevisionTreeBatchCompleteEventDataView();
	}

	FLoreStorageOpenedEventDataView AsStorageOpened() const
	{
		return GetTag() == LORE_EVENT_STORAGE_OPENED
			? FLoreStorageOpenedEventDataView(Event->storage_opened)
			: FLoreStorageOpenedEventDataView();
	}

	FLoreStoragePutItemCompleteEventDataView AsStoragePutItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_PUT_ITEM_COMPLETE
			? FLoreStoragePutItemCompleteEventDataView(Event->storage_put_item_complete)
			: FLoreStoragePutItemCompleteEventDataView();
	}

	FLoreStorageGetHeaderEventDataView AsStorageGetHeader() const
	{
		return GetTag() == LORE_EVENT_STORAGE_GET_HEADER
			? FLoreStorageGetHeaderEventDataView(Event->storage_get_header)
			: FLoreStorageGetHeaderEventDataView();
	}

	FLoreStorageGetDataEventDataView AsStorageGetData() const
	{
		return GetTag() == LORE_EVENT_STORAGE_GET_DATA
			? FLoreStorageGetDataEventDataView(Event->storage_get_data)
			: FLoreStorageGetDataEventDataView();
	}

	FLoreStorageGetFragmentEventDataView AsStorageGetFragment() const
	{
		return GetTag() == LORE_EVENT_STORAGE_GET_FRAGMENT
			? FLoreStorageGetFragmentEventDataView(Event->storage_get_fragment)
			: FLoreStorageGetFragmentEventDataView();
	}

	FLoreStorageGetItemCompleteEventDataView AsStorageGetItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_GET_ITEM_COMPLETE
			? FLoreStorageGetItemCompleteEventDataView(Event->storage_get_item_complete)
			: FLoreStorageGetItemCompleteEventDataView();
	}

	FLoreStorageGetMetadataItemCompleteEventDataView AsStorageGetMetadataItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_GET_METADATA_ITEM_COMPLETE
			? FLoreStorageGetMetadataItemCompleteEventDataView(Event->storage_get_metadata_item_complete)
			: FLoreStorageGetMetadataItemCompleteEventDataView();
	}

	FLoreStorageCopyItemCompleteEventDataView AsStorageCopyItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_COPY_ITEM_COMPLETE
			? FLoreStorageCopyItemCompleteEventDataView(Event->storage_copy_item_complete)
			: FLoreStorageCopyItemCompleteEventDataView();
	}

	FLoreStorageObliterateItemCompleteEventDataView AsStorageObliterateItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_OBLITERATE_ITEM_COMPLETE
			? FLoreStorageObliterateItemCompleteEventDataView(Event->storage_obliterate_item_complete)
			: FLoreStorageObliterateItemCompleteEventDataView();
	}

	FLoreStorageUploadItemCompleteEventDataView AsStorageUploadItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_UPLOAD_ITEM_COMPLETE
			? FLoreStorageUploadItemCompleteEventDataView(Event->storage_upload_item_complete)
			: FLoreStorageUploadItemCompleteEventDataView();
	}

	FLoreStorageMutableLoadItemCompleteEventDataView AsStorageMutableLoadItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_MUTABLE_LOAD_ITEM_COMPLETE
			? FLoreStorageMutableLoadItemCompleteEventDataView(Event->storage_mutable_load_item_complete)
			: FLoreStorageMutableLoadItemCompleteEventDataView();
	}

	FLoreStorageMutableStoreItemCompleteEventDataView AsStorageMutableStoreItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_MUTABLE_STORE_ITEM_COMPLETE
			? FLoreStorageMutableStoreItemCompleteEventDataView(Event->storage_mutable_store_item_complete)
			: FLoreStorageMutableStoreItemCompleteEventDataView();
	}

	FLoreStorageMutableCompareAndSwapItemCompleteEventDataView AsStorageMutableCompareAndSwapItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_MUTABLE_COMPARE_AND_SWAP_ITEM_COMPLETE
			? FLoreStorageMutableCompareAndSwapItemCompleteEventDataView(Event->storage_mutable_compare_and_swap_item_complete)
			: FLoreStorageMutableCompareAndSwapItemCompleteEventDataView();
	}

	FLoreStorageMutableListEntryEventDataView AsStorageMutableListEntry() const
	{
		return GetTag() == LORE_EVENT_STORAGE_MUTABLE_LIST_ENTRY
			? FLoreStorageMutableListEntryEventDataView(Event->storage_mutable_list_entry)
			: FLoreStorageMutableListEntryEventDataView();
	}

	FLoreStorageMutableListItemCompleteEventDataView AsStorageMutableListItemComplete() const
	{
		return GetTag() == LORE_EVENT_STORAGE_MUTABLE_LIST_ITEM_COMPLETE
			? FLoreStorageMutableListItemCompleteEventDataView(Event->storage_mutable_list_item_complete)
			: FLoreStorageMutableListItemCompleteEventDataView();
	}

	FLoreEvictionBeginEventDataView AsEvictionBegin() const
	{
		return GetTag() == LORE_EVENT_EVICTION_BEGIN
			? FLoreEvictionBeginEventDataView(Event->eviction_begin)
			: FLoreEvictionBeginEventDataView();
	}

	FLoreEvictionProgressEventDataView AsEvictionProgress() const
	{
		return GetTag() == LORE_EVENT_EVICTION_PROGRESS
			? FLoreEvictionProgressEventDataView(Event->eviction_progress)
			: FLoreEvictionProgressEventDataView();
	}

	FLoreEvictionEndEventDataView AsEvictionEnd() const
	{
		return GetTag() == LORE_EVENT_EVICTION_END
			? FLoreEvictionEndEventDataView(Event->eviction_end)
			: FLoreEvictionEndEventDataView();
	}

	FLoreCompactionBeginEventDataView AsCompactionBegin() const
	{
		return GetTag() == LORE_EVENT_COMPACTION_BEGIN
			? FLoreCompactionBeginEventDataView(Event->compaction_begin)
			: FLoreCompactionBeginEventDataView();
	}

	FLoreCompactionProgressEventDataView AsCompactionProgress() const
	{
		return GetTag() == LORE_EVENT_COMPACTION_PROGRESS
			? FLoreCompactionProgressEventDataView(Event->compaction_progress)
			: FLoreCompactionProgressEventDataView();
	}

	FLoreCompactionEndEventDataView AsCompactionEnd() const
	{
		return GetTag() == LORE_EVENT_COMPACTION_END
			? FLoreCompactionEndEventDataView(Event->compaction_end)
			: FLoreCompactionEndEventDataView();
	}

	FLoreNotificationBranchCreatedEventDataView AsNotificationBranchCreated() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_BRANCH_CREATED
			? FLoreNotificationBranchCreatedEventDataView(Event->notification_branch_created)
			: FLoreNotificationBranchCreatedEventDataView();
	}

	FLoreNotificationBranchDeletedEventDataView AsNotificationBranchDeleted() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_BRANCH_DELETED
			? FLoreNotificationBranchDeletedEventDataView(Event->notification_branch_deleted)
			: FLoreNotificationBranchDeletedEventDataView();
	}

	FLoreNotificationBranchPushedEventDataView AsNotificationBranchPushed() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_BRANCH_PUSHED
			? FLoreNotificationBranchPushedEventDataView(Event->notification_branch_pushed)
			: FLoreNotificationBranchPushedEventDataView();
	}

	FLoreNotificationResourceLockedEventDataView AsNotificationResourceLocked() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_RESOURCE_LOCKED
			? FLoreNotificationResourceLockedEventDataView(Event->notification_resource_locked)
			: FLoreNotificationResourceLockedEventDataView();
	}

	FLoreNotificationResourceUnlockedEventDataView AsNotificationResourceUnlocked() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_RESOURCE_UNLOCKED
			? FLoreNotificationResourceUnlockedEventDataView(Event->notification_resource_unlocked)
			: FLoreNotificationResourceUnlockedEventDataView();
	}

	FLoreNotificationSubscribedEventDataView AsNotificationSubscribed() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_SUBSCRIBED
			? FLoreNotificationSubscribedEventDataView(Event->notification_subscribed)
			: FLoreNotificationSubscribedEventDataView();
	}

	FLoreNotificationUnsubscribedEventDataView AsNotificationUnsubscribed() const
	{
		return GetTag() == LORE_EVENT_NOTIFICATION_UNSUBSCRIBED
			? FLoreNotificationUnsubscribedEventDataView(Event->notification_unsubscribed)
			: FLoreNotificationUnsubscribedEventDataView();
	}

	FLoreSharedStoreCreateEventDataView AsSharedStoreCreate() const
	{
		return GetTag() == LORE_EVENT_SHARED_STORE_CREATE
			? FLoreSharedStoreCreateEventDataView(Event->shared_store_create)
			: FLoreSharedStoreCreateEventDataView();
	}

	FLoreSharedStoreInfoEventDataView AsSharedStoreInfo() const
	{
		return GetTag() == LORE_EVENT_SHARED_STORE_INFO
			? FLoreSharedStoreInfoEventDataView(Event->shared_store_info)
			: FLoreSharedStoreInfoEventDataView();
	}

	FLoreSharedStoreListEventDataView AsSharedStoreList() const
	{
		return GetTag() == LORE_EVENT_SHARED_STORE_LIST
			? FLoreSharedStoreListEventDataView(Event->shared_store_list)
			: FLoreSharedStoreListEventDataView();
	}

	FLoreServiceStatusEventDataView AsServiceStatus() const
	{
		return GetTag() == LORE_EVENT_SERVICE_STATUS
			? FLoreServiceStatusEventDataView(Event->service_status)
			: FLoreServiceStatusEventDataView();
	}

	FLoreServiceMessageEventDataView AsServiceMessage() const
	{
		return GetTag() == LORE_EVENT_SERVICE_MESSAGE
			? FLoreServiceMessageEventDataView(Event->service_message)
			: FLoreServiceMessageEventDataView();
	}

private:
	const lore_event_t* Event;
};

/**
 * An event handler. Owns its captures, because an asynchronous call delivers events to it on a
 * worker thread after the call that created it has returned - a borrowed capture would be a
 * use-after-free.
 */
using FLoreEventCallback = TUniqueFunction<void(FLoreEventView, uint64)>;

/**
 * The handler and user_context pair the Lorelib expects.
 *
 * Owns the handler rather than borrowing it, so it stays valid for as long as the call it configures
 * runs -- whatever it captures has to be safe to destroy on the thread the event stream ends on,
 * which for an asynchronous call is a worker thread.
 */
class FLoreEventCallbackConfig
{
public:
	template <typename CallableType>
		requires std::is_invocable_v<CallableType, FLoreEventView, uint64>
	FLoreEventCallbackConfig(CallableType&& InHandler, uint64 InUserContext = 0,
		ELoreFoldChannels InFoldChannels = ELoreFoldChannels::None)
		: Handler(Forward<CallableType>(InHandler))
		, UserContext(InUserContext)
		, FoldChannels(InFoldChannels)
	{
	}

	// Movable-only, because the handler it owns is.
	FLoreEventCallbackConfig(FLoreEventCallbackConfig&&) = default;
	FLoreEventCallbackConfig& operator=(FLoreEventCallbackConfig&&) = default;
	FLoreEventCallbackConfig(const FLoreEventCallbackConfig&) = delete;
	FLoreEventCallbackConfig& operator=(const FLoreEventCallbackConfig&) = delete;

	/** Const because invoking a TUniqueFunction does not consume it. */
	const FLoreEventCallback& GetHandler() const { return Handler; }

	/** The caller's value, forwarded to the handler verbatim and never interpreted. */
	uint64 GetUserContext() const { return UserContext; }

	/** The channels this call's result should accumulate, alongside delivery to the handler. */
	ELoreFoldChannels GetFoldChannels() const { return FoldChannels; }

private:
	FLoreEventCallback Handler;
	uint64 UserContext = 0;
	ELoreFoldChannels FoldChannels = ELoreFoldChannels::None;
};
