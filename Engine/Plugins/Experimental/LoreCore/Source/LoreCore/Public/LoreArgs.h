// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// lore.h carries no linkage guard of its own, so every include site must supply one.
extern "C" {
#include "lore.h"
}

#include "LoreTypes.h"

/**
 * The options for clearing all stored authentication data. There are none: the operation takes
 * every identity and token it finds, so the type exists only to keep the call shape uniform.
 *
 *     FLoreAuthClearArgs Args;
 *     const lore_auth_clear_args_t Native = Args;
 */
class FLoreAuthClearArgs
{
public:
	FLoreAuthClearArgs() = default;

	LORECORE_API operator lore_auth_clear_args_t() const&;
	operator lore_auth_clear_args_t() const&& = delete;
};

/**
 * The options for listing the stored authentication identities: how much of each one to report.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreAuthListArgs Args;
 *     Args.SetWithToken(true);
 *     const lore_auth_list_args_t Native = Args;
 */
class FLoreAuthListArgs
{
public:
	FLoreAuthListArgs() = default;

	/** Decrypt each identity's cached token and report it along with the identity. */
	FLoreAuthListArgs& SetWithToken(bool bInWithToken) &
	{
		Args.with_token = StaticCast<uint8>(bInWithToken);
		return *this;
	}

	LORECORE_API operator lore_auth_list_args_t() const&;
	operator lore_auth_list_args_t() const&& = delete;

private:
	lore_auth_list_args_t Args{};
};

/**
 * The options for resolving identities out of locally stored tokens: which endpoint's tokens to
 * read, whose identities to resolve, and how much of each one to report.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreAuthLocalUserInfoArgs Args;
 *     Args.SetUserIds(UserIds).SetWithIdentityToken(true);
 *     const lore_auth_local_user_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns, and the ref-qualifiers
 * make configuring or converting a temporary a compile error.
 */
class FLoreAuthLocalUserInfoArgs
{
public:
	FLoreAuthLocalUserInfoArgs() = default;

	/** Auth service remote URL. Empty resolves from the repository's remote environment. */
	LORECORE_API FLoreAuthLocalUserInfoArgs& SetAuthEndpoint(FStringView InAuthEndpoint) &;

	/** Identities to resolve. Empty resolves the current user. */
	LORECORE_API FLoreAuthLocalUserInfoArgs& SetUserIds(TConstArrayView<FString> InUserIds) &;

	/** Also report the cached identity token of every resolved identity that has one stored locally. */
	FLoreAuthLocalUserInfoArgs& SetWithIdentityToken(bool bInWithIdentityToken) &
	{
		Args.with_identity_token = StaticCast<uint8>(bInWithIdentityToken);
		return *this;
	}

	/** Also report the cached access token of every resolved identity that has one stored locally. */
	FLoreAuthLocalUserInfoArgs& SetWithAccessToken(bool bInWithAccessToken) &
	{
		Args.with_access_token = StaticCast<uint8>(bInWithAccessToken);
		return *this;
	}

	LORECORE_API operator lore_auth_local_user_info_args_t() const&;
	operator lore_auth_local_user_info_args_t() const&& = delete;

private:
	lore_auth_local_user_info_args_t Args{};

	FLoreString AuthEndpoint;
	FLoreStringArray UserIds;
};

/**
 * The options for a browser-based login: where to authenticate, and whether to open the browser.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreAuthLoginInteractiveArgs Args;
 *     Args.SetRemoteUrl(Remote).SetNoBrowser(true);
 *     const lore_auth_login_interactive_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns, and the ref-qualifiers
 * make configuring or converting a temporary a compile error.
 */
class FLoreAuthLoginInteractiveArgs
{
public:
	FLoreAuthLoginInteractiveArgs() = default;

	/** Remote URL to authenticate against. Empty resolves from the repository config. */
	LORECORE_API FLoreAuthLoginInteractiveArgs& SetRemoteUrl(FStringView InRemoteUrl) &;

	/**
	 * Report the login URL rather than opening a browser on the calling machine.
	 *
	 * The URL arrives as an event, so a caller that sets this has to handle that event for the
	 * login to be completable at all.
	 */
	FLoreAuthLoginInteractiveArgs& SetNoBrowser(bool bInNoBrowser) &
	{
		Args.no_browser = StaticCast<uint8>(bInNoBrowser);
		return *this;
	}

	/** Return the stored login instead of starting a new one while its session is still valid. */
	FLoreAuthLoginInteractiveArgs& SetReuseSession(bool bInReuseSession) &
	{
		Args.reuse_session = StaticCast<uint8>(bInReuseSession);
		return *this;
	}

	LORECORE_API operator lore_auth_login_interactive_args_t() const&;
	operator lore_auth_login_interactive_args_t() const&& = delete;

private:
	lore_auth_login_interactive_args_t Args{};

	FLoreString RemoteUrl;
};

/**
 * The options for authenticating with a token the caller already holds, or as a registered client
 * with its ID and secret, and where the login is good for.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreAuthLoginWithTokenArgs Args;
 *     Args.SetToken(Token).SetTokenType(TEXT("Bearer")).SetAuthUrl(AuthUrl);
 *     const lore_auth_login_with_token_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns, and the ref-qualifiers
 * make configuring or converting a temporary a compile error.
 */
class FLoreAuthLoginWithTokenArgs
{
public:
	FLoreAuthLoginWithTokenArgs() = default;

	/** Remote URL the token authenticates against. Empty resolves from the repository config. */
	LORECORE_API FLoreAuthLoginWithTokenArgs& SetRemoteUrl(FStringView InRemoteUrl) &;

	/** The token to authenticate with. */
	LORECORE_API FLoreAuthLoginWithTokenArgs& SetToken(FStringView InToken) &;

	/** The token's type. */
	LORECORE_API FLoreAuthLoginWithTokenArgs& SetTokenType(FStringView InTokenType) &;

	/**
	 * Auth service URL, scheme included, as in `ucs-auth://auth.example.com`.
	 *
	 * Used as given when set. Required when no remote URL is available to resolve one from.
	 */
	LORECORE_API FLoreAuthLoginWithTokenArgs& SetAuthUrl(FStringView InAuthUrl) &;

	/**
	 * Client ID of a confidential client registered with the auth service.
	 *
	 * When set, logs in as that client with its secret, and the token and token type must be empty.
	 */
	LORECORE_API FLoreAuthLoginWithTokenArgs& SetClientId(FStringView InClientId) &;

	/** Secret of the client the client ID names. */
	LORECORE_API FLoreAuthLoginWithTokenArgs& SetClientSecret(FStringView InClientSecret) &;

	LORECORE_API operator lore_auth_login_with_token_args_t() const&;
	operator lore_auth_login_with_token_args_t() const&& = delete;

private:
	FLoreString RemoteUrl;
	FLoreString Token;
	FLoreString TokenType;
	FLoreString AuthUrl;
	FLoreString ClientId;
	FLoreString ClientSecret;
};

/**
 * The options for removing stored tokens: which ones to remove.
 *
 * Every field left empty widens the operation rather than narrowing it, so a default-constructed
 * instance removes every token for the repository's own auth service.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreAuthLogoutArgs Args;
 *     Args.SetAuthUrl(AuthUrl).SetUserId(UserId);
 *     const lore_auth_logout_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns, and the ref-qualifiers
 * make configuring or converting a temporary a compile error.
 */
class FLoreAuthLogoutArgs
{
public:
	FLoreAuthLogoutArgs() = default;

	/** Auth service URL to remove tokens for. Empty resolves from the repository. */
	LORECORE_API FLoreAuthLogoutArgs& SetAuthUrl(FStringView InAuthUrl) &;

	/** Resource ID, as in `urc-{id}`. Empty removes every token for the auth URL. */
	LORECORE_API FLoreAuthLogoutArgs& SetResource(FStringView InResource) &;

	/** Identity to remove. Empty removes every identity. */
	LORECORE_API FLoreAuthLogoutArgs& SetUserId(FStringView InUserId) &;

	LORECORE_API operator lore_auth_logout_args_t() const&;
	operator lore_auth_logout_args_t() const&& = delete;

private:
	FLoreString AuthUrl;
	FLoreString Resource;
	FLoreString UserId;
};

/**
 * The options for resolving user IDs against the auth service: whose display names to ask for.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreAuthUserInfoArgs Args;
 *     Args.SetUserIds(UserIds);
 *     const lore_auth_user_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns, and the ref-qualifiers
 * make configuring or converting a temporary a compile error.
 */
class FLoreAuthUserInfoArgs
{
public:
	FLoreAuthUserInfoArgs() = default;

	/** IDs to resolve. Empty resolves the current user from local tokens instead. */
	LORECORE_API FLoreAuthUserInfoArgs& SetUserIds(TConstArrayView<FString> InUserIds) &;

	LORECORE_API operator lore_auth_user_info_args_t() const&;
	operator lore_auth_user_info_args_t() const&& = delete;

private:
	FLoreStringArray UserIds;
};

/**
 * The options for archiving a branch: which branch to archive, which layer to archive only in,
 * whether every configured layer is archived too, which link to archive only in, and whether every
 * configured link is archived too.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchArchiveArgs Args;
 *     Args.SetBranch(Branch).SetIncludeLinks(true);
 *     const lore_branch_archive_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchArchiveArgs
{
public:
	FLoreBranchArchiveArgs() = default;

	/** Name of the branch to archive. */
	LORECORE_API FLoreBranchArchiveArgs& SetBranch(FStringView InBranch) &;

	/** Mount path relative to the repository root; when set, archives only in that layer. */
	LORECORE_API FLoreBranchArchiveArgs& SetLayer(FStringView InLayer) &;

	/** Also archive the branch in every configured layer. */
	FLoreBranchArchiveArgs& SetIncludeLayers(bool bInIncludeLayers) &
	{
		Args.include_layers = StaticCast<uint8>(bInIncludeLayers);
		return *this;
	}

	/** Mount path relative to the repository root; when set, archives only in that link. */
	LORECORE_API FLoreBranchArchiveArgs& SetLink(FStringView InLink) &;

	/** Also archive the branch in every configured link. */
	FLoreBranchArchiveArgs& SetIncludeLinks(bool bInIncludeLinks) &
	{
		Args.include_links = StaticCast<uint8>(bInIncludeLinks);
		return *this;
	}

	LORECORE_API operator lore_branch_archive_args_t() const&;
	operator lore_branch_archive_args_t() const&& = delete;

private:
	lore_branch_archive_args_t Args{};

	FLoreString Branch;
	FLoreString Layer;
	FLoreString Link;
};

/**
 * The options for creating a branch: its name, its category, and the identifier it takes.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchCreateArgs Args;
 *     Args.SetBranch(Branch).SetCategory(Category);
 *     const lore_branch_create_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchCreateArgs
{
public:
	FLoreBranchCreateArgs() = default;

	/** Name of the branch to create. */
	LORECORE_API FLoreBranchCreateArgs& SetBranch(FStringView InBranch) &;

	/** Category of the branch. */
	LORECORE_API FLoreBranchCreateArgs& SetCategory(FStringView InCategory) &;

	/** Explicit branch ID, as a hex-encoded 16-byte context. */
	LORECORE_API FLoreBranchCreateArgs& SetId(FStringView InId) &;

	LORECORE_API operator lore_branch_create_args_t() const&;
	operator lore_branch_create_args_t() const&& = delete;

private:
	FLoreString Branch;
	FLoreString Category;
	FLoreString Id;
};

/**
 * The options for diffing two branches: the source, the target, the path the diff is limited to,
 * and whether conflicts resolve automatically.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchDiffArgs Args;
 *     Args.SetSource(Source).SetTarget(Target).SetAutoResolve(true);
 *     const lore_branch_diff_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchDiffArgs
{
public:
	FLoreBranchDiffArgs() = default;

	/** Name of the source branch. */
	LORECORE_API FLoreBranchDiffArgs& SetSource(FStringView InSource) &;

	/** Name of the target branch. */
	LORECORE_API FLoreBranchDiffArgs& SetTarget(FStringView InTarget) &;

	/** Repository-relative path to limit the diff to. */
	LORECORE_API FLoreBranchDiffArgs& SetPath(FStringView InPath) &;

	/** Attempt to resolve conflicts automatically. */
	FLoreBranchDiffArgs& SetAutoResolve(bool bInAutoResolve) &
	{
		Args.auto_resolve = StaticCast<uint8>(bInAutoResolve);
		return *this;
	}

	LORECORE_API operator lore_branch_diff_args_t() const&;
	operator lore_branch_diff_args_t() const&& = delete;

private:
	lore_branch_diff_args_t Args{};

	FLoreString Source;
	FLoreString Target;
	FLoreString Path;
};

/**
 * The options for reporting a branch: which branch to report on, and which link's repository it
 * belongs to.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchInfoArgs Args;
 *     Args.SetBranch(Branch).SetLink(Link);
 *     const lore_branch_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchInfoArgs
{
public:
	FLoreBranchInfoArgs() = default;

	/** Name of the branch to report on. */
	LORECORE_API FLoreBranchInfoArgs& SetBranch(FStringView InBranch) &;

	/** Path of a link whose repository the branch belongs to. */
	LORECORE_API FLoreBranchInfoArgs& SetLink(FStringView InLink) &;

	LORECORE_API operator lore_branch_info_args_t() const&;
	operator lore_branch_info_args_t() const&& = delete;

private:
	FLoreString Branch;
	FLoreString Link;
};

/**
 * The options for listing the revisions a branch's LATEST has held: which branch, and how many
 * entries.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchLatestListArgs Args;
 *     Args.SetBranch(Branch).SetLimit(Limit);
 *     const lore_branch_latest_list_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchLatestListArgs
{
public:
	FLoreBranchLatestListArgs() = default;

	/** Name of the branch to list. Empty lists the current branch. */
	LORECORE_API FLoreBranchLatestListArgs& SetBranch(FStringView InBranch) &;

	/** Maximum entries to return. Zero takes Lore's own default of 30. */
	FLoreBranchLatestListArgs& SetLimit(uint32 InLimit) &
	{
		Args.limit = InLimit;
		return *this;
	}

	LORECORE_API operator lore_branch_latest_list_args_t() const&;
	operator lore_branch_latest_list_args_t() const&& = delete;

private:
	lore_branch_latest_list_args_t Args{};

	FLoreString Branch;
};

/**
 * The options for listing the branches: whether the archived ones are listed too.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchListArgs Args;
 *     Args.SetArchived(true);
 *     const lore_branch_list_args_t Native = Args;
 */
class FLoreBranchListArgs
{
public:
	FLoreBranchListArgs() = default;

	/** Include the archived local branches in the listing. */
	FLoreBranchListArgs& SetArchived(bool bInArchived) &
	{
		Args.archived = StaticCast<uint8>(bInArchived);
		return *this;
	}

	LORECORE_API operator lore_branch_list_args_t() const&;
	operator lore_branch_list_args_t() const&& = delete;

private:
	lore_branch_list_args_t Args{};
};

/**
 * The options for aborting a merge: how far the abort reaches.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeAbortArgs Args;
 *     Args.SetLink(Link).SetIgnoreLinks(true);
 *     const lore_branch_merge_abort_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeAbortArgs
{
public:
	FLoreBranchMergeAbortArgs() = default;

	/** Mount path of the link to abort the merge in. Empty aborts in the repository itself. */
	LORECORE_API FLoreBranchMergeAbortArgs& SetLink(FStringView InLink) &;

	/** Abort only the main repository's merge, leaving the link pin updates in place. */
	FLoreBranchMergeAbortArgs& SetIgnoreLinks(bool bInIgnoreLinks) &
	{
		Args.ignore_links = StaticCast<uint8>(bInIgnoreLinks);
		return *this;
	}

	LORECORE_API operator lore_branch_merge_abort_args_t() const&;
	operator lore_branch_merge_abort_args_t() const&& = delete;

private:
	lore_branch_merge_abort_args_t Args{};

	FLoreString Link;
};

/**
 * The options for merging the current branch into another one: which branch receives the merge,
 * what the revision it creates carries, and how far the merge reaches.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeIntoArgs Args;
 *     Args.SetBranch(Branch).SetMessage(Message);
 *     const lore_branch_merge_into_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeIntoArgs
{
public:
	FLoreBranchMergeIntoArgs() = default;

	/** Name of the branch to merge into. */
	LORECORE_API FLoreBranchMergeIntoArgs& SetBranch(FStringView InBranch) &;

	/** Identifier of the branch to merge into, as an alternative to naming it. */
	FLoreBranchMergeIntoArgs& SetBranchId(const FLoreBranchId& InBranchId) &
	{
		Args.branch_id = InBranchId;
		return *this;
	}

	/** Message for the commit the merge makes on the target branch. */
	LORECORE_API FLoreBranchMergeIntoArgs& SetMessage(FStringView InMessage) &;

	/** Mount path of the link to merge in. Empty merges in the repository itself. */
	LORECORE_API FLoreBranchMergeIntoArgs& SetLink(FStringView InLink) &;

	/**
	 * Metadata keys to carry from the current branch onto the revision created on the target branch.
	 * Empty carries nothing; the single entry `*` carries every key that is not reserved to the
	 * merge itself.
	 */
	LORECORE_API FLoreBranchMergeIntoArgs& SetInheritMetadata(
		TConstArrayView<FString> InInheritMetadata) &;

	/** Merge only the main repository, skipping every linked one. */
	FLoreBranchMergeIntoArgs& SetIgnoreLinks(bool bInIgnoreLinks) &
	{
		Args.ignore_links = StaticCast<uint8>(bInIgnoreLinks);
		return *this;
	}

	LORECORE_API operator lore_branch_merge_into_args_t() const&;
	operator lore_branch_merge_into_args_t() const&& = delete;

private:
	lore_branch_merge_into_args_t Args{};

	FLoreString Branch;
	FLoreString Message;
	FLoreString Link;

	FLoreStringArray InheritMetadata;
};

/**
 * The options for marking conflicts resolved: which paths to mark.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeResolveArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_branch_merge_resolve_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeResolveArgs
{
public:
	FLoreBranchMergeResolveArgs() = default;

	/** Repository-relative paths to mark resolved. */
	LORECORE_API FLoreBranchMergeResolveArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_branch_merge_resolve_args_t() const&;
	operator lore_branch_merge_resolve_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for resolving conflicts in favour of the local side: which paths to resolve.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeResolveMineArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_branch_merge_resolve_mine_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeResolveMineArgs
{
public:
	FLoreBranchMergeResolveMineArgs() = default;

	/** Repository-relative paths to resolve as "mine". */
	LORECORE_API FLoreBranchMergeResolveMineArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_branch_merge_resolve_mine_args_t() const&;
	operator lore_branch_merge_resolve_mine_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for resolving conflicts in favour of the incoming side: which paths to resolve.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeResolveTheirsArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_branch_merge_resolve_theirs_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeResolveTheirsArgs
{
public:
	FLoreBranchMergeResolveTheirsArgs() = default;

	/** Repository-relative paths to resolve as "theirs". */
	LORECORE_API FLoreBranchMergeResolveTheirsArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_branch_merge_resolve_theirs_args_t() const&;
	operator lore_branch_merge_resolve_theirs_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for re-materializing conflicted files: which paths to put back.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeRestartArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_branch_merge_restart_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeRestartArgs
{
public:
	FLoreBranchMergeRestartArgs() = default;

	/** Repository-relative paths to re-materialize. */
	LORECORE_API FLoreBranchMergeRestartArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_branch_merge_restart_args_t() const&;
	operator lore_branch_merge_restart_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for merging another branch into the current one: which branch supplies the changes,
 * what the revision it creates carries, and how far the merge reaches.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeStartArgs Args;
 *     Args.SetBranch(Branch).SetMessage(Message).SetNoCommit(true);
 *     const lore_branch_merge_start_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeStartArgs
{
public:
	FLoreBranchMergeStartArgs() = default;

	/** Name of the branch to merge into the current one. */
	LORECORE_API FLoreBranchMergeStartArgs& SetBranch(FStringView InBranch) &;

	/** Message for the commit the merge makes when it raises no conflicts. */
	LORECORE_API FLoreBranchMergeStartArgs& SetMessage(FStringView InMessage) &;

	/** Mount path of the link to merge in. Empty merges in the repository itself. */
	LORECORE_API FLoreBranchMergeStartArgs& SetLink(FStringView InLink) &;

	/**
	 * Metadata keys to carry from the source revision onto the merge revision. Empty carries
	 * nothing; the single entry `*` carries every key that is not reserved to the merge itself.
	 */
	LORECORE_API FLoreBranchMergeStartArgs& SetInheritMetadata(
		TConstArrayView<FString> InInheritMetadata) &;

	/** Leave the merge staged rather than committing it, conflicts or not. */
	FLoreBranchMergeStartArgs& SetNoCommit(bool bInNoCommit) &
	{
		Args.no_commit = StaticCast<uint8>(bInNoCommit);
		return *this;
	}

	/** Merge only the main repository, skipping every linked one. */
	FLoreBranchMergeStartArgs& SetIgnoreLinks(bool bInIgnoreLinks) &
	{
		Args.ignore_links = StaticCast<uint8>(bInIgnoreLinks);
		return *this;
	}

	LORECORE_API operator lore_branch_merge_start_args_t() const&;
	operator lore_branch_merge_start_args_t() const&& = delete;

private:
	lore_branch_merge_start_args_t Args{};

	FLoreString Branch;
	FLoreString Message;
	FLoreString Link;

	FLoreStringArray InheritMetadata;
};

/**
 * The options for marking resolutions undone: which paths to mark unresolved again.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMergeUnresolveArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_branch_merge_unresolve_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMergeUnresolveArgs
{
public:
	FLoreBranchMergeUnresolveArgs() = default;

	/** Repository-relative paths to mark unresolved. */
	LORECORE_API FLoreBranchMergeUnresolveArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_branch_merge_unresolve_args_t() const&;
	operator lore_branch_merge_unresolve_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for removing branch metadata: which branch to clear it on, and which keys to clear.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMetadataClearArgs Args;
 *     Args.SetBranch(Branch).SetKeys(Keys);
 *     const lore_branch_metadata_clear_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMetadataClearArgs
{
public:
	FLoreBranchMetadataClearArgs() = default;

	/** Branch name or identifier. */
	LORECORE_API FLoreBranchMetadataClearArgs& SetBranch(FStringView InBranch) &;

	/** Keys to clear. Empty clears every user-defined key. */
	LORECORE_API FLoreBranchMetadataClearArgs& SetKeys(TConstArrayView<FString> InKeys) &;

	LORECORE_API operator lore_branch_metadata_clear_args_t() const&;
	operator lore_branch_metadata_clear_args_t() const&& = delete;

private:
	FLoreString Branch;

	FLoreStringArray Keys;
};

/**
 * The options for reading branch metadata: which branch to read it from, and which key to read.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMetadataGetArgs Args;
 *     Args.SetBranch(Branch).SetKey(Key);
 *     const lore_branch_metadata_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMetadataGetArgs
{
public:
	FLoreBranchMetadataGetArgs() = default;

	/** Branch name or identifier. */
	LORECORE_API FLoreBranchMetadataGetArgs& SetBranch(FStringView InBranch) &;

	/** Key to read. Empty lists every key. */
	LORECORE_API FLoreBranchMetadataGetArgs& SetKey(FStringView InKey) &;

	LORECORE_API operator lore_branch_metadata_get_args_t() const&;
	operator lore_branch_metadata_get_args_t() const&& = delete;

private:
	FLoreString Branch;
	FLoreString Key;
};

/**
 * The options for writing branch metadata: which branch to write it on, the keys, their values, and
 * how each value is encoded, as three parallel arrays the caller has to keep the same length.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchMetadataSetArgs Args;
 *     Args.SetBranch(Branch).SetKeys(Keys).SetValues(Values).SetFormats(Formats);
 *     const lore_branch_metadata_set_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchMetadataSetArgs
{
public:
	FLoreBranchMetadataSetArgs() = default;

	/** Branch name or identifier. */
	LORECORE_API FLoreBranchMetadataSetArgs& SetBranch(FStringView InBranch) &;

	/** Keys to set. */
	LORECORE_API FLoreBranchMetadataSetArgs& SetKeys(TConstArrayView<FString> InKeys) &;

	/** Values to set, one per key, each encoded per the format at the same index. */
	LORECORE_API FLoreBranchMetadataSetArgs& SetValues(TConstArrayView<FString> InValues) &;

	/** Format of each value, one per key. */
	LORECORE_API FLoreBranchMetadataSetArgs& SetFormats(
		TConstArrayView<lore_metadata_type_t> InFormats) &;

	LORECORE_API operator lore_branch_metadata_set_args_t() const&;
	operator lore_branch_metadata_set_args_t() const&& = delete;

private:
	FLoreString Branch;

	FLoreStringArray Keys;
	FLoreStringArray Values;

	FLoreMetadataTypeArray Formats;
};

/**
 * The options for write-protecting a branch: which branch to protect.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchProtectArgs Args;
 *     Args.SetBranch(Branch);
 *     const lore_branch_protect_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchProtectArgs
{
public:
	FLoreBranchProtectArgs() = default;

	/** Name of the branch to protect. */
	LORECORE_API FLoreBranchProtectArgs& SetBranch(FStringView InBranch) &;

	LORECORE_API operator lore_branch_protect_args_t() const&;
	operator lore_branch_protect_args_t() const&& = delete;

private:
	FLoreString Branch;
};

/**
 * The options for pushing a branch: which branch to push, and whether the server may fast-forward
 * merge.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchPushArgs Args;
 *     Args.SetBranch(Branch).SetFastForwardMerge(true);
 *     const lore_branch_push_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchPushArgs
{
public:
	FLoreBranchPushArgs() = default;

	/** Branch to push. Empty pushes the current branch. */
	LORECORE_API FLoreBranchPushArgs& SetBranch(FStringView InBranch) &;

	/** Allow the server to fast-forward merge when the target branch head has moved. */
	FLoreBranchPushArgs& SetFastForwardMerge(bool bInFastForwardMerge) &
	{
		Args.fast_forward_merge = StaticCast<uint8>(bInFastForwardMerge);
		return *this;
	}

	LORECORE_API operator lore_branch_push_args_t() const&;
	operator lore_branch_push_args_t() const&& = delete;

private:
	lore_branch_push_args_t Args{};

	FLoreString Branch;
};

/**
 * The options for resetting a branch's local LATEST pointer: which revision it moves to, and which
 * branch moves.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchResetArgs Args;
 *     Args.SetRevision(Revision).SetBranch(Branch);
 *     const lore_branch_reset_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchResetArgs
{
public:
	FLoreBranchResetArgs() = default;

	/** Revision to reset the local LATEST pointer to. */
	LORECORE_API FLoreBranchResetArgs& SetRevision(FStringView InRevision) &;

	/** Branch to reset. Empty resets the current branch. */
	LORECORE_API FLoreBranchResetArgs& SetBranch(FStringView InBranch) &;

	LORECORE_API operator lore_branch_reset_args_t() const&;
	operator lore_branch_reset_args_t() const&& = delete;

private:
	FLoreString Revision;
	FLoreString Branch;
};

/**
 * The options for switching the working directory: which branch to switch to, which revision to
 * switch to, whether local modifications are reset, and whether only anchor tracking updates.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchSwitchArgs Args;
 *     Args.SetBranch(Branch).SetReset(true);
 *     const lore_branch_switch_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchSwitchArgs
{
public:
	FLoreBranchSwitchArgs() = default;

	/** Name of the branch to switch to. */
	LORECORE_API FLoreBranchSwitchArgs& SetBranch(FStringView InBranch) &;

	/** Hash of the revision to switch to. */
	LORECORE_API FLoreBranchSwitchArgs& SetRevision(FStringView InRevision) &;

	/** Reset locally modified files to match the incoming revision. */
	FLoreBranchSwitchArgs& SetReset(bool bInReset) &
	{
		Args.reset = StaticCast<uint8>(bInReset);
		return *this;
	}

	/** Only update anchor tracking, without modifying or verifying files. */
	FLoreBranchSwitchArgs& SetBare(bool bInBare) &
	{
		Args.bare = StaticCast<uint8>(bInBare);
		return *this;
	}

	LORECORE_API operator lore_branch_switch_args_t() const&;
	operator lore_branch_switch_args_t() const&& = delete;

private:
	lore_branch_switch_args_t Args{};

	FLoreString Branch;
	FLoreString Revision;
};

/**
 * The options for removing a branch's write protection: which branch to unprotect.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreBranchUnprotectArgs Args;
 *     Args.SetBranch(Branch);
 *     const lore_branch_unprotect_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreBranchUnprotectArgs
{
public:
	FLoreBranchUnprotectArgs() = default;

	/** Name of the branch to unprotect. */
	LORECORE_API FLoreBranchUnprotectArgs& SetBranch(FStringView InBranch) &;

	LORECORE_API operator lore_branch_unprotect_args_t() const&;
	operator lore_branch_unprotect_args_t() const&& = delete;

private:
	FLoreString Branch;
};

/**
 * The options for attributing a file's lines to the revisions that last changed them: which file,
 * at which revision, how far back to walk, and which whitespace changes count.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileAuditArgs Args;
 *     Args.SetPath(Path).SetMaxRevisions(MaxRevisions);
 *     const lore_file_audit_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileAuditArgs
{
public:
	FLoreFileAuditArgs() = default;

	/** Path to the file to audit. */
	LORECORE_API FLoreFileAuditArgs& SetPath(FStringView InPath) &;

	/**
	 * Revision to read the file at, in any form a revision specifier takes. Empty reads the revision
	 * the instance is synced to and accounts for the file on disk.
	 */
	LORECORE_API FLoreFileAuditArgs& SetRevision(FStringView InRevision) &;

	/**
	 * How many revisions of the file's predecessor chain to walk. Zero takes the default of 100,
	 * `UINT32_MAX` the whole chain.
	 */
	FLoreFileAuditArgs& SetMaxRevisions(uint32 InMaxRevisions) &
	{
		Args.max_revisions = InMaxRevisions;
		return *this;
	}

	/** Count a line that differs only in trailing whitespace as changed. Ignored by default. */
	FLoreFileAuditArgs& SetNoIgnoreSpaceAtEol(bool bInNoIgnoreSpaceAtEol) &
	{
		Args.no_ignore_space_at_eol = StaticCast<uint8>(bInNoIgnoreSpaceAtEol);
		return *this;
	}

	/** Collapse runs of internal whitespace to a single space before comparing. */
	FLoreFileAuditArgs& SetIgnoreSpaceChange(bool bInIgnoreSpaceChange) &
	{
		Args.ignore_space_change = StaticCast<uint8>(bInIgnoreSpaceChange);
		return *this;
	}

	LORECORE_API operator lore_file_audit_args_t() const&;
	operator lore_file_audit_args_t() const&& = delete;

private:
	lore_file_audit_args_t Args{};

	FLoreString Path;
	FLoreString Revision;
};

/**
 * The options for adding file dependencies: which files gain them, what they depend on, the tags to
 * attach, how the flat arrays divide up, and whether cycle detection runs.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDependencyAddArgs Args;
 *     Args.SetPaths(Paths).SetDependencies(Dependencies).SetDepCounts(DepCounts);
 *     const lore_file_dependency_add_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDependencyAddArgs
{
public:
	FLoreFileDependencyAddArgs() = default;

	/** Source files that gain the dependencies. */
	LORECORE_API FLoreFileDependencyAddArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Dependency targets, flattened across every source file. */
	LORECORE_API FLoreFileDependencyAddArgs& SetDependencies(
		TConstArrayView<FString> InDependencies) &;

	/** Tags to apply, flattened across every dependency. */
	LORECORE_API FLoreFileDependencyAddArgs& SetTags(TConstArrayView<FString> InTags) &;

	/** How many of the flattened dependencies belong to each source file. */
	LORECORE_API FLoreFileDependencyAddArgs& SetDepCounts(TConstArrayView<uint32> InDepCounts) &;

	/** How many of the flattened tags belong to each dependency. */
	LORECORE_API FLoreFileDependencyAddArgs& SetTagCounts(TConstArrayView<uint32> InTagCounts) &;

	/** Skip cycle detection. */
	FLoreFileDependencyAddArgs& SetForce(bool bInForce) &
	{
		Args.force = StaticCast<uint8>(bInForce);
		return *this;
	}

	LORECORE_API operator lore_file_dependency_add_args_t() const&;
	operator lore_file_dependency_add_args_t() const&& = delete;

private:
	lore_file_dependency_add_args_t Args{};

	FLoreStringArray Paths;
	FLoreStringArray Dependencies;
	FLoreStringArray Tags;

	FLoreUint32Array DepCounts;
	FLoreUint32Array TagCounts;
};

/**
 * The options for listing file dependencies: which files to query, at which revision, which
 * direction to walk, how far, and which tags to keep.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDependencyListArgs Args;
 *     Args.SetPaths(Paths).SetRecursive(true).SetDepthLimit(Depth);
 *     const lore_file_dependency_list_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDependencyListArgs
{
public:
	FLoreFileDependencyListArgs() = default;

	/** Revision to query at. */
	LORECORE_API FLoreFileDependencyListArgs& SetRevision(FStringView InRevision) &;

	/** Files to query. */
	LORECORE_API FLoreFileDependencyListArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Tags to filter the results by. */
	LORECORE_API FLoreFileDependencyListArgs& SetTags(TConstArrayView<FString> InTags) &;

	/** Follow transitive dependencies rather than only the direct ones. */
	FLoreFileDependencyListArgs& SetRecursive(bool bInRecursive) &
	{
		Args.recursive = StaticCast<uint8>(bInRecursive);
		return *this;
	}

	/** Report the files that depend on the queried ones rather than what they depend on. */
	FLoreFileDependencyListArgs& SetReverse(bool bInReverse) &
	{
		Args.reverse = StaticCast<uint8>(bInReverse);
		return *this;
	}

	/** How deep the recursion goes. Zero is unlimited. */
	FLoreFileDependencyListArgs& SetDepthLimit(uint32 InDepthLimit) &
	{
		Args.depth_limit = InDepthLimit;
		return *this;
	}

	LORECORE_API operator lore_file_dependency_list_args_t() const&;
	operator lore_file_dependency_list_args_t() const&& = delete;

private:
	lore_file_dependency_list_args_t Args{};

	FLoreString Revision;

	FLoreStringArray Paths;
	FLoreStringArray Tags;
};

/**
 * The options for removing file dependencies: which files lose them, which ones to remove, the tags
 * to remove, and how the flat arrays divide up.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDependencyRemoveArgs Args;
 *     Args.SetPaths(Paths).SetDependencies(Dependencies).SetDepCounts(DepCounts);
 *     const lore_file_dependency_remove_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDependencyRemoveArgs
{
public:
	FLoreFileDependencyRemoveArgs() = default;

	/** Source files to remove the dependencies from. */
	LORECORE_API FLoreFileDependencyRemoveArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Dependency targets to remove, flattened across every source file. */
	LORECORE_API FLoreFileDependencyRemoveArgs& SetDependencies(
		TConstArrayView<FString> InDependencies) &;

	/** Tags to remove, flattened across every dependency. */
	LORECORE_API FLoreFileDependencyRemoveArgs& SetTags(TConstArrayView<FString> InTags) &;

	/** How many of the flattened dependencies belong to each source file. */
	LORECORE_API FLoreFileDependencyRemoveArgs& SetDepCounts(TConstArrayView<uint32> InDepCounts) &;

	/** How many of the flattened tags belong to each dependency. */
	LORECORE_API FLoreFileDependencyRemoveArgs& SetTagCounts(TConstArrayView<uint32> InTagCounts) &;

	LORECORE_API operator lore_file_dependency_remove_args_t() const&;
	operator lore_file_dependency_remove_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
	FLoreStringArray Dependencies;
	FLoreStringArray Tags;

	FLoreUint32Array DepCounts;
	FLoreUint32Array TagCounts;
};

/**
 * The options for a file diff: which files to compare, which two revisions to compare them across,
 * and how the output is shaped and what it treats as equal.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDiffArgs Args;
 *     Args.SetPaths(Paths).SetSourceRevision(Source).SetTargetRevision(Target);
 *     const lore_file_diff_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDiffArgs
{
public:
	FLoreFileDiffArgs() = default;

	/** Revision the comparison starts from. */
	LORECORE_API FLoreFileDiffArgs& SetSourceRevision(FStringView InSourceRevision) &;

	/** Revision the comparison runs to. */
	LORECORE_API FLoreFileDiffArgs& SetTargetRevision(FStringView InTargetRevision) &;

	/** Repository-relative paths to diff. */
	LORECORE_API FLoreFileDiffArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Produce three-way merge output with conflict markers. */
	FLoreFileDiffArgs& SetDiff3(bool bInDiff3) &
	{
		Args.diff3 = StaticCast<uint8>(bInDiff3);
		return *this;
	}

	/** Unchanged context lines carried on each unified-diff hunk. */
	FLoreFileDiffArgs& SetContextLines(uint32 InContextLines) &
	{
		Args.context_lines = InContextLines;
		return *this;
	}

	/** Treat lines that differ only in trailing whitespace as equal. */
	FLoreFileDiffArgs& SetIgnoreWhitespaceEol(bool bInIgnoreWhitespaceEol) &
	{
		Args.ignore_whitespace_eol = StaticCast<uint8>(bInIgnoreWhitespaceEol);
		return *this;
	}

	/** Collapse runs of internal whitespace to a single space before comparing. */
	FLoreFileDiffArgs& SetIgnoreWhitespaceInline(bool bInIgnoreWhitespaceInline) &
	{
		Args.ignore_whitespace_inline = StaticCast<uint8>(bInIgnoreWhitespaceInline);
		return *this;
	}

	LORECORE_API operator lore_file_diff_args_t() const&;
	operator lore_file_diff_args_t() const&& = delete;

private:
	lore_file_diff_args_t Args{};

	FLoreString SourceRevision;
	FLoreString TargetRevision;

	FLoreStringArray Paths;
};

/**
 * The options for marking files dirty in the staged state: which files to mark.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDirtyArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_file_dirty_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDirtyArgs
{
public:
	FLoreFileDirtyArgs() = default;

	/** Repository-relative paths to mark dirty; add, modify or delete is inferred per path. */
	LORECORE_API FLoreFileDirtyArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_file_dirty_args_t() const&;
	operator lore_file_dirty_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for marking a file dirty-copied: which file is copied, and where the copy lands.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDirtyCopyArgs Args;
 *     Args.SetFromPath(FromPath).SetToPath(ToPath);
 *     const lore_file_dirty_copy_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDirtyCopyArgs
{
public:
	FLoreFileDirtyCopyArgs() = default;

	/** Source path of the file being copied. */
	LORECORE_API FLoreFileDirtyCopyArgs& SetFromPath(FStringView InFromPath) &;

	/** Destination path the copy is staged at; no file system check is made for it. */
	LORECORE_API FLoreFileDirtyCopyArgs& SetToPath(FStringView InToPath) &;

	LORECORE_API operator lore_file_dirty_copy_args_t() const&;
	operator lore_file_dirty_copy_args_t() const&& = delete;

private:
	FLoreString FromPath;
	FLoreString ToPath;
};

/**
 * The options for marking a file dirty-moved: where the file is now, and where it goes.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDirtyMoveArgs Args;
 *     Args.SetFromPath(FromPath).SetToPath(ToPath);
 *     const lore_file_dirty_move_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDirtyMoveArgs
{
public:
	FLoreFileDirtyMoveArgs() = default;

	/** Original path of the file. */
	LORECORE_API FLoreFileDirtyMoveArgs& SetFromPath(FStringView InFromPath) &;

	/** New path the staged node is relocated to; no file system check is made for it. */
	LORECORE_API FLoreFileDirtyMoveArgs& SetToPath(FStringView InToPath) &;

	LORECORE_API operator lore_file_dirty_move_args_t() const&;
	operator lore_file_dirty_move_args_t() const&& = delete;

private:
	FLoreString FromPath;
	FLoreString ToPath;
};

/**
 * The options for dumping a file's binary content: which content to dump, by address or by path.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileDumpArgs Args;
 *     Args.SetPath(Path);
 *     const lore_file_dump_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileDumpArgs
{
public:
	FLoreFileDumpArgs() = default;

	/** Address of the data to dump. Takes precedence over the path when set. */
	LORECORE_API FLoreFileDumpArgs& SetAddress(FStringView InAddress) &;

	/** Repository path to dump. Read only when no address is set. */
	LORECORE_API FLoreFileDumpArgs& SetPath(FStringView InPath) &;

	LORECORE_API operator lore_file_dump_args_t() const&;
	operator lore_file_dump_args_t() const&& = delete;

private:
	FLoreString Address;
	FLoreString Path;
};

/**
 * The options for computing hashes and sizes: which files to compute them for.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileHashArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_file_hash_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileHashArgs
{
public:
	FLoreFileHashArgs() = default;

	/** Repository-relative paths to hash. */
	LORECORE_API FLoreFileHashArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_file_hash_args_t() const&;
	operator lore_file_hash_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for a file's revision history: which file to trace, where to start, which branch to
 * stay on, and how much of the history to walk.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileHistoryArgs Args;
 *     Args.SetPath(Path).SetLength(Length);
 *     const lore_file_history_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileHistoryArgs
{
public:
	FLoreFileHistoryArgs() = default;

	/** Path to the file to report history for. */
	LORECORE_API FLoreFileHistoryArgs& SetPath(FStringView InPath) &;

	/** Revision to start from. Empty starts at the current one. */
	LORECORE_API FLoreFileHistoryArgs& SetRevision(FStringView InRevision) &;

	/** Branch to restrict the history to. Empty restricts it to none. */
	LORECORE_API FLoreFileHistoryArgs& SetBranch(FStringView InBranch) &;

	/** How many revisions to list. */
	FLoreFileHistoryArgs& SetLength(uint32 InLength) &
	{
		Args.length = InLength;
		return *this;
	}

	/** How many revisions to search through initially. */
	FLoreFileHistoryArgs& SetDepth(uint32 InDepth) &
	{
		Args.depth = InDepth;
		return *this;
	}

	LORECORE_API operator lore_file_history_args_t() const&;
	operator lore_file_history_args_t() const&& = delete;

private:
	lore_file_history_args_t Args{};

	FLoreString Path;
	FLoreString Revision;
	FLoreString Branch;
};

/**
 * The options for a file information query: which files to report on, at which revision, and which
 * sizes and hashes to compute along the way.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileInfoArgs Args;
 *     Args.SetPaths(Paths).SetLocal(true);
 *     const lore_file_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileInfoArgs
{
public:
	FLoreFileInfoArgs() = default;

	/** Revision to report on. */
	LORECORE_API FLoreFileInfoArgs& SetRevision(FStringView InRevision) &;

	/** Repository-relative paths to report on. */
	LORECORE_API FLoreFileInfoArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Compute the filtered hash and size of the file as it sits on the local file system. */
	FLoreFileInfoArgs& SetLocal(bool bInLocal) &
	{
		Args.local = StaticCast<uint8>(bInLocal);
		return *this;
	}

	/** Compute the filtered repository size. */
	FLoreFileInfoArgs& SetFiltered(bool bInFiltered) &
	{
		Args.filtered = StaticCast<uint8>(bInFiltered);
		return *this;
	}

	LORECORE_API operator lore_file_info_args_t() const&;
	operator lore_file_info_args_t() const&& = delete;

private:
	lore_file_info_args_t Args{};

	FLoreString Revision;

	FLoreStringArray Paths;
};

/**
 * The options for clearing a file's metadata: which file to clear.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileMetadataClearArgs Args;
 *     Args.SetPath(Path);
 *     const lore_file_metadata_clear_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileMetadataClearArgs
{
public:
	FLoreFileMetadataClearArgs() = default;

	/** File to clear every metadata entry off. */
	LORECORE_API FLoreFileMetadataClearArgs& SetPath(FStringView InPath) &;

	LORECORE_API operator lore_file_metadata_clear_args_t() const&;
	operator lore_file_metadata_clear_args_t() const&& = delete;

private:
	FLoreString Path;
};

/**
 * The options for reading one metadata value off a file: which file, at which revision, under which
 * key.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileMetadataGetArgs Args;
 *     Args.SetPath(Path).SetKey(Key);
 *     const lore_file_metadata_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileMetadataGetArgs
{
public:
	FLoreFileMetadataGetArgs() = default;

	/** Revision to read the metadata at. */
	LORECORE_API FLoreFileMetadataGetArgs& SetRevision(FStringView InRevision) &;

	/** File to read the metadata off. */
	LORECORE_API FLoreFileMetadataGetArgs& SetPath(FStringView InPath) &;

	/** Key to read. */
	LORECORE_API FLoreFileMetadataGetArgs& SetKey(FStringView InKey) &;

	LORECORE_API operator lore_file_metadata_get_args_t() const&;
	operator lore_file_metadata_get_args_t() const&& = delete;

private:
	FLoreString Revision;
	FLoreString Path;
	FLoreString Key;
};

/**
 * The options for listing a file's metadata: which file, at which revision.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileMetadataListArgs Args;
 *     Args.SetPath(Path).SetRevision(Revision);
 *     const lore_file_metadata_list_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileMetadataListArgs
{
public:
	FLoreFileMetadataListArgs() = default;

	/** File to list the metadata of. */
	LORECORE_API FLoreFileMetadataListArgs& SetPath(FStringView InPath) &;

	/** Revision to list the metadata at. */
	LORECORE_API FLoreFileMetadataListArgs& SetRevision(FStringView InRevision) &;

	LORECORE_API operator lore_file_metadata_list_args_t() const&;
	operator lore_file_metadata_list_args_t() const&& = delete;

private:
	FLoreString Path;
	FLoreString Revision;
};

/**
 * The options for writing metadata onto files: the files, the keys, their values, how each value is
 * encoded, and how many entries belong to each file, as parallel arrays the caller has to keep in
 * step.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileMetadataSetArgs Args;
 *     Args.SetPaths(Paths).SetKeys(Keys).SetValues(Values).SetEntries(Entries);
 *     const lore_file_metadata_set_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileMetadataSetArgs
{
public:
	FLoreFileMetadataSetArgs() = default;

	/** Files to write metadata onto. */
	LORECORE_API FLoreFileMetadataSetArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Keys to set, flattened across every file. */
	LORECORE_API FLoreFileMetadataSetArgs& SetKeys(TConstArrayView<FString> InKeys) &;

	/** Values to set, each encoded per the format at the same index. */
	LORECORE_API FLoreFileMetadataSetArgs& SetValues(TConstArrayView<FString> InValues) &;

	/** Format of each value. */
	LORECORE_API FLoreFileMetadataSetArgs& SetFormats(
		TConstArrayView<lore_metadata_type_t> InFormats) &;

	/** How many of the flattened key/value entries belong to each file. */
	LORECORE_API FLoreFileMetadataSetArgs& SetEntries(TConstArrayView<uint32> InEntries) &;

	LORECORE_API operator lore_file_metadata_set_args_t() const&;
	operator lore_file_metadata_set_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
	FLoreStringArray Keys;
	FLoreStringArray Values;

	FLoreMetadataTypeArray Formats;
	FLoreUint32Array Entries;
};

/**
 * The options for permanently removing content from repository history: what to obliterate, by
 * address or by path.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileObliterateArgs Args;
 *     Args.SetPath(Path);
 *     const lore_file_obliterate_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileObliterateArgs
{
public:
	FLoreFileObliterateArgs() = default;

	/** Address of the data to obliterate. Takes precedence over the path when set. */
	LORECORE_API FLoreFileObliterateArgs& SetAddress(FStringView InAddress) &;

	/** Repository path to obliterate. Read only when no address is set. */
	LORECORE_API FLoreFileObliterateArgs& SetPath(FStringView InPath) &;

	LORECORE_API operator lore_file_obliterate_args_t() const&;
	operator lore_file_obliterate_args_t() const&& = delete;

private:
	FLoreString Address;
	FLoreString Path;
};

/**
 * The options for resetting files to a revision: which files, which revision, and what happens to
 * untracked files.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileResetArgs Args;
 *     Args.SetPaths(Paths).SetRevision(Revision).SetPurge(true);
 *     const lore_file_reset_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileResetArgs
{
public:
	FLoreFileResetArgs() = default;

	/** Revision to reset the files into. */
	LORECORE_API FLoreFileResetArgs& SetRevision(FStringView InRevision) &;

	/** Repository-relative paths to reset. */
	LORECORE_API FLoreFileResetArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Delete the untracked files found under the reset paths. */
	FLoreFileResetArgs& SetPurge(bool bInPurge) &
	{
		Args.purge = StaticCast<uint8>(bInPurge);
		return *this;
	}

	LORECORE_API operator lore_file_reset_args_t() const&;
	operator lore_file_reset_args_t() const&& = delete;

private:
	lore_file_reset_args_t Args{};

	FLoreString Revision;

	FLoreStringArray Paths;
};

/**
 * The options for resetting files to a branch's last merged revision: which files, which branch,
 * and what happens to untracked files.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileResetToLastMergedArgs Args;
 *     Args.SetPaths(Paths).SetBranch(Branch).SetPurge(true);
 *     const lore_file_reset_to_last_merged_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileResetToLastMergedArgs
{
public:
	FLoreFileResetToLastMergedArgs() = default;

	/** Branch whose last merged revision the files are reset to. */
	LORECORE_API FLoreFileResetToLastMergedArgs& SetBranch(FStringView InBranch) &;

	/** Repository-relative paths to reset. */
	LORECORE_API FLoreFileResetToLastMergedArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Delete the untracked files found under the reset paths. */
	FLoreFileResetToLastMergedArgs& SetPurge(bool bInPurge) &
	{
		Args.purge = StaticCast<uint8>(bInPurge);
		return *this;
	}

	/**
	 * Which side of the merge to restore: 0 is the resolved merge revision, 1 is this branch
	 * ("mine"), 2 is the other branch ("theirs").
	 */
	FLoreFileResetToLastMergedArgs& SetMergeSide(uint32 InMergeSide) &
	{
		Args.merge_side = InMergeSide;
		return *this;
	}

	LORECORE_API operator lore_file_reset_to_last_merged_args_t() const&;
	operator lore_file_reset_to_last_merged_args_t() const&& = delete;

private:
	lore_file_reset_to_last_merged_args_t Args{};

	FLoreString Branch;

	FLoreStringArray Paths;
};

/**
 * The options for staging files for the next commit: which files, how a case-only rename is
 * handled, and how hard to look at directory paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileStageArgs Args;
 *     Args.SetPaths(Paths).SetScan(true);
 *     const lore_file_stage_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileStageArgs
{
public:
	FLoreFileStageArgs() = default;

	/** Repository-relative paths to stage. */
	LORECORE_API FLoreFileStageArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/**
	 * How a path that differs from the staged one only in case is handled: 0 errors out, 1 keeps
	 * the name and updates the file system, 2 renames in the repository.
	 */
	FLoreFileStageArgs& SetCaseChange(uint32 InCaseChange) &
	{
		Args.case_change = InCaseChange;
		return *this;
	}

	/** Walk every directory path recursively on the file system. File paths are unaffected. */
	FLoreFileStageArgs& SetScan(bool bInScan) &
	{
		Args.scan = StaticCast<uint8>(bInScan);
		return *this;
	}

	LORECORE_API operator lore_file_stage_args_t() const&;
	operator lore_file_stage_args_t() const&& = delete;

private:
	lore_file_stage_args_t Args{};

	FLoreStringArray Paths;
};

/**
 * The options for staging files as merge resolutions: which files to stage.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileStageMergeArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_file_stage_merge_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileStageMergeArgs
{
public:
	FLoreFileStageMergeArgs() = default;

	/** Repository-relative paths to stage as merge resolutions. */
	LORECORE_API FLoreFileStageMergeArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_file_stage_merge_args_t() const&;
	operator lore_file_stage_merge_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for staging a file move: where the file is now, and where it goes.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileStageMoveArgs Args;
 *     Args.SetFromPath(FromPath).SetToPath(ToPath);
 *     const lore_file_stage_move_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileStageMoveArgs
{
public:
	FLoreFileStageMoveArgs() = default;

	/** Original path of the file. */
	LORECORE_API FLoreFileStageMoveArgs& SetFromPath(FStringView InFromPath) &;

	/** New path of the file. */
	LORECORE_API FLoreFileStageMoveArgs& SetToPath(FStringView InToPath) &;

	LORECORE_API operator lore_file_stage_move_args_t() const&;
	operator lore_file_stage_move_args_t() const&& = delete;

private:
	FLoreString FromPath;
	FLoreString ToPath;
};

/**
 * The options for removing files from the staged changeset: which files to remove.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileUnstageArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_file_unstage_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileUnstageArgs
{
public:
	FLoreFileUnstageArgs() = default;

	/** Repository-relative paths to unstage. */
	LORECORE_API FLoreFileUnstageArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_file_unstage_args_t() const&;
	operator lore_file_unstage_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for writing a file out: which content to write, by address or by path and revision,
 * and where it lands.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreFileWriteArgs Args;
 *     Args.SetPath(Path).SetRevision(Revision).SetOutput(Output);
 *     const lore_file_write_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreFileWriteArgs
{
public:
	FLoreFileWriteArgs() = default;

	/** Address of the data to write. Takes precedence over the path when set. */
	LORECORE_API FLoreFileWriteArgs& SetAddress(FStringView InAddress) &;

	/** Repository path to the file. Read only when no address is set. */
	LORECORE_API FLoreFileWriteArgs& SetPath(FStringView InPath) &;

	/** Revision to take the file from. Read alongside the path. */
	LORECORE_API FLoreFileWriteArgs& SetRevision(FStringView InRevision) &;

	/** File system path to write to. */
	LORECORE_API FLoreFileWriteArgs& SetOutput(FStringView InOutput) &;

	LORECORE_API operator lore_file_write_args_t() const&;
	operator lore_file_write_args_t() const&& = delete;

private:
	FLoreString Address;
	FLoreString Path;
	FLoreString Revision;
	FLoreString Output;
};

/**
 * The options every Lore operation shares, expressed in UE types.
 *
 * Write-only by design: no getters because the caller already holds every value it set.
 *
 * Setters chain, and each one names the field it sets:
 *
 *     FLoreGlobalArgs Args;
 *     Args.SetRepositoryPath(Repo).SetLocal(true).SetDryRun(true);
 *     const lore_global_args_t Native = Args;
 *
 * The defaults are Lore's own. A fresh instance converts to an all-zero lore_global_args_t, which
 * is what the C API reads as "unset" -- the same state the hand-rolled callers reach by memset.
 *
 * Lifetime: the string spans in the converted struct point into bytes this object owns, so it has
 * to outlive the call it configures. Both ways of getting that wrong are compile errors rather
 * than dangling reads -- the conversion and the setters are all ref-qualified, so a temporary can
 * neither be configured nor converted.
 */
class FLoreGlobalArgs
{
public:
	FLoreGlobalArgs() = default;

	/** Repository path. Encodes to UTF-8 up front; this object owns the bytes from here on. */
	LORECORE_API FLoreGlobalArgs& SetRepositoryPath(FStringView InRepositoryPath) &;

	/**
	 * Directory that relative paths in this call resolve against.
	 *
	 * Worth setting when the call may be carried out by another process, such as the Lore service,
	 * whose own working directory has nothing to do with the caller's. Empty resolves against the
	 * calling process's working directory.
	 */
	LORECORE_API FLoreGlobalArgs& SetWorkingDirectory(FStringView InWorkingDirectory) &;

	/** Correlation ID, for tying the operation's events back to whatever asked for it. */
	LORECORE_API FLoreGlobalArgs& SetCorrelationId(FStringView InCorrelationId) &;

	/** Identity the operation runs as. */
	LORECORE_API FLoreGlobalArgs& SetIdentity(FStringView InIdentity) &;

	/**
	 * Authentication token to use instead of the one in the secure token store. Authorization
	 * tokens are exchanged from it as needed.
	 *
	 * Setting either token puts the call in external-credential mode: leave the identity empty,
	 * since it is read from the token.
	 */
	LORECORE_API FLoreGlobalArgs& SetIdentityToken(FStringView InIdentityToken) &;

	/**
	 * Authorization token to use instead of exchanging one with the auth service. No token
	 * exchanges are made when it is given.
	 *
	 * Setting either token puts the call in external-credential mode: leave the identity empty,
	 * since it is read from the token.
	 */
	LORECORE_API FLoreGlobalArgs& SetAccessToken(FStringView InAccessToken) &;

	/** Force the operation where Lore allows it to be forced. */
	FLoreGlobalArgs& SetForce(bool bInForce) &
	{
		Args.force = StaticCast<uint8>(bInForce);
		return *this;
	}

	/** Run without connecting to the server. */
	FLoreGlobalArgs& SetOffline(bool bInOffline) &
	{
		Args.offline = StaticCast<uint8>(bInOffline);
		return *this;
	}

	/** Use only local data. */
	FLoreGlobalArgs& SetLocal(bool bInLocal) &
	{
		Args.local = StaticCast<uint8>(bInLocal);
		return *this;
	}

	/** Use only remote data. */
	FLoreGlobalArgs& SetRemote(bool bInRemote) &
	{
		Args.remote = StaticCast<uint8>(bInRemote);
		return *this;
	}

	/** Report what would have changed and touch nothing on the local file system. */
	FLoreGlobalArgs& SetDryRun(bool bInDryRun) &
	{
		Args.dry_run = StaticCast<uint8>(bInDryRun);
		return *this;
	}

	/** Maximum parallel connections for bulk data transfer. */
	FLoreGlobalArgs& SetMaxConnections(uint32 InMaxConnections) &
	{
		Args.max_connections = InMaxConnections;
		return *this;
	}

	/** Search limit when iterating revisions. */
	FLoreGlobalArgs& SetSearchLimit(uint32 InSearchLimit) &
	{
		Args.search_limit = InSearchLimit;
		return *this;
	}

	/** Settle for the nearest matching revision when there is no perfect match. */
	FLoreGlobalArgs& SetSearchNearest(bool bInSearchNearest) &
	{
		Args.search_nearest = StaticCast<uint8>(bInSearchNearest);
		return *this;
	}

	/**
	 * Suppress the incremental GC step this operation would otherwise run.
	 */
	FLoreGlobalArgs& SetNoGc(bool bInNoGc) &
	{
		Args.no_gc = StaticCast<uint8>(bInNoGc);
		return *this;
	}

	/**
	 * Use in-memory stores rather than file-backed ones
	 */
	FLoreGlobalArgs& SetInMemory(bool bInInMemory) &
	{
		Args.in_memory = StaticCast<uint8>(bInInMemory);
		return *this;
	}

	/** Maximum number of files processed in parallel. */
	FLoreGlobalArgs& SetFileCountLimit(uint64 InFileCountLimit) &
	{
		Args.file_count_limit = InFileCountLimit;
		return *this;
	}

	/** Maximum total size of the files processed in parallel. */
	FLoreGlobalArgs& SetFileSizeLimit(uint64 InFileSizeLimit) &
	{
		Args.file_size_limit = InFileSizeLimit;
		return *this;
	}

	/** Maximum number of parallel compression tasks. */
	FLoreGlobalArgs& SetCompressTaskLimit(uint64 InCompressTaskLimit) &
	{
		Args.compress_task_limit = InCompressTaskLimit;
		return *this;
	}

	/**
	 * Keep store references alive once the call completes, so consecutive calls in this process
	 * do not pay for an open/close cycle each.
	 */
	FLoreGlobalArgs& SetStoreKeepAlive(bool bInStoreKeepAlive) &
	{
		Args.store_keep_alive = StaticCast<uint8>(bInStoreKeepAlive);
		return *this;
	}

	/**
	 * How long to keep those references alive. Read only when SetStoreKeepAlive(true) is also set.
	 *
	 * Zero is not "no time at all" -- Lore reads it as its own default of ten seconds
	 */
	FLoreGlobalArgs& SetStoreKeepAliveSeconds(uint64 InStoreKeepAliveSeconds) &
	{
		Args.store_keep_alive_seconds = InStoreKeepAliveSeconds;
		return *this;
	}

	/** Force data to storage media during store flush. */
	FLoreGlobalArgs& SetSyncData(bool bInSyncData) &
	{
		Args.sync_data = StaticCast<uint8>(bInSyncData);
		return *this;
	}

	/**
	 * Keep fragment payloads fetched from remote in the local store. Without it only state
	 * fragments and fragments flagged for local cache priority are retained.
	 */
	FLoreGlobalArgs& SetCache(bool bInCache) &
	{
		Args.cache = StaticCast<uint8>(bInCache);
		return *this;
	}

	/**
	 * How much an operation reports about what it cost: 0 reports nothing, 1 adds one statistics
	 * event when the operation finishes, 2 also adds a FragmentWrite event per stored fragment.
	 * A level above the highest known behaves as the highest known.
	 */
	FLoreGlobalArgs& SetStats(uint32 InStats) &
	{
		Args.stats = InStats;
		return *this;
	}

	/**
	 * How often an operation emits progress events, in milliseconds, whatever the stats level.
	 * Zero takes Lore's own default.
	 */
	FLoreGlobalArgs& SetEventIntervalMs(uint64 InEventIntervalMs) &
	{
		Args.event_interval_ms = InEventIntervalMs;
		return *this;
	}

	/**
	 * Which authentication path to take if the server advertises both its gRPC auth service and an
	 * OIDC issuer. The default follows the server's preference.
	 */
	FLoreGlobalArgs& SetAuthMode(lore_auth_mode_t InAuthMode) &
	{
		Args.auth_mode = InAuthMode;
		return *this;
	}

	/**
	 * Treat the remote as a trusted source: payloads fetched from it have only their sizes checked,
	 * are never hashed, and are decompressed only where their content is read.
	 */
	FLoreGlobalArgs& SetTrustRemote(bool bInTrustRemote) &
	{
		Args.trust_remote = StaticCast<uint8>(bInTrustRemote);
		return *this;
	}

	/**
	 * The only way to read this back out, and the reason the type exists.
	 *
	 * Ref-qualified, with the rvalue overload deleted: the spans it returns point into bytes
	 * this object owns, so converting a temporary would hand Lore memory that is freed before 
	 * it reads it.
	 */
	LORECORE_API operator lore_global_args_t() const&;
	operator lore_global_args_t() const&& = delete;

private:
	lore_global_args_t Args{};

	FLoreString RepositoryPath;
	FLoreString WorkingDirectory;
	FLoreString CorrelationId;
	FLoreString Identity;
	FLoreString IdentityToken;
	FLoreString AccessToken;
};

/**
 * The options for adding a layer: which repository supplies it, where it is placed, which source
 * path it starts at, and the metadata key that matches revisions.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLayerAddArgs Args;
 *     Args.SetTargetPath(TargetPath).SetSourceRepository(SourceRepository);
 *     const lore_layer_add_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLayerAddArgs
{
public:
	FLoreLayerAddArgs() = default;

	/** Path within this repository where the layer is placed. */
	LORECORE_API FLoreLayerAddArgs& SetTargetPath(FStringView InTargetPath) &;

	/** Repository to add as a layer. */
	LORECORE_API FLoreLayerAddArgs& SetSourceRepository(FStringView InSourceRepository) &;

	/** Source path within the layer repository where the layer starts. */
	LORECORE_API FLoreLayerAddArgs& SetSourcePath(FStringView InSourcePath) &;

	/** Metadata key used to match revisions between the repositories. */
	LORECORE_API FLoreLayerAddArgs& SetMetadata(FStringView InMetadata) &;

	LORECORE_API operator lore_layer_add_args_t() const&;
	operator lore_layer_add_args_t() const&& = delete;

private:
	FLoreString TargetPath;
	FLoreString SourceRepository;
	FLoreString SourcePath;
	FLoreString Metadata;
};

/**
 * The options for listing the layers: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreLayerListArgs Args;
 *     const lore_layer_list_args_t Native = Args;
 */
class FLoreLayerListArgs
{
public:
	FLoreLayerListArgs() = default;

	operator lore_layer_list_args_t() const& { return lore_layer_list_args_t{}; }
	operator lore_layer_list_args_t() const&& = delete;
};

/**
 * The options for removing a layer: which layer to remove, and whether its untracked files go
 * with it.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLayerRemoveArgs Args;
 *     Args.SetTargetPath(TargetPath).SetPurge(true);
 *     const lore_layer_remove_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLayerRemoveArgs
{
public:
	FLoreLayerRemoveArgs() = default;

	/** Path within this repository where the layer is placed. */
	LORECORE_API FLoreLayerRemoveArgs& SetTargetPath(FStringView InTargetPath) &;

	/** Repository added as a layer at the given path. */
	LORECORE_API FLoreLayerRemoveArgs& SetSourceRepository(FStringView InSourceRepository) &;

	/** Remove all untracked files and directories inside the layer mount. */
	FLoreLayerRemoveArgs& SetPurge(bool bInPurge) &
	{
		Args.purge = StaticCast<uint8>(bInPurge);
		return *this;
	}

	LORECORE_API operator lore_layer_remove_args_t() const&;
	operator lore_layer_remove_args_t() const&& = delete;

private:
	lore_layer_remove_args_t Args{};

	FLoreString TargetPath;
	FLoreString SourceRepository;
};

/**
 * The options for adding a link: which repository is linked, where it is added, which source path
 * it exposes, the pin it starts at, and whether branching is disabled.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLinkAddArgs Args;
 *     Args.SetLink(Link).SetLinkPath(LinkPath).SetPin(Pin);
 *     const lore_link_add_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLinkAddArgs
{
public:
	FLoreLinkAddArgs() = default;

	/** URL of the repository to link. */
	LORECORE_API FLoreLinkAddArgs& SetLink(FStringView InLink) &;

	/** Path within this repository where the link is added. */
	LORECORE_API FLoreLinkAddArgs& SetLinkPath(FStringView InLinkPath) &;

	/** Source path within the linked repository. A `/` or `\` means the root. */
	LORECORE_API FLoreLinkAddArgs& SetSourcePath(FStringView InSourcePath) &;

	/** Branch or revision to set the link pin at. */
	LORECORE_API FLoreLinkAddArgs& SetPin(FStringView InPin) &;

	/** Disable automatic branch creation in the linked repository. */
	FLoreLinkAddArgs& SetDisableBranching(bool bInDisableBranching) &
	{
		Args.disable_branching = StaticCast<uint8>(bInDisableBranching);
		return *this;
	}

	LORECORE_API operator lore_link_add_args_t() const&;
	operator lore_link_add_args_t() const&& = delete;

private:
	lore_link_add_args_t Args{};

	FLoreString Link;
	FLoreString LinkPath;
	FLoreString SourcePath;
	FLoreString Pin;
};

/**
 * The options for reporting a link: which link to describe.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLinkInfoArgs Args;
 *     Args.SetLinkPath(LinkPath);
 *     const lore_link_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLinkInfoArgs
{
public:
	FLoreLinkInfoArgs() = default;

	/** Path within this repository of the link to describe. */
	LORECORE_API FLoreLinkInfoArgs& SetLinkPath(FStringView InLinkPath) &;

	LORECORE_API operator lore_link_info_args_t() const&;
	operator lore_link_info_args_t() const&& = delete;

private:
	FLoreString LinkPath;
};

/**
 * The options for listing the links: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreLinkListArgs Args;
 *     const lore_link_list_args_t Native = Args;
 */
class FLoreLinkListArgs
{
public:
	FLoreLinkListArgs() = default;

	operator lore_link_list_args_t() const& { return lore_link_list_args_t{}; }
	operator lore_link_list_args_t() const&& = delete;
};

/**
 * The options for listing the links with staged changes: none, as Lore's own args struct carries
 * no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreLinkListStagedArgs Args;
 *     const lore_link_list_staged_args_t Native = Args;
 */
class FLoreLinkListStagedArgs
{
public:
	FLoreLinkListStagedArgs() = default;

	operator lore_link_list_staged_args_t() const& { return lore_link_list_staged_args_t{}; }
	operator lore_link_list_staged_args_t() const&& = delete;
};

/**
 * The options for removing a link: which link to remove.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLinkRemoveArgs Args;
 *     Args.SetLinkPath(LinkPath);
 *     const lore_link_remove_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLinkRemoveArgs
{
public:
	FLoreLinkRemoveArgs() = default;

	/** Path within this repository of the link to remove. */
	LORECORE_API FLoreLinkRemoveArgs& SetLinkPath(FStringView InLinkPath) &;

	LORECORE_API operator lore_link_remove_args_t() const&;
	operator lore_link_remove_args_t() const&& = delete;

private:
	FLoreString LinkPath;
};

/**
 * The options for updating a link: which link to update, and the pin it moves to.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLinkUpdateArgs Args;
 *     Args.SetLinkPath(LinkPath).SetPin(Pin);
 *     const lore_link_update_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLinkUpdateArgs
{
public:
	FLoreLinkUpdateArgs() = default;

	/** Path within this repository of the link to update. */
	LORECORE_API FLoreLinkUpdateArgs& SetLinkPath(FStringView InLinkPath) &;

	/** Branch or specific revision to pin the link to. */
	LORECORE_API FLoreLinkUpdateArgs& SetPin(FStringView InPin) &;

	LORECORE_API operator lore_link_update_args_t() const&;
	operator lore_link_update_args_t() const&& = delete;

private:
	FLoreString LinkPath;
	FLoreString Pin;
};

/**
 * The options for acquiring file locks: which files to lock, and on which branch.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLockFileAcquireArgs Args;
 *     Args.SetPaths(Paths).SetBranch(Branch);
 *     const lore_lock_file_acquire_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLockFileAcquireArgs
{
public:
	FLoreLockFileAcquireArgs() = default;

	/** Branch the locks are acquired on. */
	LORECORE_API FLoreLockFileAcquireArgs& SetBranch(FStringView InBranch) &;

	/** Repository-relative paths to acquire locks on. */
	LORECORE_API FLoreLockFileAcquireArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_lock_file_acquire_args_t() const&;
	operator lore_lock_file_acquire_args_t() const&& = delete;

private:
	FLoreString Branch;

	FLoreStringArray Paths;
};

/**
 * The options for a lock query: which branch to look at, and what to narrow the results to.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLockFileQueryArgs Args;
 *     Args.SetBranch(Branch).SetOwner(User);
 *     const lore_lock_file_query_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns, 
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLockFileQueryArgs
{
public:
	FLoreLockFileQueryArgs() = default;

	/** Branch to query locks on. */
	LORECORE_API FLoreLockFileQueryArgs& SetBranch(FStringView InBranch) &;

	/** Owner filter. Empty matches any owner. */
	LORECORE_API FLoreLockFileQueryArgs& SetOwner(FStringView InOwner) &;

	/** Path filter. Empty matches any path. */
	LORECORE_API FLoreLockFileQueryArgs& SetPath(FStringView InPath) &;

	LORECORE_API operator lore_lock_file_query_args_t() const&;
	operator lore_lock_file_query_args_t() const&& = delete;

private:
	FLoreString Branch;
	FLoreString Owner;
	FLoreString Path;
};

/**
 * The options for releasing file locks: which files to unlock, on which branch, and whose locks.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLockFileReleaseArgs Args;
 *     Args.SetPaths(Paths).SetBranch(Branch).SetOwner(User);
 *     const lore_lock_file_release_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLockFileReleaseArgs
{
public:
	FLoreLockFileReleaseArgs() = default;

	/** Branch the locks were acquired on. */
	LORECORE_API FLoreLockFileReleaseArgs& SetBranch(FStringView InBranch) &;

	/** Owner of the locks. */
	LORECORE_API FLoreLockFileReleaseArgs& SetOwner(FStringView InOwner) &;

	/** Owner id of the locks. */
	LORECORE_API FLoreLockFileReleaseArgs& SetOwnerId(FStringView InOwnerId) &;

	/** Repository-relative paths to release locks on. */
	LORECORE_API FLoreLockFileReleaseArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_lock_file_release_args_t() const&;
	operator lore_lock_file_release_args_t() const&& = delete;

private:
	FLoreString Branch;
	FLoreString Owner;
	FLoreString OwnerId;

	FLoreStringArray Paths;
};

/**
 * The options for a lock status report: which files to report on, and on which branch.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreLockFileStatusArgs Args;
 *     Args.SetPaths(Paths).SetBranch(Branch);
 *     const lore_lock_file_status_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreLockFileStatusArgs
{
public:
	FLoreLockFileStatusArgs() = default;

	/** Branch the locks were acquired on. */
	LORECORE_API FLoreLockFileStatusArgs& SetBranch(FStringView InBranch) &;

	/** Repository-relative paths to get the lock status of. */
	LORECORE_API FLoreLockFileStatusArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_lock_file_status_args_t() const&;
	operator lore_lock_file_status_args_t() const&& = delete;

private:
	FLoreString Branch;

	FLoreStringArray Paths;
};

/**
 * The options for subscribing to repository notifications: none, as Lore's own args struct carries no
 * fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreNotificationSubscribeArgs Args;
 *     const lore_notification_subscribe_args_t Native = Args;
 */
class FLoreNotificationSubscribeArgs
{
public:
	FLoreNotificationSubscribeArgs() = default;

	operator lore_notification_subscribe_args_t() const& { return lore_notification_subscribe_args_t{}; }
	operator lore_notification_subscribe_args_t() const&& = delete;
};

/**
 * The options for unsubscribing from repository notifications: none, as Lore's own args struct carries
 * no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreNotificationUnsubscribeArgs Args;
 *     const lore_notification_unsubscribe_args_t Native = Args;
 */
class FLoreNotificationUnsubscribeArgs
{
public:
	FLoreNotificationUnsubscribeArgs() = default;

	operator lore_notification_unsubscribe_args_t() const& { return lore_notification_unsubscribe_args_t{}; }
	operator lore_notification_unsubscribe_args_t() const&& = delete;
};

/**
 * The options for a clone: what to bring down from where, and how to lay it out locally.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryCloneArgs Args;
 *     Args.SetRepositoryUrl(Url).SetRevision(Revision).SetBare(true);
 *     const lore_repository_clone_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryCloneArgs
{
public:
	FLoreRepositoryCloneArgs() = default;

	/** URL of the repository to clone. */
	LORECORE_API FLoreRepositoryCloneArgs& SetRepositoryUrl(FStringView InRepositoryUrl) &;

	/** Revision to clone. Empty takes the tip. */
	LORECORE_API FLoreRepositoryCloneArgs& SetRevision(FStringView InRevision) &;

	/** Client-side view filter. Empty applies none. */
	LORECORE_API FLoreRepositoryCloneArgs& SetView(FStringView InView) &;

	/** Layer module to clone. Empty clones none. */
	LORECORE_API FLoreRepositoryCloneArgs& SetLayer(FStringView InLayer) &;

	/** Metadata key the layer's revisions are matched on. */
	LORECORE_API FLoreRepositoryCloneArgs& SetLayerMetadata(FStringView InLayerMetadata) &;

	/** File holding the list of files to prefetch. */
	LORECORE_API FLoreRepositoryCloneArgs& SetPrefetch(FStringView InPrefetch) &;

	/** Path to use for the shared store. Empty uses the default. */
	LORECORE_API FLoreRepositoryCloneArgs& SetSharedStorePath(FStringView InSharedStorePath) &;

	/** Root files a dependency-based selective clone starts from. */
	LORECORE_API FLoreRepositoryCloneArgs& SetRootFiles(TConstArrayView<FString> InRootFiles) &;

	/** Tags that filter which dependencies are followed during resolution. */
	LORECORE_API FLoreRepositoryCloneArgs& SetDependencyTags(TConstArrayView<FString> InDependencyTags) &;

	/** Clone the state without any files. */
	FLoreRepositoryCloneArgs& SetBare(bool bInBare) &
	{
		Args.bare = StaticCast<uint8>(bInBare);
		return *this;
	}

	/** Use direct file write. */
	FLoreRepositoryCloneArgs& SetDirectFileWrite(bool bInDirectFileWrite) &
	{
		Args.direct_file_write = StaticCast<uint8>(bInDirectFileWrite);
		return *this;
	}

	/** Which virtual file system backs the clone. The default is none: files go straight to disk. */
	FLoreRepositoryCloneArgs& SetVfs(lore_vfs_type_t InVfs) &
	{
		Args.vfs = InVfs;
		return *this;
	}

	/** Whether a shared store backs the clone. The default follows the machine's global setting. */
	FLoreRepositoryCloneArgs& SetUseSharedStore(lore_shared_store_mode_t InUseSharedStore) &
	{
		Args.use_shared_store = InUseSharedStore;
		return *this;
	}

	/** Clone without local repository tracking, leaving the stores in memory only. */
	FLoreRepositoryCloneArgs& SetNoTracking(bool bInNoTracking) &
	{
		Args.no_tracking = StaticCast<uint8>(bInNoTracking);
		return *this;
	}

	/** Follow transitive dependencies rather than only the roots' direct ones. */
	FLoreRepositoryCloneArgs& SetDependencyRecursive(bool bInDependencyRecursive) &
	{
		Args.dependency_recursive = StaticCast<uint8>(bInDependencyRecursive);
		return *this;
	}

	/** How deep dependency traversal goes. Zero is unlimited. */
	FLoreRepositoryCloneArgs& SetDependencyDepthLimit(uint32 InDependencyDepthLimit) &
	{
		Args.dependency_depth_limit = InDependencyDepthLimit;
		return *this;
	}

	LORECORE_API operator lore_repository_clone_args_t() const&;
	operator lore_repository_clone_args_t() const&& = delete;

private:
	lore_repository_clone_args_t Args{};

	FLoreString RepositoryUrl;
	FLoreString Revision;
	FLoreString View;
	FLoreString Layer;
	FLoreString LayerMetadata;
	FLoreString Prefetch;
	FLoreString SharedStorePath;

	FLoreStringArray RootFiles;
	FLoreStringArray DependencyTags;
};

/**
 * The options for a config read: which key to read.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryConfigGetArgs Args;
 *     Args.SetKey(Key);
 *     const lore_repository_config_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryConfigGetArgs
{
public:
	FLoreRepositoryConfigGetArgs() = default;

	/** Config key to read: remote_url or identity. */
	LORECORE_API FLoreRepositoryConfigGetArgs& SetKey(FStringView InKey) &;

	LORECORE_API operator lore_repository_config_get_args_t() const&;
	operator lore_repository_config_get_args_t() const&& = delete;

private:
	FLoreString Key;
};

/**
 * The options for creating a repository: where it goes, and how it is described and stored.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryCreateArgs Args;
 *     Args.SetRepositoryUrl(Url).SetDescription(Description);
 *     const lore_repository_create_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryCreateArgs
{
public:
	FLoreRepositoryCreateArgs() = default;

	/** URL to create the repository at. */
	LORECORE_API FLoreRepositoryCreateArgs& SetRepositoryUrl(FStringView InRepositoryUrl) &;

	/** Description to record on the repository. */
	LORECORE_API FLoreRepositoryCreateArgs& SetDescription(FStringView InDescription) &;

	/** Identifier to give the repository. Empty has Lore generate one. */
	LORECORE_API FLoreRepositoryCreateArgs& SetId(FStringView InId) &;

	/** Path to use for the shared store. Empty uses the default. */
	LORECORE_API FLoreRepositoryCreateArgs& SetSharedStorePath(FStringView InSharedStorePath) &;

	/** Which virtual file system backs the repository. The default is none: files go straight to disk. */
	FLoreRepositoryCreateArgs& SetVfs(lore_vfs_type_t InVfs) &
	{
		Args.vfs = InVfs;
		return *this;
	}

	/** Whether a shared store backs the repository. The default follows the machine's global setting. */
	FLoreRepositoryCreateArgs& SetUseSharedStore(lore_shared_store_mode_t InUseSharedStore) &
	{
		Args.use_shared_store = InUseSharedStore;
		return *this;
	}

	LORECORE_API operator lore_repository_create_args_t() const&;
	operator lore_repository_create_args_t() const&& = delete;

private:
	lore_repository_create_args_t Args{};

	FLoreString RepositoryUrl;
	FLoreString Description;
	FLoreString Id;
	FLoreString SharedStorePath;
};

/**
 * The options for deleting a repository on the remote server: which repository.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryDeleteArgs Args;
 *     Args.SetRepositoryUrl(RepositoryUrl);
 *     const lore_repository_delete_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryDeleteArgs
{
public:
	FLoreRepositoryDeleteArgs() = default;

	/**
	 * URL of the remote repository to delete, or a name or ID resolved against the remote of the
	 * repository at the global repository path.
	 */
	LORECORE_API FLoreRepositoryDeleteArgs& SetRepositoryUrl(FStringView InRepositoryUrl) &;

	LORECORE_API operator lore_repository_delete_args_t() const&;
	operator lore_repository_delete_args_t() const&& = delete;

private:
	FLoreString RepositoryUrl;
};

/**
 * The options for a state dump: which revision to walk, from where, and how far down.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryDumpArgs Args;
 *     Args.SetRevision(Revision).SetPath(Path).SetMaxDepth(Depth);
 *     const lore_repository_dump_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryDumpArgs
{
public:
	FLoreRepositoryDumpArgs() = default;

	/** Revision to dump. Empty dumps the current one. */
	LORECORE_API FLoreRepositoryDumpArgs& SetRevision(FStringView InRevision) &;

	/** Repository-relative path to start from. Empty starts at the root. */
	LORECORE_API FLoreRepositoryDumpArgs& SetPath(FStringView InPath) &;

	/** How deep the tree walk goes. */
	FLoreRepositoryDumpArgs& SetMaxDepth(uint64 InMaxDepth) &
	{
		Args.max_depth = StaticCast<uintptr_t>(InMaxDepth);
		return *this;
	}

	LORECORE_API operator lore_repository_dump_args_t() const&;
	operator lore_repository_dump_args_t() const&& = delete;

private:
	lore_repository_dump_args_t Args{};

	FLoreString Revision;
	FLoreString Path;
};

/**
 * The options for a flush: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryFlushArgs Args;
 *     const lore_repository_flush_args_t Native = Args;
 */
class FLoreRepositoryFlushArgs
{
public:
	FLoreRepositoryFlushArgs() = default;

	operator lore_repository_flush_args_t() const& { return lore_repository_flush_args_t{}; }
	operator lore_repository_flush_args_t() const&& = delete;
};

/**
 * The options for a garbage collection: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryGcArgs Args;
 *     const lore_repository_gc_args_t Native = Args;
 */
class FLoreRepositoryGcArgs
{
public:
	FLoreRepositoryGcArgs() = default;

	operator lore_repository_gc_args_t() const& { return lore_repository_gc_args_t{}; }
	operator lore_repository_gc_args_t() const&& = delete;
};

/**
 * The options for a remote repository query: which repository to ask about.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryInfoArgs Args;
 *     Args.SetRepositoryUrl(Url);
 *     const lore_repository_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryInfoArgs
{
public:
	FLoreRepositoryInfoArgs() = default;

	/** URL of the remote repository to query. */
	LORECORE_API FLoreRepositoryInfoArgs& SetRepositoryUrl(FStringView InRepositoryUrl) &;

	LORECORE_API operator lore_repository_info_args_t() const&;
	operator lore_repository_info_args_t() const&& = delete;

private:
	FLoreString RepositoryUrl;
};

/**
 * The options for an instance delete: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryInstanceDeleteArgs Args;
 *     const lore_repository_instance_delete_args_t Native = Args;
 */
class FLoreRepositoryInstanceDeleteArgs
{
public:
	FLoreRepositoryInstanceDeleteArgs() = default;

	operator lore_repository_instance_delete_args_t() const& { return lore_repository_instance_delete_args_t{}; }
	operator lore_repository_instance_delete_args_t() const&& = delete;
};

/**
 * The options for an instance listing: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryInstanceListArgs Args;
 *     const lore_repository_instance_list_args_t Native = Args;
 */
class FLoreRepositoryInstanceListArgs
{
public:
	FLoreRepositoryInstanceListArgs() = default;

	operator lore_repository_instance_list_args_t() const& { return lore_repository_instance_list_args_t{}; }
	operator lore_repository_instance_list_args_t() const&& = delete;
};

/**
 * The options for an instance move: where the instance moves to.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryInstanceMoveArgs Args;
 *     Args.SetTargetPath(TargetPath);
 *     const lore_repository_instance_move_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryInstanceMoveArgs
{
public:
	FLoreRepositoryInstanceMoveArgs() = default;

	/** Target path for the instance. */
	LORECORE_API FLoreRepositoryInstanceMoveArgs& SetTargetPath(FStringView InTargetPath) &;

	LORECORE_API operator lore_repository_instance_move_args_t() const&;
	operator lore_repository_instance_move_args_t() const&& = delete;

private:
	FLoreString TargetPath;
};

/**
 * The options for an instance prune: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryInstancePruneArgs Args;
 *     const lore_repository_instance_prune_args_t Native = Args;
 */
class FLoreRepositoryInstancePruneArgs
{
public:
	FLoreRepositoryInstancePruneArgs() = default;

	operator lore_repository_instance_prune_args_t() const& { return lore_repository_instance_prune_args_t{}; }
	operator lore_repository_instance_prune_args_t() const&& = delete;
};

/**
 * The options for a repository listing: which remote to list.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryListArgs Args;
 *     Args.SetUrl(Url);
 *     const lore_repository_list_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryListArgs
{
public:
	FLoreRepositoryListArgs() = default;

	/** Remote URL to list repositories from. */
	LORECORE_API FLoreRepositoryListArgs& SetUrl(FStringView InUrl) &;

	LORECORE_API operator lore_repository_list_args_t() const&;
	operator lore_repository_list_args_t() const&& = delete;

private:
	FLoreString Url;
};

/**
 * The options for clearing metadata: which keys to remove.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryMetadataClearArgs Args;
 *     Args.SetKeys(Keys);
 *     const lore_repository_metadata_clear_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryMetadataClearArgs
{
public:
	FLoreRepositoryMetadataClearArgs() = default;

	/** Keys to clear. Empty clears every user-defined key. */
	LORECORE_API FLoreRepositoryMetadataClearArgs& SetKeys(TConstArrayView<FString> InKeys) &;

	LORECORE_API operator lore_repository_metadata_clear_args_t() const&;
	operator lore_repository_metadata_clear_args_t() const&& = delete;

private:
	FLoreStringArray Keys;
};

/**
 * The options for reading metadata: which key to fetch.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryMetadataGetArgs Args;
 *     Args.SetKey(Key);
 *     const lore_repository_metadata_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryMetadataGetArgs
{
public:
	FLoreRepositoryMetadataGetArgs() = default;

	/** Key to fetch. Empty lists every entry. */
	LORECORE_API FLoreRepositoryMetadataGetArgs& SetKey(FStringView InKey) &;

	LORECORE_API operator lore_repository_metadata_get_args_t() const&;
	operator lore_repository_metadata_get_args_t() const&& = delete;

private:
	FLoreString Key;
};

/**
 * The options for writing metadata: the keys, their values, and how each value is encoded, as three
 * parallel arrays the caller has to keep the same length.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryMetadataSetArgs Args;
 *     Args.SetKeys(Keys).SetValues(Values).SetFormats(Formats);
 *     const lore_repository_metadata_set_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryMetadataSetArgs
{
public:
	FLoreRepositoryMetadataSetArgs() = default;

	/** Keys to set. */
	LORECORE_API FLoreRepositoryMetadataSetArgs& SetKeys(TConstArrayView<FString> InKeys) &;

	/** Values to set, each encoded per the format at the same index. */
	LORECORE_API FLoreRepositoryMetadataSetArgs& SetValues(TConstArrayView<FString> InValues) &;

	/** Format of each value. */
	LORECORE_API FLoreRepositoryMetadataSetArgs& SetFormats(
		TConstArrayView<lore_metadata_type_t> InFormats) &;

	LORECORE_API operator lore_repository_metadata_set_args_t() const&;
	operator lore_repository_metadata_set_args_t() const&& = delete;

private:
	FLoreStringArray Keys;
	FLoreStringArray Values;

	FLoreMetadataTypeArray Formats;
};

/**
 * The options for a store release: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryReleaseArgs Args;
 *     const lore_repository_release_args_t Native = Args;
 */
class FLoreRepositoryReleaseArgs
{
public:
	FLoreRepositoryReleaseArgs() = default;

	operator lore_repository_release_args_t() const& { return lore_repository_release_args_t{}; }
	operator lore_repository_release_args_t() const&& = delete;
};

/**
 * The options for a status report: what to include, how hard to look, and where.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryStatusArgs Args;
 *     Args.SetStaged(true).SetScan(true).SetPaths(Paths);
 *     const lore_repository_status_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryStatusArgs
{
public:
	FLoreRepositoryStatusArgs() = default;

	/** Repository-relative paths to limit the report to. Empty reports on all of them. */
	LORECORE_API FLoreRepositoryStatusArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	/** Include the staged state in the report. */
	FLoreRepositoryStatusArgs& SetStaged(bool bInStaged) &
	{
		Args.staged = StaticCast<uint8>(bInStaged);
		return *this;
	}

	/**
	 * Walk the file system under each requested path and reconcile every file against the current
	 * revision, persisting the refreshed dirty flags. Without it only the existing flags are read.
	 */
	FLoreRepositoryStatusArgs& SetScan(bool bInScan) &
	{
		Args.scan = StaticCast<uint8>(bInScan);
		return *this;
	}

	/**
	 * Re-examine only the files already marked dirty, clearing the flag on any whose content turns
	 * out to match, and persist the result. Structural changes are reported either way.
	 */
	FLoreRepositoryStatusArgs& SetCheckDirty(bool bInCheckDirty) &
	{
		Args.check_dirty = StaticCast<uint8>(bInCheckDirty);
		return *this;
	}

	/** Reset the tracked state before computing the status. */
	FLoreRepositoryStatusArgs& SetReset(bool bInReset) &
	{
		Args.reset = StaticCast<uint8>(bInReset);
		return *this;
	}

	/** Include the sync point in the report. */
	FLoreRepositoryStatusArgs& SetSyncPoint(bool bInSyncPoint) &
	{
		Args.sync_point = StaticCast<uint8>(bInSyncPoint);
		return *this;
	}

	/** Report the revision only, skipping every diff. */
	FLoreRepositoryStatusArgs& SetRevisionOnly(bool bInRevisionOnly) &
	{
		Args.revision_only = StaticCast<uint8>(bInRevisionOnly);
		return *this;
	}

	/** Count the view-filtered directories and files in the state being reported on. */
	FLoreRepositoryStatusArgs& SetCount(bool bInCount) &
	{
		Args.count = StaticCast<uint8>(bInCount);
		return *this;
	}

	LORECORE_API operator lore_repository_status_args_t() const&;
	operator lore_repository_status_args_t() const&& = delete;

private:
	lore_repository_status_args_t Args{};

	FLoreStringArray Paths;
};

/**
 * The options for an immutable store query: which fragment to look up, and how deep.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryStoreImmutableQueryArgs Args;
 *     Args.SetAddress(Address).SetRecurse(true);
 *     const lore_repository_store_immutable_query_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryStoreImmutableQueryArgs
{
public:
	FLoreRepositoryStoreImmutableQueryArgs() = default;

	/** Fragment address to query. */
	LORECORE_API FLoreRepositoryStoreImmutableQueryArgs& SetAddress(FStringView InAddress) &;

	/** Query the fragment's subfragments as well. */
	FLoreRepositoryStoreImmutableQueryArgs& SetRecurse(bool bInRecurse) &
	{
		Args.recurse = StaticCast<uint8>(bInRecurse);
		return *this;
	}

	LORECORE_API operator lore_repository_store_immutable_query_args_t() const&;
	operator lore_repository_store_immutable_query_args_t() const&& = delete;

private:
	lore_repository_store_immutable_query_args_t Args{};

	FLoreString Address;
};

/**
 * The options for recording an instance's path: none, as Lore's own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreRepositoryUpdatePathArgs Args;
 *     const lore_repository_update_path_args_t Native = Args;
 */
class FLoreRepositoryUpdatePathArgs
{
public:
	FLoreRepositoryUpdatePathArgs() = default;

	operator lore_repository_update_path_args_t() const& { return lore_repository_update_path_args_t{}; }
	operator lore_repository_update_path_args_t() const&& = delete;
};

/**
 * The options for a state verification: what to check, and whether to repair it.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRepositoryVerifyStateArgs Args;
 *     Args.SetPath(Path).SetHeal(true);
 *     const lore_repository_verify_state_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRepositoryVerifyStateArgs
{
public:
	FLoreRepositoryVerifyStateArgs() = default;

	/** Repository-relative path to verify. Empty verifies the whole repository. */
	LORECORE_API FLoreRepositoryVerifyStateArgs& SetPath(FStringView InPath) &;

	/** Repair the inconsistencies found rather than only reporting them. */
	FLoreRepositoryVerifyStateArgs& SetHeal(bool bInHeal) &
	{
		Args.heal = StaticCast<uint8>(bInHeal);
		return *this;
	}

	LORECORE_API operator lore_repository_verify_state_args_t() const&;
	operator lore_repository_verify_state_args_t() const&& = delete;

private:
	lore_repository_verify_state_args_t Args{};

	FLoreString Path;
};

/**
 * The options for one bisect step: the known-good and known-bad ends of the range.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionBisectArgs Args;
 *     Args.SetStart(Start).SetEnd(End);
 *     const lore_revision_bisect_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionBisectArgs
{
public:
	FLoreRevisionBisectArgs() = default;

	/** Starting (known-good) revision of the range. */
	LORECORE_API FLoreRevisionBisectArgs& SetStart(FStringView InStart) &;

	/** Ending (known-bad) revision of the range. */
	LORECORE_API FLoreRevisionBisectArgs& SetEnd(FStringView InEnd) &;

	LORECORE_API operator lore_revision_bisect_args_t() const&;
	operator lore_revision_bisect_args_t() const&& = delete;

private:
	FLoreString Start;
	FLoreString End;
};

/**
 * The options for cherry-picking a revision onto the current branch: the revision, the auto-commit
 * message, whether to auto-commit at all, and the metadata carried over.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionCherryPickArgs Args;
 *     Args.SetRevision(Revision).SetMessage(Message);
 *     const lore_revision_cherry_pick_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionCherryPickArgs
{
public:
	FLoreRevisionCherryPickArgs() = default;

	/** Revision to cherry-pick. */
	LORECORE_API FLoreRevisionCherryPickArgs& SetRevision(FStringView InRevision) &;

	/** Message for the auto-commit when no conflicts arise. Empty uses the picked revision's message. */
	LORECORE_API FLoreRevisionCherryPickArgs& SetMessage(FStringView InMessage) &;

	/** Skip the auto-commit even when no conflicts arise. */
	FLoreRevisionCherryPickArgs& SetNoCommit(bool bInNoCommit) &
	{
		Args.no_commit = StaticCast<uint8>(bInNoCommit);
		return *this;
	}

	/**
	 * Metadata keys to carry from the picked revision onto the revision this creates. Empty carries
	 * nothing; the single entry `*` carries every key that is not reserved to the cherry-pick itself.
	 */
	LORECORE_API FLoreRevisionCherryPickArgs& SetInheritMetadata(
		TConstArrayView<FString> InInheritMetadata) &;

	LORECORE_API operator lore_revision_cherry_pick_args_t() const&;
	operator lore_revision_cherry_pick_args_t() const&& = delete;

private:
	lore_revision_cherry_pick_args_t Args{};

	FLoreString Revision;
	FLoreString Message;

	FLoreStringArray InheritMetadata;
};

/**
 * The options for committing staged changes into a new revision: the message, whether the commit is
 * narrowed to a single link or layer, and the per-link and per-layer messages, as parallel arrays
 * the caller has to keep in step.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionCommitArgs Args;
 *     Args.SetMessage(Message).SetLinkPaths(LinkPaths).SetLinkMessages(LinkMessages);
 *     const lore_revision_commit_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionCommitArgs
{
public:
	FLoreRevisionCommitArgs() = default;

	/** Message for the new revision. */
	LORECORE_API FLoreRevisionCommitArgs& SetMessage(FStringView InMessage) &;

	/** Commit only this linked repository, by mount path relative to the repository root. */
	LORECORE_API FLoreRevisionCommitArgs& SetLink(FStringView InLink) &;

	/** Link mount paths that carry a message of their own. */
	LORECORE_API FLoreRevisionCommitArgs& SetLinkPaths(TConstArrayView<FString> InLinkPaths) &;

	/** Message for each link path. */
	LORECORE_API FLoreRevisionCommitArgs& SetLinkMessages(
		TConstArrayView<FString> InLinkMessages) &;

	/** Commit only this layer, by mount path relative to the repository root. */
	LORECORE_API FLoreRevisionCommitArgs& SetLayer(FStringView InLayer) &;

	/** Layer mount paths that carry a message of their own. */
	LORECORE_API FLoreRevisionCommitArgs& SetLayerPaths(TConstArrayView<FString> InLayerPaths) &;

	/** Message for each layer path. */
	LORECORE_API FLoreRevisionCommitArgs& SetLayerMessages(
		TConstArrayView<FString> InLayerMessages) &;

	LORECORE_API operator lore_revision_commit_args_t() const&;
	operator lore_revision_commit_args_t() const&& = delete;

private:
	FLoreString Message;
	FLoreString Link;
	FLoreString Layer;

	FLoreStringArray LinkPaths;
	FLoreStringArray LinkMessages;
	FLoreStringArray LayerPaths;
	FLoreStringArray LayerMessages;
};

/**
 * The options for amending the most recent revision: the message that replaces the one it carries.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionAmendArgs Args;
 *     Args.SetMessage(Message);
 *     const lore_revision_amend_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionAmendArgs
{
public:
	FLoreRevisionAmendArgs() = default;

	/** Message that replaces the revision's own. */
	LORECORE_API FLoreRevisionAmendArgs& SetMessage(FStringView InMessage) &;

	LORECORE_API operator lore_revision_amend_args_t() const&;
	operator lore_revision_amend_args_t() const&& = delete;

private:
	FLoreString Message;
};

/**
 * The options for reporting on a revision: which one, and how much to report.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionInfoArgs Args;
 *     Args.SetRevision(Revision).SetDelta(true);
 *     const lore_revision_info_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionInfoArgs
{
public:
	FLoreRevisionInfoArgs() = default;

	/** Revision to report on. Empty reports on the current one. */
	LORECORE_API FLoreRevisionInfoArgs& SetRevision(FStringView InRevision) &;

	/** Include the delta against the revision's parent. */
	FLoreRevisionInfoArgs& SetDelta(bool bInDelta) &
	{
		Args.delta = StaticCast<uint8>(bInDelta);
		return *this;
	}

	/** Include the revision's file metadata entries. */
	FLoreRevisionInfoArgs& SetMetadata(bool bInMetadata) &
	{
		Args.metadata = StaticCast<uint8>(bInMetadata);
		return *this;
	}

	LORECORE_API operator lore_revision_info_args_t() const&;
	operator lore_revision_info_args_t() const&& = delete;

private:
	lore_revision_info_args_t Args{};

	FLoreString Revision;
};

/**
 * The options for a file-level diff between two revisions: the two ends, and what to restrict it to.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionDiffArgs Args;
 *     Args.SetRevisionSource(Source).SetRevisionTarget(Target).SetPaths(Paths);
 *     const lore_revision_diff_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionDiffArgs
{
public:
	FLoreRevisionDiffArgs() = default;

	/** Revision to diff from. */
	LORECORE_API FLoreRevisionDiffArgs& SetRevisionSource(FStringView InRevisionSource) &;

	/** Revision to diff to. Empty diffs to the current one. */
	LORECORE_API FLoreRevisionDiffArgs& SetRevisionTarget(FStringView InRevisionTarget) &;

	/** Repository-relative paths to restrict the diff to. Empty diffs everything. */
	LORECORE_API FLoreRevisionDiffArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_revision_diff_args_t() const&;
	operator lore_revision_diff_args_t() const&& = delete;

private:
	FLoreString RevisionSource;
	FLoreString RevisionTarget;

	FLoreStringArray Paths;
};

/**
 * The options for finding revisions: a metadata key and value to match, or a revision number.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionFindArgs Args;
 *     Args.SetKey(Key).SetValue(Value);
 *     const lore_revision_find_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionFindArgs
{
public:
	FLoreRevisionFindArgs() = default;

	/** Metadata key to search for. Non-empty selects the key/value search. */
	LORECORE_API FLoreRevisionFindArgs& SetKey(FStringView InKey) &;

	/** Metadata value the key has to match. */
	LORECORE_API FLoreRevisionFindArgs& SetValue(FStringView InValue) &;

	/** Revision number to search for when no key is set. Zero disables. */
	FLoreRevisionFindArgs& SetNumber(uint64 InNumber) &
	{
		Args.number = InNumber;
		return *this;
	}

	LORECORE_API operator lore_revision_find_args_t() const&;
	operator lore_revision_find_args_t() const&& = delete;

private:
	lore_revision_find_args_t Args{};

	FLoreString Key;
	FLoreString Value;
};

/**
 * The options for a revision history: where to start, what to stay within, and where to stop.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionHistoryArgs Args;
 *     Args.SetBranch(Branch).SetLength(Length);
 *     const lore_revision_history_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionHistoryArgs
{
public:
	FLoreRevisionHistoryArgs() = default;

	/** Revision to start from. Empty starts from the current one. */
	LORECORE_API FLoreRevisionHistoryArgs& SetRevision(FStringView InRevision) &;

	/** Branch to restrict the history to. Empty uses the current one. */
	LORECORE_API FLoreRevisionHistoryArgs& SetBranch(FStringView InBranch) &;

	/** Stop at revisions older than this, in milliseconds since the Unix epoch. Zero disables. */
	FLoreRevisionHistoryArgs& SetDate(uint64 InDate) &
	{
		Args.date = InDate;
		return *this;
	}

	/** How many revisions to list. Zero is unlimited. */
	FLoreRevisionHistoryArgs& SetLength(uint32 InLength) &
	{
		Args.length = InLength;
		return *this;
	}

	/** Stop on reaching a revision that belongs to a different branch. */
	FLoreRevisionHistoryArgs& SetOnlyBranch(bool bInOnlyBranch) &
	{
		Args.only_branch = StaticCast<uint8>(bInOnlyBranch);
		return *this;
	}

	LORECORE_API operator lore_revision_history_args_t() const&;
	operator lore_revision_history_args_t() const&& = delete;

private:
	lore_revision_history_args_t Args{};

	FLoreString Revision;
	FLoreString Branch;
};

/**
 * The options for restoring the current branch to a previously synced revision: the message the
 * restoring revision is committed under.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRestoreArgs Args;
 *     Args.SetMessage(Message);
 *     const lore_revision_restore_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRestoreArgs
{
public:
	FLoreRevisionRestoreArgs() = default;

	/** Message for the restored revision. */
	LORECORE_API FLoreRevisionRestoreArgs& SetMessage(FStringView InMessage) &;

	LORECORE_API operator lore_revision_restore_args_t() const&;
	operator lore_revision_restore_args_t() const&& = delete;

private:
	FLoreString Message;
};

/**
 * The options for clearing a revision's metadata. There are none: the operation removes every key
 * the current revision has, so the type exists only to keep the call shape uniform.
 *
 *     FLoreRevisionMetadataClearArgs Args;
 *     const lore_revision_metadata_clear_args_t Native = Args;
 */
class FLoreRevisionMetadataClearArgs
{
public:
	FLoreRevisionMetadataClearArgs() = default;

	LORECORE_API operator lore_revision_metadata_clear_args_t() const&;
	operator lore_revision_metadata_clear_args_t() const&& = delete;
};

/**
 * The options for reading one metadata value off a revision: the key, and which revision.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionMetadataGetArgs Args;
 *     Args.SetKey(Key).SetRevision(Revision);
 *     const lore_revision_metadata_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionMetadataGetArgs
{
public:
	FLoreRevisionMetadataGetArgs() = default;

	/** Metadata key to look up. */
	LORECORE_API FLoreRevisionMetadataGetArgs& SetKey(FStringView InKey) &;

	/** Revision to read the key from. Empty reads the current one. */
	LORECORE_API FLoreRevisionMetadataGetArgs& SetRevision(FStringView InRevision) &;

	LORECORE_API operator lore_revision_metadata_get_args_t() const&;
	operator lore_revision_metadata_get_args_t() const&& = delete;

private:
	FLoreString Key;
	FLoreString Revision;
};

/**
 * The options for listing a revision's metadata: which revision to list.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionMetadataListArgs Args;
 *     Args.SetRevision(Revision);
 *     const lore_revision_metadata_list_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionMetadataListArgs
{
public:
	FLoreRevisionMetadataListArgs() = default;

	/** Revision to list the metadata of. Empty lists the current one. */
	LORECORE_API FLoreRevisionMetadataListArgs& SetRevision(FStringView InRevision) &;

	LORECORE_API operator lore_revision_metadata_list_args_t() const&;
	operator lore_revision_metadata_list_args_t() const&& = delete;

private:
	FLoreString Revision;
};

/**
 * The options for writing metadata onto the current revision: the keys, their values, and how each
 * value is encoded, as parallel arrays the caller has to keep in step.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionMetadataSetArgs Args;
 *     Args.SetKeys(Keys).SetValues(Values).SetFormats(Formats);
 *     const lore_revision_metadata_set_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionMetadataSetArgs
{
public:
	FLoreRevisionMetadataSetArgs() = default;

	/** Keys to set. */
	LORECORE_API FLoreRevisionMetadataSetArgs& SetKeys(TConstArrayView<FString> InKeys) &;

	/** Values to set, each encoded per the format at the same index. */
	LORECORE_API FLoreRevisionMetadataSetArgs& SetValues(TConstArrayView<FString> InValues) &;

	/** Format of each value. */
	LORECORE_API FLoreRevisionMetadataSetArgs& SetFormats(
		TConstArrayView<lore_metadata_type_t> InFormats) &;

	LORECORE_API operator lore_revision_metadata_set_args_t() const&;
	operator lore_revision_metadata_set_args_t() const&& = delete;

private:
	FLoreStringArray Keys;
	FLoreStringArray Values;

	FLoreMetadataTypeArray Formats;
};

/**
 * The options for synchronizing the working directory: the target revision, what to do with local
 * changes, and which files to bring across when the sync follows dependencies.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionSyncArgs Args;
 *     Args.SetRevision(Revision).SetRootFiles(RootFiles).SetDependencyRecursive(true);
 *     const lore_revision_sync_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionSyncArgs
{
public:
	FLoreRevisionSyncArgs() = default;

	/** Revision to synchronize to. Empty synchronizes to the branch tip. */
	LORECORE_API FLoreRevisionSyncArgs& SetRevision(FStringView InRevision) &;

	/** Fast forward and keep local changes when the target is a local revision. */
	FLoreRevisionSyncArgs& SetForwardChanges(bool bInForwardChanges) &
	{
		Args.forward_changes = StaticCast<uint8>(bInForwardChanges);
		return *this;
	}

	/** Reset locally modified files to match the incoming revision. */
	FLoreRevisionSyncArgs& SetReset(bool bInReset) &
	{
		Args.reset = StaticCast<uint8>(bInReset);
		return *this;
	}

	/** Files the selective sync starts its dependency walk from. */
	LORECORE_API FLoreRevisionSyncArgs& SetRootFiles(TConstArrayView<FString> InRootFiles) &;

	/** Tags a dependency has to carry to be resolved. */
	LORECORE_API FLoreRevisionSyncArgs& SetDependencyTags(
		TConstArrayView<FString> InDependencyTags) &;

	/** Follow transitive dependencies rather than only the direct ones. */
	FLoreRevisionSyncArgs& SetDependencyRecursive(bool bInDependencyRecursive) &
	{
		Args.dependency_recursive = StaticCast<uint8>(bInDependencyRecursive);
		return *this;
	}

	/** How deep the dependency walk goes. Zero is unlimited. */
	FLoreRevisionSyncArgs& SetDependencyDepthLimit(uint32 InDependencyDepthLimit) &
	{
		Args.dependency_depth_limit = InDependencyDepthLimit;
		return *this;
	}

	/** View filter file to leave the working files materialized under. Empty keeps the current view. */
	LORECORE_API FLoreRevisionSyncArgs& SetView(FStringView InView) &;

	LORECORE_API operator lore_revision_sync_args_t() const&;
	operator lore_revision_sync_args_t() const&& = delete;

private:
	lore_revision_sync_args_t Args{};

	FLoreString Revision;
	FLoreString View;

	FLoreStringArray RootFiles;
	FLoreStringArray DependencyTags;
};

/**
 * The options for reverting the working directory to a revision: which one, and how the result is
 * committed.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRevertArgs Args;
 *     Args.SetRevision(Revision).SetMessage(Message);
 *     const lore_revision_revert_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRevertArgs
{
public:
	FLoreRevisionRevertArgs() = default;

	/** Revision to revert to. */
	LORECORE_API FLoreRevisionRevertArgs& SetRevision(FStringView InRevision) &;

	/** Message for the auto-commit made when no conflicts arise. */
	LORECORE_API FLoreRevisionRevertArgs& SetMessage(FStringView InMessage) &;

	/** Leave the reverted state uncommitted even when no conflicts arise. */
	FLoreRevisionRevertArgs& SetNoCommit(bool bInNoCommit) &
	{
		Args.no_commit = StaticCast<uint8>(bInNoCommit);
		return *this;
	}

	LORECORE_API operator lore_revision_revert_args_t() const&;
	operator lore_revision_revert_args_t() const&& = delete;

private:
	lore_revision_revert_args_t Args{};

	FLoreString Revision;
	FLoreString Message;
};

/**
 * The options for aborting a revert in progress. There are none: the operation discards the whole
 * revert, so the type exists only to keep the call shape uniform.
 *
 *     FLoreRevisionRevertAbortArgs Args;
 *     const lore_revision_revert_abort_args_t Native = Args;
 */
class FLoreRevisionRevertAbortArgs
{
public:
	FLoreRevisionRevertAbortArgs() = default;

	LORECORE_API operator lore_revision_revert_abort_args_t() const&;
	operator lore_revision_revert_abort_args_t() const&& = delete;
};

/**
 * The options for marking revert paths unresolved again: which paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRevertUnresolveArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_revision_revert_unresolve_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRevertUnresolveArgs
{
public:
	FLoreRevisionRevertUnresolveArgs() = default;

	/** Repository-relative paths to mark unresolved. */
	LORECORE_API FLoreRevisionRevertUnresolveArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_revision_revert_unresolve_args_t() const&;
	operator lore_revision_revert_unresolve_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for restarting revert conflict resolution: which paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRevertRestartArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_revision_revert_restart_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRevertRestartArgs
{
public:
	FLoreRevisionRevertRestartArgs() = default;

	/** Repository-relative paths to re-materialize for resolution. */
	LORECORE_API FLoreRevisionRevertRestartArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_revision_revert_restart_args_t() const&;
	operator lore_revision_revert_restart_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for marking revert conflicts resolved: which paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRevertResolveArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_revision_revert_resolve_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRevertResolveArgs
{
public:
	FLoreRevisionRevertResolveArgs() = default;

	/** Repository-relative paths to mark resolved. */
	LORECORE_API FLoreRevisionRevertResolveArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_revision_revert_resolve_args_t() const&;
	operator lore_revision_revert_resolve_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for resolving revert conflicts in favor of "mine": which paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRevertResolveMineArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_revision_revert_resolve_mine_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRevertResolveMineArgs
{
public:
	FLoreRevisionRevertResolveMineArgs() = default;

	/** Repository-relative paths to resolve in favor of "mine". */
	LORECORE_API FLoreRevisionRevertResolveMineArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_revision_revert_resolve_mine_args_t() const&;
	operator lore_revision_revert_resolve_mine_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for resolving revert conflicts in favor of "theirs": which paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionRevertResolveTheirsArgs Args;
 *     Args.SetPaths(Paths);
 *     const lore_revision_revert_resolve_theirs_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionRevertResolveTheirsArgs
{
public:
	FLoreRevisionRevertResolveTheirsArgs() = default;

	/** Repository-relative paths to resolve in favor of "theirs". */
	LORECORE_API FLoreRevisionRevertResolveTheirsArgs& SetPaths(TConstArrayView<FString> InPaths) &;

	LORECORE_API operator lore_revision_revert_resolve_theirs_args_t() const&;
	operator lore_revision_revert_resolve_theirs_args_t() const&& = delete;

private:
	FLoreStringArray Paths;
};

/**
 * The options for loading a revision into an in-memory tree: the storage to read through, the
 * partition the revision belongs to, and the revision itself.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeLoadArgs Args;
 *     Args.SetStore(Store).SetRepository(Repository).SetRevisionHash(RevisionHash);
 *     const lore_revision_tree_load_args_t Native = Args;
 */
class FLoreRevisionTreeLoadArgs
{
public:
	FLoreRevisionTreeLoadArgs() = default;

	/** Open storage handle the tree is loaded against. */
	FLoreRevisionTreeLoadArgs& SetStore(FLoreStore InStore) &
	{
		Args.store = InStore;
		return *this;
	}

	/** Partition the revision belongs to. */
	FLoreRevisionTreeLoadArgs& SetRepository(const FLorePartition& InRepository) &
	{
		Args.repository = InRepository;
		return *this;
	}

	/** Revision to open. All zero opens an empty tree for an initial commit. */
	FLoreRevisionTreeLoadArgs& SetRevisionHash(const FLoreHash& InRevisionHash) &
	{
		Args.revision_hash = InRevisionHash;
		return *this;
	}

	LORECORE_API operator lore_revision_tree_load_args_t() const&;
	operator lore_revision_tree_load_args_t() const&& = delete;

private:
	lore_revision_tree_load_args_t Args{};
};

/**
 * The options for releasing a loaded revision tree: which handle to release.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeCloseArgs Args;
 *     Args.SetId(Id).SetHandle(Handle);
 *     const lore_revision_tree_close_args_t Native = Args;
 */
class FLoreRevisionTreeCloseArgs
{
public:
	FLoreRevisionTreeCloseArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeCloseArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Revision-tree handle to release. */
	FLoreRevisionTreeCloseArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	LORECORE_API operator lore_revision_tree_close_args_t() const&;
	operator lore_revision_tree_close_args_t() const&& = delete;

private:
	lore_revision_tree_close_args_t Args{};
};

/**
 * The options for resolving a path into a node of a loaded revision tree: the tree, and the path.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeResolvePathArgs Args;
 *     Args.SetHandle(Handle).SetPath(Path);
 *     const lore_revision_tree_resolve_path_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeResolvePathArgs
{
public:
	FLoreRevisionTreeResolvePathArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeResolvePathArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Loaded revision-tree handle to resolve against. */
	FLoreRevisionTreeResolvePathArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Path relative to the tree root. Empty resolves to the root node. */
	LORECORE_API FLoreRevisionTreeResolvePathArgs& SetPath(FStringView InPath) &;

	LORECORE_API operator lore_revision_tree_resolve_path_args_t() const&;
	operator lore_revision_tree_resolve_path_args_t() const&& = delete;

private:
	lore_revision_tree_resolve_path_args_t Args{};

	FLoreString Path;
};

/**
 * The options for listing a directory node's children: the tree, and the parent to list.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeListChildrenArgs Args;
 *     Args.SetHandle(Handle).SetParentNodeId(ParentNodeId);
 *     const lore_revision_tree_list_children_args_t Native = Args;
 */
class FLoreRevisionTreeListChildrenArgs
{
public:
	FLoreRevisionTreeListChildrenArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeListChildrenArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Loaded revision-tree handle to read from. */
	FLoreRevisionTreeListChildrenArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Directory node whose children are streamed. */
	FLoreRevisionTreeListChildrenArgs& SetParentNodeId(uint32 InParentNodeId) &
	{
		Args.parent_node_id = InParentNodeId;
		return *this;
	}

	LORECORE_API operator lore_revision_tree_list_children_args_t() const&;
	operator lore_revision_tree_list_children_args_t() const&& = delete;

private:
	lore_revision_tree_list_children_args_t Args{};
};

/**
 * The options for fetching one node's record out of a loaded revision tree: the tree, and the node.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeNodeInfoArgs Args;
 *     Args.SetHandle(Handle).SetNodeId(NodeId);
 *     const lore_revision_tree_node_info_args_t Native = Args;
 */
class FLoreRevisionTreeNodeInfoArgs
{
public:
	FLoreRevisionTreeNodeInfoArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeNodeInfoArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Loaded revision-tree handle to read from. */
	FLoreRevisionTreeNodeInfoArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Node whose record is fetched. */
	FLoreRevisionTreeNodeInfoArgs& SetNodeId(uint32 InNodeId) &
	{
		Args.node_id = InNodeId;
		return *this;
	}

	LORECORE_API operator lore_revision_tree_node_info_args_t() const&;
	operator lore_revision_tree_node_info_args_t() const&& = delete;

private:
	lore_revision_tree_node_info_args_t Args{};
};

/**
 * The options for fetching a loaded revision tree's own revision metadata: which tree.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeInfoArgs Args;
 *     Args.SetId(Id).SetHandle(Handle);
 *     const lore_revision_tree_info_args_t Native = Args;
 */
class FLoreRevisionTreeInfoArgs
{
public:
	FLoreRevisionTreeInfoArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeInfoArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Loaded revision-tree handle whose revision metadata is fetched. */
	FLoreRevisionTreeInfoArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	LORECORE_API operator lore_revision_tree_info_args_t() const&;
	operator lore_revision_tree_info_args_t() const&& = delete;

private:
	lore_revision_tree_info_args_t Args{};
};

/**
 * The options for rebuilding a node's full path: the tree, and the node.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeNodePathArgs Args;
 *     Args.SetHandle(Handle).SetNodeId(NodeId);
 *     const lore_revision_tree_node_path_args_t Native = Args;
 */
class FLoreRevisionTreeNodePathArgs
{
public:
	FLoreRevisionTreeNodePathArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeNodePathArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Loaded revision-tree handle to read from. */
	FLoreRevisionTreeNodePathArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Node whose path is rebuilt by walking its parents. */
	FLoreRevisionTreeNodePathArgs& SetNodeId(uint32 InNodeId) &
	{
		Args.node_id = InNodeId;
		return *this;
	}

	LORECORE_API operator lore_revision_tree_node_path_args_t() const&;
	operator lore_revision_tree_node_path_args_t() const&& = delete;

private:
	lore_revision_tree_node_path_args_t Args{};
};

/**
 * The options for adding nodes to a loaded revision tree: the tree, and the nodes to add.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeAddArgs Args;
 *     Args.SetHandle(Handle).SetEntries(Entries);
 *     const lore_revision_tree_add_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeAddArgs
{
public:
	FLoreRevisionTreeAddArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeAddArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to mutate. */
	FLoreRevisionTreeAddArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Nodes to add, each reported on individually. */
	LORECORE_API FLoreRevisionTreeAddArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeAddEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_add_args_t() const&;
	operator lore_revision_tree_add_args_t() const&& = delete;

private:
	lore_revision_tree_add_args_t Args{};

	FLoreRevisionTreeAddEntryArray Entries;
};

/**
 * The options for removing subtrees from a loaded revision tree: the tree, and the subtrees to
 * remove.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeDeleteArgs Args;
 *     Args.SetHandle(Handle).SetEntries(Entries);
 *     const lore_revision_tree_delete_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeDeleteArgs
{
public:
	FLoreRevisionTreeDeleteArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeDeleteArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to mutate. */
	FLoreRevisionTreeDeleteArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Subtrees to remove, each reported on individually. */
	LORECORE_API FLoreRevisionTreeDeleteArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeDeleteEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_delete_args_t() const&;
	operator lore_revision_tree_delete_args_t() const&& = delete;

private:
	lore_revision_tree_delete_args_t Args{};

	FLoreRevisionTreeDeleteEntryArray Entries;
};

/**
 * The options for rewriting leaf nodes of a loaded revision tree: the tree, and the nodes to
 * rewrite.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeModifyArgs Args;
 *     Args.SetHandle(Handle).SetEntries(Entries);
 *     const lore_revision_tree_modify_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeModifyArgs
{
public:
	FLoreRevisionTreeModifyArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeModifyArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to mutate. */
	FLoreRevisionTreeModifyArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Nodes to rewrite, each reported on individually. */
	LORECORE_API FLoreRevisionTreeModifyArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeModifyEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_modify_args_t() const&;
	operator lore_revision_tree_modify_args_t() const&& = delete;

private:
	lore_revision_tree_modify_args_t Args{};

	FLoreRevisionTreeModifyEntryArray Entries;
};

/**
 * The options for moving nodes within a loaded revision tree: the tree, and the nodes to move.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeMoveArgs Args;
 *     Args.SetHandle(Handle).SetEntries(Entries);
 *     const lore_revision_tree_move_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeMoveArgs
{
public:
	FLoreRevisionTreeMoveArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeMoveArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to mutate. */
	FLoreRevisionTreeMoveArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Nodes to move, each reported on individually. */
	LORECORE_API FLoreRevisionTreeMoveArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeMoveEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_move_args_t() const&;
	operator lore_revision_tree_move_args_t() const&& = delete;

private:
	lore_revision_tree_move_args_t Args{};

	FLoreRevisionTreeMoveEntryArray Entries;
};

/**
 * The options for recording metadata on a loaded revision tree: the tree, and the pairs to record.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeMetadataSetArgs Args;
 *     Args.SetHandle(Handle).SetEntries(Entries);
 *     const lore_revision_tree_metadata_set_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeMetadataSetArgs
{
public:
	FLoreRevisionTreeMetadataSetArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeMetadataSetArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to mutate. */
	FLoreRevisionTreeMetadataSetArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Pairs to record, each reported on individually. A later entry overwrites an earlier key. */
	LORECORE_API FLoreRevisionTreeMetadataSetArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeMetadataSetEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_metadata_set_args_t() const&;
	operator lore_revision_tree_metadata_set_args_t() const&& = delete;

private:
	lore_revision_tree_metadata_set_args_t Args{};

	FLoreRevisionTreeMetadataSetEntryArray Entries;
};

/**
 * The options for reading metadata off a loaded revision tree: the tree, the keys, and whether the
 * read falls back to the loaded revision.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeMetadataGetArgs Args;
 *     Args.SetHandle(Handle).SetIncludeRevision(true).SetEntries(Entries);
 *     const lore_revision_tree_metadata_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeMetadataGetArgs
{
public:
	FLoreRevisionTreeMetadataGetArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeMetadataGetArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to read from. */
	FLoreRevisionTreeMetadataGetArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Also fall back to the loaded revision for a key the tree has no entry of its own for. */
	FLoreRevisionTreeMetadataGetArgs& SetIncludeRevision(bool bInIncludeRevision) &
	{
		Args.include_revision = StaticCast<uint8>(bInIncludeRevision);
		return *this;
	}

	/** Keys to read, each one that resolves reported on individually. */
	LORECORE_API FLoreRevisionTreeMetadataGetArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeMetadataGetEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_metadata_get_args_t() const&;
	operator lore_revision_tree_metadata_get_args_t() const&& = delete;

private:
	lore_revision_tree_metadata_get_args_t Args{};

	FLoreRevisionTreeMetadataGetEntryArray Entries;
};

/**
 * The options for removing metadata from a loaded revision tree: the tree, and the keys to remove.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeMetadataClearArgs Args;
 *     Args.SetHandle(Handle).SetEntries(Entries);
 *     const lore_revision_tree_metadata_clear_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreRevisionTreeMetadataClearArgs
{
public:
	FLoreRevisionTreeMetadataClearArgs() = default;

	/** Correlation id echoed back on the batch's completion event. */
	FLoreRevisionTreeMetadataClearArgs& SetBatchId(uint64 InBatchId) &
	{
		Args.batch_id = InBatchId;
		return *this;
	}

	/** Loaded revision-tree handle to mutate. */
	FLoreRevisionTreeMetadataClearArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Keys to remove, each reported on individually. A key that is not set is a no-op. */
	LORECORE_API FLoreRevisionTreeMetadataClearArgs& SetEntries(
		TConstArrayView<FLoreRevisionTreeMetadataClearEntry> InEntries) &;

	LORECORE_API operator lore_revision_tree_metadata_clear_args_t() const&;
	operator lore_revision_tree_metadata_clear_args_t() const&& = delete;

private:
	lore_revision_tree_metadata_clear_args_t Args{};

	FLoreRevisionTreeMetadataClearEntryArray Entries;
};

/**
 * The options for freezing a loaded revision tree into a revision: the tree, and whether the new
 * revision is uploaded as well as written locally.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreRevisionTreeCommitArgs Args;
 *     Args.SetHandle(Handle).SetRemoteWrite(true);
 *     const lore_revision_tree_commit_args_t Native = Args;
 */
class FLoreRevisionTreeCommitArgs
{
public:
	FLoreRevisionTreeCommitArgs() = default;

	/** Correlation id echoed back on this call's events. */
	FLoreRevisionTreeCommitArgs& SetId(uint64 InId) &
	{
		Args.id = InId;
		return *this;
	}

	/** Loaded revision-tree handle to freeze and commit. */
	FLoreRevisionTreeCommitArgs& SetHandle(FLoreRevisionTree InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Upload the new revision to the remote as well as writing it locally. */
	FLoreRevisionTreeCommitArgs& SetRemoteWrite(bool bInRemoteWrite) &
	{
		Args.options.remote_write = StaticCast<uint8>(bInRemoteWrite);
		return *this;
	}

	LORECORE_API operator lore_revision_tree_commit_args_t() const&;
	operator lore_revision_tree_commit_args_t() const&& = delete;

private:
	lore_revision_tree_commit_args_t Args{};
};

/**
 * The options for naming the executable the Lore background service runs from: the executable.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreServiceSetExecutableArgs Args;
 *     Args.SetExecutable(Executable);
 *     const lore_service_set_executable_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreServiceSetExecutableArgs
{
public:
	FLoreServiceSetExecutableArgs() = default;

	/**
	 * Path of the executable to start as the service. Empty clears the setting, which prevents
	 * auto-starting the service but still connects to one already running.
	 */
	LORECORE_API FLoreServiceSetExecutableArgs& SetExecutable(FStringView InExecutable) &;

	LORECORE_API operator lore_service_set_executable_args_t() const&;
	operator lore_service_set_executable_args_t() const&& = delete;

private:
	FLoreString Executable;
};

/**
 * The options for setting whether commands are carried out by the Lore background service: the new
 * setting.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreServiceSetUseAutomaticallyArgs Args;
 *     Args.SetEnabled(true);
 *     const lore_service_set_use_automatically_args_t Native = Args;
 */
class FLoreServiceSetUseAutomaticallyArgs
{
public:
	FLoreServiceSetUseAutomaticallyArgs() = default;

	/** Carry out commands in the service rather than in the calling process. */
	FLoreServiceSetUseAutomaticallyArgs& SetEnabled(bool bInEnabled) &
	{
		Args.enabled = StaticCast<uint8>(bInEnabled);
		return *this;
	}

	LORECORE_API operator lore_service_set_use_automatically_args_t() const&;
	operator lore_service_set_use_automatically_args_t() const&& = delete;

private:
	lore_service_set_use_automatically_args_t Args{};
};

/**
 * The options for starting the Lore service process for the current repository: none, as Lore's
 * own args struct carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreServiceStartArgs Args;
 *     const lore_service_start_args_t Native = Args;
 */
class FLoreServiceStartArgs
{
public:
	FLoreServiceStartArgs() = default;

	operator lore_service_start_args_t() const& { return lore_service_start_args_t{}; }
	operator lore_service_start_args_t() const&& = delete;
};

/**
 * The options for reporting the Lore background service's status: none, as Lore's own args struct
 * carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreServiceStatusArgs Args;
 *     const lore_service_status_args_t Native = Args;
 */
class FLoreServiceStatusArgs
{
public:
	FLoreServiceStatusArgs() = default;

	operator lore_service_status_args_t() const& { return lore_service_status_args_t{}; }
	operator lore_service_status_args_t() const&& = delete;
};

/**
 * The options for stopping the Lore service process: none, as Lore's own args struct carries no
 * fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreServiceStopArgs Args;
 *     const lore_service_stop_args_t Native = Args;
 */
class FLoreServiceStopArgs
{
public:
	FLoreServiceStopArgs() = default;

	operator lore_service_stop_args_t() const& { return lore_service_stop_args_t{}; }
	operator lore_service_stop_args_t() const&& = delete;
};

/**
 * The options for creating a new shared store: the remote backing it, where it is created, and
 * whether it becomes the default.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreSharedStoreCreateArgs Args;
 *     Args.SetRemoteUrl(RemoteUrl).SetPath(Path);
 *     const lore_shared_store_create_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreSharedStoreCreateArgs
{
public:
	FLoreSharedStoreCreateArgs() = default;

	/** Remote URL backing the store. */
	LORECORE_API FLoreSharedStoreCreateArgs& SetRemoteUrl(FStringView InRemoteUrl) &;

	/** Path where the store will be created. Empty uses the default location. */
	LORECORE_API FLoreSharedStoreCreateArgs& SetPath(FStringView InPath) &;

	/** Set this as the default shared store in the global config. */
	FLoreSharedStoreCreateArgs& SetMakeDefault(bool bInMakeDefault) &
	{
		Args.make_default = StaticCast<uint8>(bInMakeDefault);
		return *this;
	}

	LORECORE_API operator lore_shared_store_create_args_t() const&;
	operator lore_shared_store_create_args_t() const&& = delete;

private:
	lore_shared_store_create_args_t Args{};

	FLoreString RemoteUrl;
	FLoreString Path;
};

/**
 * The options for querying the configured default shared store: none, as Lore's own args struct
 * carries no fields.
 *
 * No setters and no owned bytes, so the type is only ever default-constructed and converted:
 *
 *     FLoreSharedStoreInfoArgs Args;
 *     const lore_shared_store_info_args_t Native = Args;
 */
class FLoreSharedStoreInfoArgs
{
public:
	FLoreSharedStoreInfoArgs() = default;

	operator lore_shared_store_info_args_t() const& { return lore_shared_store_info_args_t{}; }
	operator lore_shared_store_info_args_t() const&& = delete;
};

/**
 * The options for listing every registered shared store: whether the instances using each are
 * searched for too.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreSharedStoreListArgs Args;
 *     Args.SetIncludeInstances(true);
 *     const lore_shared_store_list_args_t Native = Args;
 */
class FLoreSharedStoreListArgs
{
public:
	FLoreSharedStoreListArgs() = default;

	/** Load each shared store to search for the instances using it. */
	FLoreSharedStoreListArgs& SetIncludeInstances(bool bInIncludeInstances) &
	{
		Args.include_instances = StaticCast<uint8>(bInIncludeInstances);
		return *this;
	}

	LORECORE_API operator lore_shared_store_list_args_t() const&;
	operator lore_shared_store_list_args_t() const&& = delete;

private:
	lore_shared_store_list_args_t Args{};
};

/**
 * The options for setting whether to automatically use the shared store: the new setting.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreSharedStoreSetUseAutomaticallyArgs Args;
 *     Args.SetEnabled(true);
 *     const lore_shared_store_set_use_automatically_args_t Native = Args;
 */
class FLoreSharedStoreSetUseAutomaticallyArgs
{
public:
	FLoreSharedStoreSetUseAutomaticallyArgs() = default;

	/** Automatically use the shared store. */
	FLoreSharedStoreSetUseAutomaticallyArgs& SetEnabled(bool bInEnabled) &
	{
		Args.enabled = StaticCast<uint8>(bInEnabled);
		return *this;
	}

	LORECORE_API operator lore_shared_store_set_use_automatically_args_t() const&;
	operator lore_shared_store_set_use_automatically_args_t() const&& = delete;

private:
	lore_shared_store_set_use_automatically_args_t Args{};
};

/**
 * The options for opening a content-addressed storage handle: the repository to open or the
 * in-memory store to create, the remote endpoint the handle consults, and the background GC
 * targets.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageOpenArgs Args;
 *     Args.SetRepositoryPath(RepositoryPath).SetRemoteUrl(RemoteUrl);
 *     const lore_storage_open_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageOpenArgs
{
public:
	FLoreStorageOpenArgs() = default;

	/** Path to an existing lore repository. Must be empty when in-memory is set. */
	LORECORE_API FLoreStorageOpenArgs& SetRepositoryPath(FStringView InRepositoryPath) &;

	/** Open a fresh in-memory store. The repository path must then be empty. */
	FLoreStorageOpenArgs& SetInMemory(bool bInInMemory) &
	{
		Args.in_memory = StaticCast<uint8>(bInInMemory);
		return *this;
	}

	/**
	 * gRPC endpoint of the peer storage service, consulted by the ops that have a remote path.
	 * Empty leaves the handle with no remote: the native activation flag exists only to switch on
	 * a config struct whose sole content is this URL, so it is derived rather than set separately.
	 */
	LORECORE_API FLoreStorageOpenArgs& SetRemoteUrl(FStringView InRemoteUrl) &;

	/**
	 * Trust the handle's remote, as the globals' trust-remote does: payloads fetched from it have
	 * only their sizes checked and are never hashed. Payloads the local store holds are never hashed
	 * either way.
	 */
	FLoreStorageOpenArgs& SetSkipVerify(bool bInSkipVerify) &
	{
		Args.skip_verify = StaticCast<uint8>(bInSkipVerify);
		return *this;
	}

	/**
	 * Soft cap on total immutable-store bytes. A non-zero cache target enables incremental
	 * background GC; 0 then selects the default. Shared disk backends inherit the first opener's
	 * value.
	 */
	FLoreStorageOpenArgs& SetCacheTargetBytes(uint64 InCacheTargetBytes) &
	{
		Args.cache_target_bytes = InCacheTargetBytes;
		return *this;
	}

	/**
	 * Soft cap on immutable-store fragment count. A non-zero cache target enables incremental
	 * background GC; 0 then selects the default.
	 */
	FLoreStorageOpenArgs& SetCacheTargetFragments(uint64 InCacheTargetFragments) &
	{
		Args.cache_target_fragments = InCacheTargetFragments;
		return *this;
	}

	LORECORE_API operator lore_storage_open_args_t() const&;
	operator lore_storage_open_args_t() const&& = delete;

private:
	lore_storage_open_args_t Args{};

	FLoreString RepositoryPath;
	FLoreString RemoteUrl;
};

/**
 * The options for storing buffers as content: the storage handle, and the buffers to store.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStoragePutArgs Args;
 *     Args.SetHandle(Handle).SetItems(MoveTemp(Items));
 *     const lore_storage_put_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStoragePutArgs
{
public:
	FLoreStoragePutArgs() = default;

	/** Open storage handle. */
	FLoreStoragePutArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Buffers to store, moved in; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStoragePutArgs& SetItems(TArray<FLoreStoragePutItem>&& InItems) &;

	LORECORE_API operator lore_storage_put_args_t() const&;
	operator lore_storage_put_args_t() const&& = delete;

private:
	lore_storage_put_args_t Args{};

	FLoreStoragePutItemArray Items;
};

/**
 * The options for reading content out of a store: the storage handle, and the addresses to read.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageGetArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_get_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageGetArgs
{
public:
	FLoreStorageGetArgs() = default;

	/** Open storage handle. */
	FLoreStorageGetArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Addresses to read; each runs independently and emits its own event sequence. */
	LORECORE_API FLoreStorageGetArgs& SetItems(TConstArrayView<FLoreStorageGetItem> InItems) &;

	LORECORE_API operator lore_storage_get_args_t() const&;
	operator lore_storage_get_args_t() const&& = delete;

private:
	lore_storage_get_args_t Args{};

	FLoreStorageGetItemArray Items;
};

/**
 * The options for reading the content a mutable key names: the storage handle, and the keys to
 * resolve and read.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageGetResolvedArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_get_resolved_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageGetResolvedArgs
{
public:
	FLoreStorageGetResolvedArgs() = default;

	/** Open storage handle. */
	FLoreStorageGetResolvedArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Keys to resolve and read; each runs independently and emits its own event sequence. */
	LORECORE_API FLoreStorageGetResolvedArgs& SetItems(
		TConstArrayView<FLoreStorageGetResolvedItem> InItems) &;

	LORECORE_API operator lore_storage_get_resolved_args_t() const&;
	operator lore_storage_get_resolved_args_t() const&& = delete;

private:
	lore_storage_get_resolved_args_t Args{};

	FLoreStorageGetResolvedItemArray Items;
};

/**
 * The options for storing buffers and publishing them under mutable keys: the storage handle, and
 * the buffers to store.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStoragePutResolvedArgs Args;
 *     Args.SetHandle(Handle).SetItems(MoveTemp(Items));
 *     const lore_storage_put_resolved_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStoragePutResolvedArgs
{
public:
	FLoreStoragePutResolvedArgs() = default;

	/** Open storage handle. */
	FLoreStoragePutResolvedArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Buffers to store and publish, moved in; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStoragePutResolvedArgs& SetItems(
		TArray<FLoreStoragePutResolvedItem>&& InItems) &;

	LORECORE_API operator lore_storage_put_resolved_args_t() const&;
	operator lore_storage_put_resolved_args_t() const&& = delete;

private:
	lore_storage_put_resolved_args_t Args{};

	FLoreStoragePutResolvedItemArray Items;
};

/**
 * The options for releasing an open storage handle: which handle to release.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageCloseArgs Args;
 *     Args.SetHandle(Handle);
 *     const lore_storage_close_args_t Native = Args;
 */
class FLoreStorageCloseArgs
{
public:
	FLoreStorageCloseArgs() = default;

	/** Handle to release. */
	FLoreStorageCloseArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	LORECORE_API operator lore_storage_close_args_t() const&;
	operator lore_storage_close_args_t() const&& = delete;

private:
	lore_storage_close_args_t Args{};
};

/**
 * The options for flushing a storage handle's pending writes: which handle to flush.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageFlushArgs Args;
 *     Args.SetHandle(Handle);
 *     const lore_storage_flush_args_t Native = Args;
 */
class FLoreStorageFlushArgs
{
public:
	FLoreStorageFlushArgs() = default;

	/** Open handle whose pending writes to flush. */
	FLoreStorageFlushArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	LORECORE_API operator lore_storage_flush_args_t() const&;
	operator lore_storage_flush_args_t() const&& = delete;

private:
	lore_storage_flush_args_t Args{};
};

/**
 * The options for looking up stored content's metadata: the storage handle, and the addresses to
 * look up.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageGetMetadataArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_get_metadata_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageGetMetadataArgs
{
public:
	FLoreStorageGetMetadataArgs() = default;

	/** Open storage handle. */
	FLoreStorageGetMetadataArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Addresses to look up; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageGetMetadataArgs& SetItems(
		TConstArrayView<FLoreStorageGetMetadataItem> InItems) &;

	LORECORE_API operator lore_storage_get_metadata_args_t() const&;
	operator lore_storage_get_metadata_args_t() const&& = delete;

private:
	lore_storage_get_metadata_args_t Args{};

	FLoreStorageGetMetadataItemArray Items;
};

/**
 * The options for deleting stored content: the storage handle, and the addresses to delete.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageObliterateArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_obliterate_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageObliterateArgs
{
public:
	FLoreStorageObliterateArgs() = default;

	/** Open storage handle. */
	FLoreStorageObliterateArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Addresses to delete; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageObliterateArgs& SetItems(
		TConstArrayView<FLoreStorageObliterateItem> InItems) &;

	LORECORE_API operator lore_storage_obliterate_args_t() const&;
	operator lore_storage_obliterate_args_t() const&& = delete;

private:
	lore_storage_obliterate_args_t Args{};

	FLoreStorageObliterateItemArray Items;
};

/**
 * The options for reading the mutable store: the storage handle, and the keys to read.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageMutableLoadArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_mutable_load_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageMutableLoadArgs
{
public:
	FLoreStorageMutableLoadArgs() = default;

	/** Open storage handle. */
	FLoreStorageMutableLoadArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Keys to read; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageMutableLoadArgs& SetItems(
		TConstArrayView<FLoreStorageMutableLoadItem> InItems) &;

	LORECORE_API operator lore_storage_mutable_load_args_t() const&;
	operator lore_storage_mutable_load_args_t() const&& = delete;

private:
	lore_storage_mutable_load_args_t Args{};

	FLoreStorageMutableLoadItemArray Items;
};

/**
 * The options for writing the mutable store: the storage handle, and the key-value pairs to write.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageMutableStoreArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_mutable_store_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageMutableStoreArgs
{
public:
	FLoreStorageMutableStoreArgs() = default;

	/** Open storage handle. */
	FLoreStorageMutableStoreArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Key-value pairs to write; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageMutableStoreArgs& SetItems(
		TConstArrayView<FLoreStorageMutableStoreItem> InItems) &;

	LORECORE_API operator lore_storage_mutable_store_args_t() const&;
	operator lore_storage_mutable_store_args_t() const&& = delete;

private:
	lore_storage_mutable_store_args_t Args{};

	FLoreStorageMutableStoreItemArray Items;
};

/**
 * The options for conditionally replacing mutable-store values: the storage handle, and the swaps
 * to perform.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageMutableCompareAndSwapArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_mutable_compare_and_swap_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageMutableCompareAndSwapArgs
{
public:
	FLoreStorageMutableCompareAndSwapArgs() = default;

	/** Open storage handle. */
	FLoreStorageMutableCompareAndSwapArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Swaps to perform; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageMutableCompareAndSwapArgs& SetItems(
		TConstArrayView<FLoreStorageMutableCompareAndSwapItem> InItems) &;

	LORECORE_API operator lore_storage_mutable_compare_and_swap_args_t() const&;
	operator lore_storage_mutable_compare_and_swap_args_t() const&& = delete;

private:
	lore_storage_mutable_compare_and_swap_args_t Args{};

	FLoreStorageMutableCompareAndSwapItemArray Items;
};

/**
 * The options for listing the mutable store: the storage handle, and the listings to perform.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageMutableListArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_mutable_list_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageMutableListArgs
{
public:
	FLoreStorageMutableListArgs() = default;

	/** Open storage handle. */
	FLoreStorageMutableListArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/**
	 * Listings to perform; each runs independently and emits its own entries and terminal event.
	 */
	LORECORE_API FLoreStorageMutableListArgs& SetItems(
		TConstArrayView<FLoreStorageMutableListItem> InItems) &;

	LORECORE_API operator lore_storage_mutable_list_args_t() const&;
	operator lore_storage_mutable_list_args_t() const&& = delete;

private:
	lore_storage_mutable_list_args_t Args{};

	FLoreStorageMutableListItemArray Items;
};

/**
 * The options for relocating stored content: the storage handle, and the copies to perform.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageCopyArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_copy_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageCopyArgs
{
public:
	FLoreStorageCopyArgs() = default;

	/** Open storage handle. */
	FLoreStorageCopyArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Copy requests; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageCopyArgs& SetItems(TConstArrayView<FLoreStorageCopyItem> InItems) &;

	LORECORE_API operator lore_storage_copy_args_t() const&;
	operator lore_storage_copy_args_t() const&& = delete;

private:
	lore_storage_copy_args_t Args{};

	FLoreStorageCopyItemArray Items;
};

/**
 * The options for storing files as content: the storage handle, and the files to store.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStoragePutFileArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_put_file_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStoragePutFileArgs
{
public:
	FLoreStoragePutFileArgs() = default;

	/** Open storage handle. */
	FLoreStoragePutFileArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Files to store; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStoragePutFileArgs& SetItems(
		TConstArrayView<FLoreStoragePutFileItem> InItems) &;

	LORECORE_API operator lore_storage_put_file_args_t() const&;
	operator lore_storage_put_file_args_t() const&& = delete;

private:
	lore_storage_put_file_args_t Args{};

	FLoreStoragePutFileItemArray Items;
};

/**
 * The options for writing stored content out to files: the storage handle, and the addresses and
 * destination paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageGetFileArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_get_file_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageGetFileArgs
{
public:
	FLoreStorageGetFileArgs() = default;

	/** Open storage handle. */
	FLoreStorageGetFileArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Addresses and destination paths; each runs independently. */
	LORECORE_API FLoreStorageGetFileArgs& SetItems(
		TConstArrayView<FLoreStorageGetFileItem> InItems) &;

	LORECORE_API operator lore_storage_get_file_args_t() const&;
	operator lore_storage_get_file_args_t() const&& = delete;

private:
	lore_storage_get_file_args_t Args{};

	FLoreStorageGetFileItemArray Items;
};

/**
 * The options for storing files and publishing them under mutable keys: the storage handle, and the
 * files to store.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStoragePutFileResolvedArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_put_file_resolved_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStoragePutFileResolvedArgs
{
public:
	FLoreStoragePutFileResolvedArgs() = default;

	/** Open storage handle. */
	FLoreStoragePutFileResolvedArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Files to store and publish; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStoragePutFileResolvedArgs& SetItems(
		TConstArrayView<FLoreStoragePutFileResolvedItem> InItems) &;

	LORECORE_API operator lore_storage_put_file_resolved_args_t() const&;
	operator lore_storage_put_file_resolved_args_t() const&& = delete;

private:
	lore_storage_put_file_resolved_args_t Args{};

	FLoreStoragePutFileResolvedItemArray Items;
};

/**
 * The options for writing the content a mutable key names out to files: the storage handle, and the
 * keys and destination paths.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageGetFileResolvedArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_get_file_resolved_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageGetFileResolvedArgs
{
public:
	FLoreStorageGetFileResolvedArgs() = default;

	/** Open storage handle. */
	FLoreStorageGetFileResolvedArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/**
	 * Keys to resolve and destination paths; each runs independently and emits its own completion
	 * event.
	 */
	LORECORE_API FLoreStorageGetFileResolvedArgs& SetItems(
		TConstArrayView<FLoreStorageGetFileResolvedItem> InItems) &;

	LORECORE_API operator lore_storage_get_file_resolved_args_t() const&;
	operator lore_storage_get_file_resolved_args_t() const&& = delete;

private:
	lore_storage_get_file_resolved_args_t Args{};

	FLoreStorageGetFileResolvedItemArray Items;
};

/**
 * The options for pushing locally stored content to the remote: the storage handle, and the
 * addresses to push.
 *
 * Write-only, chaining setters, defaults that are Lore's own:
 *
 *     FLoreStorageUploadArgs Args;
 *     Args.SetHandle(Handle).SetItems(Items);
 *     const lore_storage_upload_args_t Native = Args;
 *
 * Lifetime: the converted struct's spans point into bytes this object owns,
 * and the ref-qualifiers make configuring or converting a temporary a compile error.
 */
class FLoreStorageUploadArgs
{
public:
	FLoreStorageUploadArgs() = default;

	/** Open storage handle; must have been opened with a remote URL. */
	FLoreStorageUploadArgs& SetHandle(FLoreStore InHandle) &
	{
		Args.handle = InHandle;
		return *this;
	}

	/** Addresses to push to remote; each runs independently and emits its own completion event. */
	LORECORE_API FLoreStorageUploadArgs& SetItems(
		TConstArrayView<FLoreStorageUploadItem> InItems) &;

	LORECORE_API operator lore_storage_upload_args_t() const&;
	operator lore_storage_upload_args_t() const&& = delete;

private:
	lore_storage_upload_args_t Args{};

	FLoreStorageUploadItemArray Items;
};
