// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreArgs.h"

FLoreAuthClearArgs::operator lore_auth_clear_args_t() const&
{
	return lore_auth_clear_args_t{};
}

FLoreAuthListArgs::operator lore_auth_list_args_t() const&
{
	return Args;
}

FLoreAuthLocalUserInfoArgs& FLoreAuthLocalUserInfoArgs::SetAuthEndpoint(FStringView InAuthEndpoint) &
{
	AuthEndpoint = FLoreString(InAuthEndpoint);

	return *this;
}

FLoreAuthLocalUserInfoArgs& FLoreAuthLocalUserInfoArgs::SetUserIds(TConstArrayView<FString> InUserIds) &
{
	UserIds = FLoreStringArray(InUserIds);

	return *this;
}

FLoreAuthLocalUserInfoArgs::operator lore_auth_local_user_info_args_t() const&
{
	lore_auth_local_user_info_args_t OutArgs = Args;

	OutArgs.auth_endpoint = AuthEndpoint;
	OutArgs.user_ids = UserIds;

	return OutArgs;
}

FLoreAuthLoginInteractiveArgs& FLoreAuthLoginInteractiveArgs::SetRemoteUrl(FStringView InRemoteUrl) &
{
	RemoteUrl = FLoreString(InRemoteUrl);

	return *this;
}

FLoreAuthLoginInteractiveArgs::operator lore_auth_login_interactive_args_t() const&
{
	lore_auth_login_interactive_args_t OutArgs = Args;

	OutArgs.remote_url = RemoteUrl;

	return OutArgs;
}

FLoreAuthLoginWithTokenArgs& FLoreAuthLoginWithTokenArgs::SetRemoteUrl(FStringView InRemoteUrl) &
{
	RemoteUrl = FLoreString(InRemoteUrl);

	return *this;
}

FLoreAuthLoginWithTokenArgs& FLoreAuthLoginWithTokenArgs::SetToken(FStringView InToken) &
{
	Token = FLoreString(InToken);

	return *this;
}

FLoreAuthLoginWithTokenArgs& FLoreAuthLoginWithTokenArgs::SetTokenType(FStringView InTokenType) &
{
	TokenType = FLoreString(InTokenType);

	return *this;
}

FLoreAuthLoginWithTokenArgs& FLoreAuthLoginWithTokenArgs::SetAuthUrl(FStringView InAuthUrl) &
{
	AuthUrl = FLoreString(InAuthUrl);

	return *this;
}

FLoreAuthLoginWithTokenArgs& FLoreAuthLoginWithTokenArgs::SetClientId(FStringView InClientId) &
{
	ClientId = FLoreString(InClientId);

	return *this;
}

FLoreAuthLoginWithTokenArgs& FLoreAuthLoginWithTokenArgs::SetClientSecret(FStringView InClientSecret) &
{
	ClientSecret = FLoreString(InClientSecret);

	return *this;
}

FLoreAuthLoginWithTokenArgs::operator lore_auth_login_with_token_args_t() const&
{
	lore_auth_login_with_token_args_t OutArgs{};

	OutArgs.remote_url = RemoteUrl;
	OutArgs.token = Token;
	OutArgs.token_type = TokenType;
	OutArgs.auth_url = AuthUrl;
	OutArgs.client_id = ClientId;
	OutArgs.client_secret = ClientSecret;

	return OutArgs;
}

FLoreAuthLogoutArgs& FLoreAuthLogoutArgs::SetAuthUrl(FStringView InAuthUrl) &
{
	AuthUrl = FLoreString(InAuthUrl);

	return *this;
}

FLoreAuthLogoutArgs& FLoreAuthLogoutArgs::SetResource(FStringView InResource) &
{
	Resource = FLoreString(InResource);

	return *this;
}

FLoreAuthLogoutArgs& FLoreAuthLogoutArgs::SetUserId(FStringView InUserId) &
{
	UserId = FLoreString(InUserId);

	return *this;
}

FLoreAuthLogoutArgs::operator lore_auth_logout_args_t() const&
{
	lore_auth_logout_args_t OutArgs{};

	OutArgs.auth_url = AuthUrl;
	OutArgs.resource = Resource;
	OutArgs.user_id = UserId;

	return OutArgs;
}

FLoreAuthUserInfoArgs& FLoreAuthUserInfoArgs::SetUserIds(TConstArrayView<FString> InUserIds) &
{
	UserIds = FLoreStringArray(InUserIds);

	return *this;
}

FLoreAuthUserInfoArgs::operator lore_auth_user_info_args_t() const&
{
	lore_auth_user_info_args_t OutArgs{};

	OutArgs.user_ids = UserIds;

	return OutArgs;
}

FLoreBranchArchiveArgs& FLoreBranchArchiveArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchArchiveArgs& FLoreBranchArchiveArgs::SetLayer(FStringView InLayer) &
{
	Layer = FLoreString(InLayer);

	return *this;
}

FLoreBranchArchiveArgs& FLoreBranchArchiveArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreBranchArchiveArgs::operator lore_branch_archive_args_t() const&
{
	lore_branch_archive_args_t OutArgs = Args;

	OutArgs.branch = Branch;
	OutArgs.layer = Layer;
	OutArgs.link = Link;

	return OutArgs;
}

FLoreBranchCreateArgs& FLoreBranchCreateArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchCreateArgs& FLoreBranchCreateArgs::SetCategory(FStringView InCategory) &
{
	Category = FLoreString(InCategory);

	return *this;
}

FLoreBranchCreateArgs& FLoreBranchCreateArgs::SetId(FStringView InId) &
{
	Id = FLoreString(InId);

	return *this;
}

FLoreBranchCreateArgs::operator lore_branch_create_args_t() const&
{
	lore_branch_create_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.category = Category;
	OutArgs.id = Id;

	return OutArgs;
}

FLoreBranchDiffArgs& FLoreBranchDiffArgs::SetSource(FStringView InSource) &
{
	Source = FLoreString(InSource);

	return *this;
}

FLoreBranchDiffArgs& FLoreBranchDiffArgs::SetTarget(FStringView InTarget) &
{
	Target = FLoreString(InTarget);

	return *this;
}

FLoreBranchDiffArgs& FLoreBranchDiffArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreBranchDiffArgs::operator lore_branch_diff_args_t() const&
{
	lore_branch_diff_args_t OutArgs = Args;

	OutArgs.source = Source;
	OutArgs.target = Target;
	OutArgs.path = Path;

	return OutArgs;
}

FLoreBranchInfoArgs& FLoreBranchInfoArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchInfoArgs& FLoreBranchInfoArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreBranchInfoArgs::operator lore_branch_info_args_t() const&
{
	lore_branch_info_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.link = Link;

	return OutArgs;
}

FLoreBranchLatestListArgs& FLoreBranchLatestListArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchLatestListArgs::operator lore_branch_latest_list_args_t() const&
{
	lore_branch_latest_list_args_t OutArgs = Args;

	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreBranchListArgs::operator lore_branch_list_args_t() const&
{
	return Args;
}

FLoreBranchMergeAbortArgs& FLoreBranchMergeAbortArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreBranchMergeAbortArgs::operator lore_branch_merge_abort_args_t() const&
{
	lore_branch_merge_abort_args_t OutArgs = Args;

	OutArgs.link = Link;

	return OutArgs;
}

FLoreBranchMergeIntoArgs& FLoreBranchMergeIntoArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchMergeIntoArgs& FLoreBranchMergeIntoArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreBranchMergeIntoArgs& FLoreBranchMergeIntoArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreBranchMergeIntoArgs& FLoreBranchMergeIntoArgs::SetInheritMetadata(
	TConstArrayView<FString> InInheritMetadata) &
{
	InheritMetadata = FLoreStringArray(InInheritMetadata);

	return *this;
}

FLoreBranchMergeIntoArgs::operator lore_branch_merge_into_args_t() const&
{
	lore_branch_merge_into_args_t OutArgs = Args;

	OutArgs.branch = Branch;
	OutArgs.message = Message;
	OutArgs.link = Link;
	OutArgs.inherit_metadata = InheritMetadata;

	return OutArgs;
}

FLoreBranchMergeResolveArgs& FLoreBranchMergeResolveArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreBranchMergeResolveArgs::operator lore_branch_merge_resolve_args_t() const&
{
	lore_branch_merge_resolve_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreBranchMergeResolveMineArgs& FLoreBranchMergeResolveMineArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreBranchMergeResolveMineArgs::operator lore_branch_merge_resolve_mine_args_t() const&
{
	lore_branch_merge_resolve_mine_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreBranchMergeResolveTheirsArgs& FLoreBranchMergeResolveTheirsArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreBranchMergeResolveTheirsArgs::operator lore_branch_merge_resolve_theirs_args_t() const&
{
	lore_branch_merge_resolve_theirs_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreBranchMergeRestartArgs& FLoreBranchMergeRestartArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreBranchMergeRestartArgs::operator lore_branch_merge_restart_args_t() const&
{
	lore_branch_merge_restart_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreBranchMergeStartArgs& FLoreBranchMergeStartArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchMergeStartArgs& FLoreBranchMergeStartArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreBranchMergeStartArgs& FLoreBranchMergeStartArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreBranchMergeStartArgs& FLoreBranchMergeStartArgs::SetInheritMetadata(
	TConstArrayView<FString> InInheritMetadata) &
{
	InheritMetadata = FLoreStringArray(InInheritMetadata);

	return *this;
}

FLoreBranchMergeStartArgs::operator lore_branch_merge_start_args_t() const&
{
	lore_branch_merge_start_args_t OutArgs = Args;

	OutArgs.branch = Branch;
	OutArgs.message = Message;
	OutArgs.link = Link;
	OutArgs.inherit_metadata = InheritMetadata;

	return OutArgs;
}

FLoreBranchMergeUnresolveArgs& FLoreBranchMergeUnresolveArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreBranchMergeUnresolveArgs::operator lore_branch_merge_unresolve_args_t() const&
{
	lore_branch_merge_unresolve_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreBranchMetadataClearArgs& FLoreBranchMetadataClearArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchMetadataClearArgs& FLoreBranchMetadataClearArgs::SetKeys(
	TConstArrayView<FString> InKeys) &
{
	Keys = FLoreStringArray(InKeys);

	return *this;
}

FLoreBranchMetadataClearArgs::operator lore_branch_metadata_clear_args_t() const&
{
	lore_branch_metadata_clear_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.keys = Keys;

	return OutArgs;
}

FLoreBranchMetadataGetArgs& FLoreBranchMetadataGetArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchMetadataGetArgs& FLoreBranchMetadataGetArgs::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreBranchMetadataGetArgs::operator lore_branch_metadata_get_args_t() const&
{
	lore_branch_metadata_get_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.key = Key;

	return OutArgs;
}

FLoreBranchMetadataSetArgs& FLoreBranchMetadataSetArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchMetadataSetArgs& FLoreBranchMetadataSetArgs::SetKeys(TConstArrayView<FString> InKeys) &
{
	Keys = FLoreStringArray(InKeys);

	return *this;
}

FLoreBranchMetadataSetArgs& FLoreBranchMetadataSetArgs::SetValues(
	TConstArrayView<FString> InValues) &
{
	Values = FLoreStringArray(InValues);

	return *this;
}

FLoreBranchMetadataSetArgs& FLoreBranchMetadataSetArgs::SetFormats(
	TConstArrayView<lore_metadata_type_t> InFormats) &
{
	Formats = FLoreMetadataTypeArray(InFormats);

	return *this;
}

FLoreBranchMetadataSetArgs::operator lore_branch_metadata_set_args_t() const&
{
	lore_branch_metadata_set_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.keys = Keys;
	OutArgs.values = Values;
	OutArgs.formats = Formats;

	return OutArgs;
}

FLoreBranchProtectArgs& FLoreBranchProtectArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchProtectArgs::operator lore_branch_protect_args_t() const&
{
	lore_branch_protect_args_t OutArgs{};

	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreBranchPushArgs& FLoreBranchPushArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchPushArgs::operator lore_branch_push_args_t() const&
{
	lore_branch_push_args_t OutArgs = Args;

	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreBranchResetArgs& FLoreBranchResetArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreBranchResetArgs& FLoreBranchResetArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchResetArgs::operator lore_branch_reset_args_t() const&
{
	lore_branch_reset_args_t OutArgs{};

	OutArgs.revision = Revision;
	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreBranchSwitchArgs& FLoreBranchSwitchArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchSwitchArgs& FLoreBranchSwitchArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreBranchSwitchArgs::operator lore_branch_switch_args_t() const&
{
	lore_branch_switch_args_t OutArgs = Args;

	OutArgs.branch = Branch;
	OutArgs.revision = Revision;

	return OutArgs;
}

FLoreBranchUnprotectArgs& FLoreBranchUnprotectArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreBranchUnprotectArgs::operator lore_branch_unprotect_args_t() const&
{
	lore_branch_unprotect_args_t OutArgs{};

	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreFileAuditArgs& FLoreFileAuditArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileAuditArgs& FLoreFileAuditArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileAuditArgs::operator lore_file_audit_args_t() const&
{
	lore_file_audit_args_t OutArgs = Args;

	OutArgs.path = Path;
	OutArgs.revision = Revision;

	return OutArgs;
}

FLoreFileDependencyAddArgs& FLoreFileDependencyAddArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileDependencyAddArgs& FLoreFileDependencyAddArgs::SetDependencies(
	TConstArrayView<FString> InDependencies) &
{
	Dependencies = FLoreStringArray(InDependencies);

	return *this;
}

FLoreFileDependencyAddArgs& FLoreFileDependencyAddArgs::SetTags(TConstArrayView<FString> InTags) &
{
	Tags = FLoreStringArray(InTags);

	return *this;
}

FLoreFileDependencyAddArgs& FLoreFileDependencyAddArgs::SetDepCounts(
	TConstArrayView<uint32> InDepCounts) &
{
	DepCounts = FLoreUint32Array(InDepCounts);

	return *this;
}

FLoreFileDependencyAddArgs& FLoreFileDependencyAddArgs::SetTagCounts(
	TConstArrayView<uint32> InTagCounts) &
{
	TagCounts = FLoreUint32Array(InTagCounts);

	return *this;
}

FLoreFileDependencyAddArgs::operator lore_file_dependency_add_args_t() const&
{
	lore_file_dependency_add_args_t OutArgs = Args;

	OutArgs.paths = Paths;
	OutArgs.dependencies = Dependencies;
	OutArgs.tags = Tags;
	OutArgs.dep_counts = DepCounts;
	OutArgs.tag_counts = TagCounts;

	return OutArgs;
}

FLoreFileDependencyListArgs& FLoreFileDependencyListArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileDependencyListArgs& FLoreFileDependencyListArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileDependencyListArgs& FLoreFileDependencyListArgs::SetTags(TConstArrayView<FString> InTags) &
{
	Tags = FLoreStringArray(InTags);

	return *this;
}

FLoreFileDependencyListArgs::operator lore_file_dependency_list_args_t() const&
{
	lore_file_dependency_list_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.paths = Paths;
	OutArgs.tags = Tags;

	return OutArgs;
}

FLoreFileDependencyRemoveArgs& FLoreFileDependencyRemoveArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileDependencyRemoveArgs& FLoreFileDependencyRemoveArgs::SetDependencies(
	TConstArrayView<FString> InDependencies) &
{
	Dependencies = FLoreStringArray(InDependencies);

	return *this;
}

FLoreFileDependencyRemoveArgs& FLoreFileDependencyRemoveArgs::SetTags(TConstArrayView<FString> InTags) &
{
	Tags = FLoreStringArray(InTags);

	return *this;
}

FLoreFileDependencyRemoveArgs& FLoreFileDependencyRemoveArgs::SetDepCounts(
	TConstArrayView<uint32> InDepCounts) &
{
	DepCounts = FLoreUint32Array(InDepCounts);

	return *this;
}

FLoreFileDependencyRemoveArgs& FLoreFileDependencyRemoveArgs::SetTagCounts(
	TConstArrayView<uint32> InTagCounts) &
{
	TagCounts = FLoreUint32Array(InTagCounts);

	return *this;
}

FLoreFileDependencyRemoveArgs::operator lore_file_dependency_remove_args_t() const&
{
	lore_file_dependency_remove_args_t OutArgs{};

	OutArgs.paths = Paths;
	OutArgs.dependencies = Dependencies;
	OutArgs.tags = Tags;
	OutArgs.dep_counts = DepCounts;
	OutArgs.tag_counts = TagCounts;

	return OutArgs;
}

FLoreFileDiffArgs& FLoreFileDiffArgs::SetSourceRevision(FStringView InSourceRevision) &
{
	SourceRevision = FLoreString(InSourceRevision);

	return *this;
}

FLoreFileDiffArgs& FLoreFileDiffArgs::SetTargetRevision(FStringView InTargetRevision) &
{
	TargetRevision = FLoreString(InTargetRevision);

	return *this;
}

FLoreFileDiffArgs& FLoreFileDiffArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileDiffArgs::operator lore_file_diff_args_t() const&
{
	lore_file_diff_args_t OutArgs = Args;

	OutArgs.source_revision = SourceRevision;
	OutArgs.target_revision = TargetRevision;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileDirtyArgs& FLoreFileDirtyArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileDirtyArgs::operator lore_file_dirty_args_t() const&
{
	lore_file_dirty_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileDirtyCopyArgs& FLoreFileDirtyCopyArgs::SetFromPath(FStringView InFromPath) &
{
	FromPath = FLoreString(InFromPath);

	return *this;
}

FLoreFileDirtyCopyArgs& FLoreFileDirtyCopyArgs::SetToPath(FStringView InToPath) &
{
	ToPath = FLoreString(InToPath);

	return *this;
}

FLoreFileDirtyCopyArgs::operator lore_file_dirty_copy_args_t() const&
{
	lore_file_dirty_copy_args_t OutArgs{};

	OutArgs.from_path = FromPath;
	OutArgs.to_path = ToPath;

	return OutArgs;
}

FLoreFileDirtyMoveArgs& FLoreFileDirtyMoveArgs::SetFromPath(FStringView InFromPath) &
{
	FromPath = FLoreString(InFromPath);

	return *this;
}

FLoreFileDirtyMoveArgs& FLoreFileDirtyMoveArgs::SetToPath(FStringView InToPath) &
{
	ToPath = FLoreString(InToPath);

	return *this;
}

FLoreFileDirtyMoveArgs::operator lore_file_dirty_move_args_t() const&
{
	lore_file_dirty_move_args_t OutArgs{};

	OutArgs.from_path = FromPath;
	OutArgs.to_path = ToPath;

	return OutArgs;
}

FLoreFileDumpArgs& FLoreFileDumpArgs::SetAddress(FStringView InAddress) &
{
	Address = FLoreString(InAddress);

	return *this;
}

FLoreFileDumpArgs& FLoreFileDumpArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileDumpArgs::operator lore_file_dump_args_t() const&
{
	lore_file_dump_args_t OutArgs{};

	OutArgs.address = Address;
	OutArgs.path = Path;

	return OutArgs;
}

FLoreFileHashArgs& FLoreFileHashArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileHashArgs::operator lore_file_hash_args_t() const&
{
	lore_file_hash_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileHistoryArgs& FLoreFileHistoryArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileHistoryArgs& FLoreFileHistoryArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileHistoryArgs& FLoreFileHistoryArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreFileHistoryArgs::operator lore_file_history_args_t() const&
{
	lore_file_history_args_t OutArgs = Args;

	OutArgs.path = Path;
	OutArgs.revision = Revision;
	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreFileInfoArgs& FLoreFileInfoArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileInfoArgs& FLoreFileInfoArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileInfoArgs::operator lore_file_info_args_t() const&
{
	lore_file_info_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileMetadataClearArgs& FLoreFileMetadataClearArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileMetadataClearArgs::operator lore_file_metadata_clear_args_t() const&
{
	lore_file_metadata_clear_args_t OutArgs{};

	OutArgs.path = Path;

	return OutArgs;
}

FLoreFileMetadataGetArgs& FLoreFileMetadataGetArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileMetadataGetArgs& FLoreFileMetadataGetArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileMetadataGetArgs& FLoreFileMetadataGetArgs::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreFileMetadataGetArgs::operator lore_file_metadata_get_args_t() const&
{
	lore_file_metadata_get_args_t OutArgs{};

	OutArgs.revision = Revision;
	OutArgs.path = Path;
	OutArgs.key = Key;

	return OutArgs;
}

FLoreFileMetadataListArgs& FLoreFileMetadataListArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileMetadataListArgs& FLoreFileMetadataListArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileMetadataListArgs::operator lore_file_metadata_list_args_t() const&
{
	lore_file_metadata_list_args_t OutArgs{};

	OutArgs.path = Path;
	OutArgs.revision = Revision;

	return OutArgs;
}

FLoreFileMetadataSetArgs& FLoreFileMetadataSetArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileMetadataSetArgs& FLoreFileMetadataSetArgs::SetKeys(TConstArrayView<FString> InKeys) &
{
	Keys = FLoreStringArray(InKeys);

	return *this;
}

FLoreFileMetadataSetArgs& FLoreFileMetadataSetArgs::SetValues(TConstArrayView<FString> InValues) &
{
	Values = FLoreStringArray(InValues);

	return *this;
}

FLoreFileMetadataSetArgs& FLoreFileMetadataSetArgs::SetFormats(
	TConstArrayView<lore_metadata_type_t> InFormats) &
{
	Formats = FLoreMetadataTypeArray(InFormats);

	return *this;
}

FLoreFileMetadataSetArgs& FLoreFileMetadataSetArgs::SetEntries(TConstArrayView<uint32> InEntries) &
{
	Entries = FLoreUint32Array(InEntries);

	return *this;
}

FLoreFileMetadataSetArgs::operator lore_file_metadata_set_args_t() const&
{
	lore_file_metadata_set_args_t OutArgs{};

	OutArgs.paths = Paths;
	OutArgs.keys = Keys;
	OutArgs.values = Values;
	OutArgs.formats = Formats;
	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreFileObliterateArgs& FLoreFileObliterateArgs::SetAddress(FStringView InAddress) &
{
	Address = FLoreString(InAddress);

	return *this;
}

FLoreFileObliterateArgs& FLoreFileObliterateArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileObliterateArgs::operator lore_file_obliterate_args_t() const&
{
	lore_file_obliterate_args_t OutArgs{};

	OutArgs.address = Address;
	OutArgs.path = Path;

	return OutArgs;
}

FLoreFileResetArgs& FLoreFileResetArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileResetArgs& FLoreFileResetArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileResetArgs::operator lore_file_reset_args_t() const&
{
	lore_file_reset_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileResetToLastMergedArgs& FLoreFileResetToLastMergedArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreFileResetToLastMergedArgs& FLoreFileResetToLastMergedArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileResetToLastMergedArgs::operator lore_file_reset_to_last_merged_args_t() const&
{
	lore_file_reset_to_last_merged_args_t OutArgs = Args;

	OutArgs.branch = Branch;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileStageArgs& FLoreFileStageArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileStageArgs::operator lore_file_stage_args_t() const&
{
	lore_file_stage_args_t OutArgs = Args;

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileStageMergeArgs& FLoreFileStageMergeArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileStageMergeArgs::operator lore_file_stage_merge_args_t() const&
{
	lore_file_stage_merge_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileStageMoveArgs& FLoreFileStageMoveArgs::SetFromPath(FStringView InFromPath) &
{
	FromPath = FLoreString(InFromPath);

	return *this;
}

FLoreFileStageMoveArgs& FLoreFileStageMoveArgs::SetToPath(FStringView InToPath) &
{
	ToPath = FLoreString(InToPath);

	return *this;
}

FLoreFileStageMoveArgs::operator lore_file_stage_move_args_t() const&
{
	lore_file_stage_move_args_t OutArgs{};

	OutArgs.from_path = FromPath;
	OutArgs.to_path = ToPath;

	return OutArgs;
}

FLoreFileUnstageArgs& FLoreFileUnstageArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreFileUnstageArgs::operator lore_file_unstage_args_t() const&
{
	lore_file_unstage_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreFileWriteArgs& FLoreFileWriteArgs::SetAddress(FStringView InAddress) &
{
	Address = FLoreString(InAddress);

	return *this;
}

FLoreFileWriteArgs& FLoreFileWriteArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreFileWriteArgs& FLoreFileWriteArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreFileWriteArgs& FLoreFileWriteArgs::SetOutput(FStringView InOutput) &
{
	Output = FLoreString(InOutput);

	return *this;
}

FLoreFileWriteArgs::operator lore_file_write_args_t() const&
{
	lore_file_write_args_t OutArgs{};

	OutArgs.address = Address;
	OutArgs.path = Path;
	OutArgs.revision = Revision;
	OutArgs.output = Output;

	return OutArgs;
}

FLoreGlobalArgs& FLoreGlobalArgs::SetRepositoryPath(FStringView InRepositoryPath) &
{
	RepositoryPath = FLoreString(InRepositoryPath);

	return *this;
}

FLoreGlobalArgs& FLoreGlobalArgs::SetWorkingDirectory(FStringView InWorkingDirectory) &
{
	WorkingDirectory = FLoreString(InWorkingDirectory);

	return *this;
}

FLoreGlobalArgs& FLoreGlobalArgs::SetCorrelationId(FStringView InCorrelationId) &
{
	CorrelationId = FLoreString(InCorrelationId);

	return *this;
}

FLoreGlobalArgs& FLoreGlobalArgs::SetIdentity(FStringView InIdentity) &
{
	Identity = FLoreString(InIdentity);

	return *this;
}

FLoreGlobalArgs& FLoreGlobalArgs::SetIdentityToken(FStringView InIdentityToken) &
{
	IdentityToken = FLoreString(InIdentityToken);

	return *this;
}

FLoreGlobalArgs& FLoreGlobalArgs::SetAccessToken(FStringView InAccessToken) &
{
	AccessToken = FLoreString(InAccessToken);

	return *this;
}

FLoreGlobalArgs::operator lore_global_args_t() const&
{
	lore_global_args_t OutArgs = Args;

	OutArgs.repository_path = RepositoryPath;
	OutArgs.working_directory = WorkingDirectory;
	OutArgs.correlation_id = CorrelationId;
	OutArgs.identity = Identity;
	OutArgs.identity_token = IdentityToken;
	OutArgs.access_token = AccessToken;

	return OutArgs;
}

FLoreLayerAddArgs& FLoreLayerAddArgs::SetTargetPath(FStringView InTargetPath) &
{
	TargetPath = FLoreString(InTargetPath);

	return *this;
}

FLoreLayerAddArgs& FLoreLayerAddArgs::SetSourceRepository(FStringView InSourceRepository) &
{
	SourceRepository = FLoreString(InSourceRepository);

	return *this;
}

FLoreLayerAddArgs& FLoreLayerAddArgs::SetSourcePath(FStringView InSourcePath) &
{
	SourcePath = FLoreString(InSourcePath);

	return *this;
}

FLoreLayerAddArgs& FLoreLayerAddArgs::SetMetadata(FStringView InMetadata) &
{
	Metadata = FLoreString(InMetadata);

	return *this;
}

FLoreLayerAddArgs::operator lore_layer_add_args_t() const&
{
	lore_layer_add_args_t OutArgs{};

	OutArgs.target_path = TargetPath;
	OutArgs.source_repository = SourceRepository;
	OutArgs.source_path = SourcePath;
	OutArgs.metadata = Metadata;

	return OutArgs;
}

FLoreLayerRemoveArgs& FLoreLayerRemoveArgs::SetTargetPath(FStringView InTargetPath) &
{
	TargetPath = FLoreString(InTargetPath);

	return *this;
}

FLoreLayerRemoveArgs& FLoreLayerRemoveArgs::SetSourceRepository(FStringView InSourceRepository) &
{
	SourceRepository = FLoreString(InSourceRepository);

	return *this;
}

FLoreLayerRemoveArgs::operator lore_layer_remove_args_t() const&
{
	lore_layer_remove_args_t OutArgs = Args;

	OutArgs.target_path = TargetPath;
	OutArgs.source_repository = SourceRepository;

	return OutArgs;
}

FLoreLinkAddArgs& FLoreLinkAddArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreLinkAddArgs& FLoreLinkAddArgs::SetLinkPath(FStringView InLinkPath) &
{
	LinkPath = FLoreString(InLinkPath);

	return *this;
}

FLoreLinkAddArgs& FLoreLinkAddArgs::SetSourcePath(FStringView InSourcePath) &
{
	SourcePath = FLoreString(InSourcePath);

	return *this;
}

FLoreLinkAddArgs& FLoreLinkAddArgs::SetPin(FStringView InPin) &
{
	Pin = FLoreString(InPin);

	return *this;
}

FLoreLinkAddArgs::operator lore_link_add_args_t() const&
{
	lore_link_add_args_t OutArgs = Args;

	OutArgs.link = Link;
	OutArgs.link_path = LinkPath;
	OutArgs.source_path = SourcePath;
	OutArgs.pin = Pin;

	return OutArgs;
}

FLoreLinkInfoArgs& FLoreLinkInfoArgs::SetLinkPath(FStringView InLinkPath) &
{
	LinkPath = FLoreString(InLinkPath);

	return *this;
}

FLoreLinkInfoArgs::operator lore_link_info_args_t() const&
{
	lore_link_info_args_t OutArgs{};

	OutArgs.link_path = LinkPath;

	return OutArgs;
}

FLoreLinkRemoveArgs& FLoreLinkRemoveArgs::SetLinkPath(FStringView InLinkPath) &
{
	LinkPath = FLoreString(InLinkPath);

	return *this;
}

FLoreLinkRemoveArgs::operator lore_link_remove_args_t() const&
{
	lore_link_remove_args_t OutArgs{};

	OutArgs.link_path = LinkPath;

	return OutArgs;
}

FLoreLinkUpdateArgs& FLoreLinkUpdateArgs::SetLinkPath(FStringView InLinkPath) &
{
	LinkPath = FLoreString(InLinkPath);

	return *this;
}

FLoreLinkUpdateArgs& FLoreLinkUpdateArgs::SetPin(FStringView InPin) &
{
	Pin = FLoreString(InPin);

	return *this;
}

FLoreLinkUpdateArgs::operator lore_link_update_args_t() const&
{
	lore_link_update_args_t OutArgs{};

	OutArgs.link_path = LinkPath;
	OutArgs.pin = Pin;

	return OutArgs;
}

FLoreLockFileAcquireArgs& FLoreLockFileAcquireArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreLockFileAcquireArgs& FLoreLockFileAcquireArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreLockFileAcquireArgs::operator lore_lock_file_acquire_args_t() const&
{
	lore_lock_file_acquire_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreLockFileQueryArgs& FLoreLockFileQueryArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreLockFileQueryArgs& FLoreLockFileQueryArgs::SetOwner(FStringView InOwner) &
{
	Owner = FLoreString(InOwner);

	return *this;
}

FLoreLockFileQueryArgs& FLoreLockFileQueryArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreLockFileQueryArgs::operator lore_lock_file_query_args_t() const&
{
	lore_lock_file_query_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.owner = Owner;
	OutArgs.path = Path;

	return OutArgs;
}

FLoreLockFileReleaseArgs& FLoreLockFileReleaseArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreLockFileReleaseArgs& FLoreLockFileReleaseArgs::SetOwner(FStringView InOwner) &
{
	Owner = FLoreString(InOwner);

	return *this;
}

FLoreLockFileReleaseArgs& FLoreLockFileReleaseArgs::SetOwnerId(FStringView InOwnerId) &
{
	OwnerId = FLoreString(InOwnerId);

	return *this;
}

FLoreLockFileReleaseArgs& FLoreLockFileReleaseArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreLockFileReleaseArgs::operator lore_lock_file_release_args_t() const&
{
	lore_lock_file_release_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.owner = Owner;
	OutArgs.owner_id = OwnerId;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreLockFileStatusArgs& FLoreLockFileStatusArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreLockFileStatusArgs& FLoreLockFileStatusArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreLockFileStatusArgs::operator lore_lock_file_status_args_t() const&
{
	lore_lock_file_status_args_t OutArgs{};

	OutArgs.branch = Branch;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetRepositoryUrl(FStringView InRepositoryUrl) &
{
	RepositoryUrl = FLoreString(InRepositoryUrl);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetView(FStringView InView) &
{
	View = FLoreString(InView);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetLayer(FStringView InLayer) &
{
	Layer = FLoreString(InLayer);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetLayerMetadata(FStringView InLayerMetadata) &
{
	LayerMetadata = FLoreString(InLayerMetadata);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetPrefetch(FStringView InPrefetch) &
{
	Prefetch = FLoreString(InPrefetch);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetSharedStorePath(FStringView InSharedStorePath) &
{
	SharedStorePath = FLoreString(InSharedStorePath);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetRootFiles(TConstArrayView<FString> InRootFiles) &
{
	RootFiles = FLoreStringArray(InRootFiles);

	return *this;
}

FLoreRepositoryCloneArgs& FLoreRepositoryCloneArgs::SetDependencyTags(
	TConstArrayView<FString> InDependencyTags) &
{
	DependencyTags = FLoreStringArray(InDependencyTags);

	return *this;
}

FLoreRepositoryCloneArgs::operator lore_repository_clone_args_t() const&
{
	lore_repository_clone_args_t OutArgs = Args;

	OutArgs.repository_url = RepositoryUrl;
	OutArgs.revision = Revision;
	OutArgs.view = View;
	OutArgs.layer = Layer;
	OutArgs.layer_metadata = LayerMetadata;
	OutArgs.prefetch = Prefetch;
	OutArgs.shared_store_path = SharedStorePath;
	OutArgs.root_files = RootFiles;
	OutArgs.dependency_tags = DependencyTags;

	return OutArgs;
}

FLoreRepositoryConfigGetArgs& FLoreRepositoryConfigGetArgs::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRepositoryConfigGetArgs::operator lore_repository_config_get_args_t() const&
{
	lore_repository_config_get_args_t OutArgs{};

	OutArgs.key = Key;

	return OutArgs;
}

FLoreRepositoryCreateArgs& FLoreRepositoryCreateArgs::SetRepositoryUrl(FStringView InRepositoryUrl) &
{
	RepositoryUrl = FLoreString(InRepositoryUrl);

	return *this;
}

FLoreRepositoryCreateArgs& FLoreRepositoryCreateArgs::SetDescription(FStringView InDescription) &
{
	Description = FLoreString(InDescription);

	return *this;
}

FLoreRepositoryCreateArgs& FLoreRepositoryCreateArgs::SetId(FStringView InId) &
{
	Id = FLoreString(InId);

	return *this;
}

FLoreRepositoryCreateArgs& FLoreRepositoryCreateArgs::SetSharedStorePath(FStringView InSharedStorePath) &
{
	SharedStorePath = FLoreString(InSharedStorePath);

	return *this;
}

FLoreRepositoryCreateArgs::operator lore_repository_create_args_t() const&
{
	lore_repository_create_args_t OutArgs = Args;

	OutArgs.repository_url = RepositoryUrl;
	OutArgs.description = Description;
	OutArgs.id = Id;
	OutArgs.shared_store_path = SharedStorePath;

	return OutArgs;
}

FLoreRepositoryDeleteArgs& FLoreRepositoryDeleteArgs::SetRepositoryUrl(FStringView InRepositoryUrl) &
{
	RepositoryUrl = FLoreString(InRepositoryUrl);

	return *this;
}

FLoreRepositoryDeleteArgs::operator lore_repository_delete_args_t() const&
{
	lore_repository_delete_args_t OutArgs{};

	OutArgs.repository_url = RepositoryUrl;

	return OutArgs;
}

FLoreRepositoryDumpArgs& FLoreRepositoryDumpArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRepositoryDumpArgs& FLoreRepositoryDumpArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreRepositoryDumpArgs::operator lore_repository_dump_args_t() const&
{
	lore_repository_dump_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.path = Path;

	return OutArgs;
}

FLoreRepositoryInfoArgs& FLoreRepositoryInfoArgs::SetRepositoryUrl(FStringView InRepositoryUrl) &
{
	RepositoryUrl = FLoreString(InRepositoryUrl);

	return *this;
}

FLoreRepositoryInfoArgs::operator lore_repository_info_args_t() const&
{
	lore_repository_info_args_t OutArgs{};

	OutArgs.repository_url = RepositoryUrl;

	return OutArgs;
}

FLoreRepositoryInstanceMoveArgs& FLoreRepositoryInstanceMoveArgs::SetTargetPath(FStringView InTargetPath) &
{
	TargetPath = FLoreString(InTargetPath);

	return *this;
}

FLoreRepositoryInstanceMoveArgs::operator lore_repository_instance_move_args_t() const&
{
	lore_repository_instance_move_args_t OutArgs{};

	OutArgs.target_path = TargetPath;

	return OutArgs;
}

FLoreRepositoryListArgs& FLoreRepositoryListArgs::SetUrl(FStringView InUrl) &
{
	Url = FLoreString(InUrl);

	return *this;
}

FLoreRepositoryListArgs::operator lore_repository_list_args_t() const&
{
	lore_repository_list_args_t OutArgs{};

	OutArgs.url = Url;

	return OutArgs;
}

FLoreRepositoryMetadataClearArgs& FLoreRepositoryMetadataClearArgs::SetKeys(
	TConstArrayView<FString> InKeys) &
{
	Keys = FLoreStringArray(InKeys);

	return *this;
}

FLoreRepositoryMetadataClearArgs::operator lore_repository_metadata_clear_args_t() const&
{
	lore_repository_metadata_clear_args_t OutArgs{};

	OutArgs.keys = Keys;

	return OutArgs;
}

FLoreRepositoryMetadataGetArgs& FLoreRepositoryMetadataGetArgs::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRepositoryMetadataGetArgs::operator lore_repository_metadata_get_args_t() const&
{
	lore_repository_metadata_get_args_t OutArgs{};

	OutArgs.key = Key;

	return OutArgs;
}

FLoreRepositoryMetadataSetArgs& FLoreRepositoryMetadataSetArgs::SetKeys(TConstArrayView<FString> InKeys) &
{
	Keys = FLoreStringArray(InKeys);

	return *this;
}

FLoreRepositoryMetadataSetArgs& FLoreRepositoryMetadataSetArgs::SetValues(
	TConstArrayView<FString> InValues) &
{
	Values = FLoreStringArray(InValues);

	return *this;
}

FLoreRepositoryMetadataSetArgs& FLoreRepositoryMetadataSetArgs::SetFormats(
	TConstArrayView<lore_metadata_type_t> InFormats) &
{
	Formats = FLoreMetadataTypeArray(InFormats);

	return *this;
}

FLoreRepositoryMetadataSetArgs::operator lore_repository_metadata_set_args_t() const&
{
	lore_repository_metadata_set_args_t OutArgs{};

	OutArgs.keys = Keys;
	OutArgs.values = Values;
	OutArgs.formats = Formats;

	return OutArgs;
}

FLoreRepositoryStatusArgs& FLoreRepositoryStatusArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRepositoryStatusArgs::operator lore_repository_status_args_t() const&
{
	lore_repository_status_args_t OutArgs = Args;

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRepositoryStoreImmutableQueryArgs& FLoreRepositoryStoreImmutableQueryArgs::SetAddress(
	FStringView InAddress) &
{
	Address = FLoreString(InAddress);

	return *this;
}

FLoreRepositoryStoreImmutableQueryArgs::operator lore_repository_store_immutable_query_args_t() const&
{
	lore_repository_store_immutable_query_args_t OutArgs = Args;

	OutArgs.address = Address;

	return OutArgs;
}

FLoreRepositoryVerifyStateArgs& FLoreRepositoryVerifyStateArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreRepositoryVerifyStateArgs::operator lore_repository_verify_state_args_t() const&
{
	lore_repository_verify_state_args_t OutArgs = Args;

	OutArgs.path = Path;

	return OutArgs;
}

FLoreRevisionBisectArgs& FLoreRevisionBisectArgs::SetStart(FStringView InStart) &
{
	Start = FLoreString(InStart);

	return *this;
}

FLoreRevisionBisectArgs& FLoreRevisionBisectArgs::SetEnd(FStringView InEnd) &
{
	End = FLoreString(InEnd);

	return *this;
}

FLoreRevisionBisectArgs::operator lore_revision_bisect_args_t() const&
{
	lore_revision_bisect_args_t OutArgs{};

	OutArgs.start = Start;
	OutArgs.end = End;

	return OutArgs;
}

FLoreRevisionCherryPickArgs& FLoreRevisionCherryPickArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionCherryPickArgs& FLoreRevisionCherryPickArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreRevisionCherryPickArgs& FLoreRevisionCherryPickArgs::SetInheritMetadata(
	TConstArrayView<FString> InInheritMetadata) &
{
	InheritMetadata = FLoreStringArray(InInheritMetadata);

	return *this;
}

FLoreRevisionCherryPickArgs::operator lore_revision_cherry_pick_args_t() const&
{
	lore_revision_cherry_pick_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.message = Message;
	OutArgs.inherit_metadata = InheritMetadata;

	return OutArgs;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetLink(FStringView InLink) &
{
	Link = FLoreString(InLink);

	return *this;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetLinkPaths(
	TConstArrayView<FString> InLinkPaths) &
{
	LinkPaths = FLoreStringArray(InLinkPaths);

	return *this;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetLinkMessages(
	TConstArrayView<FString> InLinkMessages) &
{
	LinkMessages = FLoreStringArray(InLinkMessages);

	return *this;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetLayer(FStringView InLayer) &
{
	Layer = FLoreString(InLayer);

	return *this;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetLayerPaths(
	TConstArrayView<FString> InLayerPaths) &
{
	LayerPaths = FLoreStringArray(InLayerPaths);

	return *this;
}

FLoreRevisionCommitArgs& FLoreRevisionCommitArgs::SetLayerMessages(
	TConstArrayView<FString> InLayerMessages) &
{
	LayerMessages = FLoreStringArray(InLayerMessages);

	return *this;
}

FLoreRevisionCommitArgs::operator lore_revision_commit_args_t() const&
{
	lore_revision_commit_args_t OutArgs{};

	OutArgs.message = Message;
	OutArgs.link = Link;
	OutArgs.link_paths = LinkPaths;
	OutArgs.link_messages = LinkMessages;
	OutArgs.layer = Layer;
	OutArgs.layer_paths = LayerPaths;
	OutArgs.layer_messages = LayerMessages;

	return OutArgs;
}

FLoreRevisionAmendArgs& FLoreRevisionAmendArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreRevisionAmendArgs::operator lore_revision_amend_args_t() const&
{
	lore_revision_amend_args_t OutArgs{};

	OutArgs.message = Message;

	return OutArgs;
}

FLoreRevisionInfoArgs& FLoreRevisionInfoArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionInfoArgs::operator lore_revision_info_args_t() const&
{
	lore_revision_info_args_t OutArgs = Args;

	OutArgs.revision = Revision;

	return OutArgs;
}

FLoreRevisionDiffArgs& FLoreRevisionDiffArgs::SetRevisionSource(FStringView InRevisionSource) &
{
	RevisionSource = FLoreString(InRevisionSource);

	return *this;
}

FLoreRevisionDiffArgs& FLoreRevisionDiffArgs::SetRevisionTarget(FStringView InRevisionTarget) &
{
	RevisionTarget = FLoreString(InRevisionTarget);

	return *this;
}

FLoreRevisionDiffArgs& FLoreRevisionDiffArgs::SetPaths(TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRevisionDiffArgs::operator lore_revision_diff_args_t() const&
{
	lore_revision_diff_args_t OutArgs{};

	OutArgs.revision_source = RevisionSource;
	OutArgs.revision_target = RevisionTarget;
	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRevisionFindArgs& FLoreRevisionFindArgs::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRevisionFindArgs& FLoreRevisionFindArgs::SetValue(FStringView InValue) &
{
	Value = FLoreString(InValue);

	return *this;
}

FLoreRevisionFindArgs::operator lore_revision_find_args_t() const&
{
	lore_revision_find_args_t OutArgs = Args;

	OutArgs.key = Key;
	OutArgs.value = Value;

	return OutArgs;
}

FLoreRevisionHistoryArgs& FLoreRevisionHistoryArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionHistoryArgs& FLoreRevisionHistoryArgs::SetBranch(FStringView InBranch) &
{
	Branch = FLoreString(InBranch);

	return *this;
}

FLoreRevisionHistoryArgs::operator lore_revision_history_args_t() const&
{
	lore_revision_history_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.branch = Branch;

	return OutArgs;
}

FLoreRevisionRestoreArgs& FLoreRevisionRestoreArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreRevisionRestoreArgs::operator lore_revision_restore_args_t() const&
{
	lore_revision_restore_args_t OutArgs{};

	OutArgs.message = Message;

	return OutArgs;
}

FLoreRevisionMetadataClearArgs::operator lore_revision_metadata_clear_args_t() const&
{
	return lore_revision_metadata_clear_args_t{};
}

FLoreRevisionMetadataGetArgs& FLoreRevisionMetadataGetArgs::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRevisionMetadataGetArgs& FLoreRevisionMetadataGetArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionMetadataGetArgs::operator lore_revision_metadata_get_args_t() const&
{
	lore_revision_metadata_get_args_t OutArgs{};

	OutArgs.key = Key;
	OutArgs.revision = Revision;

	return OutArgs;
}

FLoreRevisionMetadataListArgs& FLoreRevisionMetadataListArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionMetadataListArgs::operator lore_revision_metadata_list_args_t() const&
{
	lore_revision_metadata_list_args_t OutArgs{};

	OutArgs.revision = Revision;

	return OutArgs;
}

FLoreRevisionMetadataSetArgs& FLoreRevisionMetadataSetArgs::SetKeys(
	TConstArrayView<FString> InKeys) &
{
	Keys = FLoreStringArray(InKeys);

	return *this;
}

FLoreRevisionMetadataSetArgs& FLoreRevisionMetadataSetArgs::SetValues(
	TConstArrayView<FString> InValues) &
{
	Values = FLoreStringArray(InValues);

	return *this;
}

FLoreRevisionMetadataSetArgs& FLoreRevisionMetadataSetArgs::SetFormats(
	TConstArrayView<lore_metadata_type_t> InFormats) &
{
	Formats = FLoreMetadataTypeArray(InFormats);

	return *this;
}

FLoreRevisionMetadataSetArgs::operator lore_revision_metadata_set_args_t() const&
{
	lore_revision_metadata_set_args_t OutArgs{};

	OutArgs.keys = Keys;
	OutArgs.values = Values;
	OutArgs.formats = Formats;

	return OutArgs;
}

FLoreRevisionSyncArgs& FLoreRevisionSyncArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionSyncArgs& FLoreRevisionSyncArgs::SetRootFiles(TConstArrayView<FString> InRootFiles) &
{
	RootFiles = FLoreStringArray(InRootFiles);

	return *this;
}

FLoreRevisionSyncArgs& FLoreRevisionSyncArgs::SetDependencyTags(
	TConstArrayView<FString> InDependencyTags) &
{
	DependencyTags = FLoreStringArray(InDependencyTags);

	return *this;
}

FLoreRevisionSyncArgs& FLoreRevisionSyncArgs::SetView(FStringView InView) &
{
	View = FLoreString(InView);

	return *this;
}

FLoreRevisionSyncArgs::operator lore_revision_sync_args_t() const&
{
	lore_revision_sync_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.root_files = RootFiles;
	OutArgs.dependency_tags = DependencyTags;
	OutArgs.view = View;

	return OutArgs;
}

FLoreRevisionRevertArgs& FLoreRevisionRevertArgs::SetRevision(FStringView InRevision) &
{
	Revision = FLoreString(InRevision);

	return *this;
}

FLoreRevisionRevertArgs& FLoreRevisionRevertArgs::SetMessage(FStringView InMessage) &
{
	Message = FLoreString(InMessage);

	return *this;
}

FLoreRevisionRevertArgs::operator lore_revision_revert_args_t() const&
{
	lore_revision_revert_args_t OutArgs = Args;

	OutArgs.revision = Revision;
	OutArgs.message = Message;

	return OutArgs;
}

FLoreRevisionRevertAbortArgs::operator lore_revision_revert_abort_args_t() const&
{
	return lore_revision_revert_abort_args_t{};
}

FLoreRevisionRevertUnresolveArgs& FLoreRevisionRevertUnresolveArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRevisionRevertUnresolveArgs::operator lore_revision_revert_unresolve_args_t() const&
{
	lore_revision_revert_unresolve_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRevisionRevertRestartArgs& FLoreRevisionRevertRestartArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRevisionRevertRestartArgs::operator lore_revision_revert_restart_args_t() const&
{
	lore_revision_revert_restart_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRevisionRevertResolveArgs& FLoreRevisionRevertResolveArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRevisionRevertResolveArgs::operator lore_revision_revert_resolve_args_t() const&
{
	lore_revision_revert_resolve_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRevisionRevertResolveMineArgs& FLoreRevisionRevertResolveMineArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRevisionRevertResolveMineArgs::operator lore_revision_revert_resolve_mine_args_t() const&
{
	lore_revision_revert_resolve_mine_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRevisionRevertResolveTheirsArgs& FLoreRevisionRevertResolveTheirsArgs::SetPaths(
	TConstArrayView<FString> InPaths) &
{
	Paths = FLoreStringArray(InPaths);

	return *this;
}

FLoreRevisionRevertResolveTheirsArgs::operator lore_revision_revert_resolve_theirs_args_t() const&
{
	lore_revision_revert_resolve_theirs_args_t OutArgs{};

	OutArgs.paths = Paths;

	return OutArgs;
}

FLoreRevisionTreeLoadArgs::operator lore_revision_tree_load_args_t() const&
{
	return Args;
}

FLoreRevisionTreeCloseArgs::operator lore_revision_tree_close_args_t() const&
{
	return Args;
}

FLoreRevisionTreeResolvePathArgs& FLoreRevisionTreeResolvePathArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreRevisionTreeResolvePathArgs::operator lore_revision_tree_resolve_path_args_t() const&
{
	lore_revision_tree_resolve_path_args_t OutArgs = Args;

	OutArgs.path = Path;

	return OutArgs;
}

FLoreRevisionTreeListChildrenArgs::operator lore_revision_tree_list_children_args_t() const&
{
	return Args;
}

FLoreRevisionTreeNodeInfoArgs::operator lore_revision_tree_node_info_args_t() const&
{
	return Args;
}

FLoreRevisionTreeInfoArgs::operator lore_revision_tree_info_args_t() const&
{
	return Args;
}

FLoreRevisionTreeNodePathArgs::operator lore_revision_tree_node_path_args_t() const&
{
	return Args;
}

FLoreRevisionTreeAddArgs& FLoreRevisionTreeAddArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeAddEntry> InEntries) &
{
	Entries = FLoreRevisionTreeAddEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeAddArgs::operator lore_revision_tree_add_args_t() const&
{
	lore_revision_tree_add_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeDeleteArgs& FLoreRevisionTreeDeleteArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeDeleteEntry> InEntries) &
{
	Entries = FLoreRevisionTreeDeleteEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeDeleteArgs::operator lore_revision_tree_delete_args_t() const&
{
	lore_revision_tree_delete_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeModifyArgs& FLoreRevisionTreeModifyArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeModifyEntry> InEntries) &
{
	Entries = FLoreRevisionTreeModifyEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeModifyArgs::operator lore_revision_tree_modify_args_t() const&
{
	lore_revision_tree_modify_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeMoveArgs& FLoreRevisionTreeMoveArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeMoveEntry> InEntries) &
{
	Entries = FLoreRevisionTreeMoveEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeMoveArgs::operator lore_revision_tree_move_args_t() const&
{
	lore_revision_tree_move_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeMetadataSetArgs& FLoreRevisionTreeMetadataSetArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeMetadataSetEntry> InEntries) &
{
	Entries = FLoreRevisionTreeMetadataSetEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeMetadataSetArgs::operator lore_revision_tree_metadata_set_args_t() const&
{
	lore_revision_tree_metadata_set_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeMetadataGetArgs& FLoreRevisionTreeMetadataGetArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeMetadataGetEntry> InEntries) &
{
	Entries = FLoreRevisionTreeMetadataGetEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeMetadataGetArgs::operator lore_revision_tree_metadata_get_args_t() const&
{
	lore_revision_tree_metadata_get_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeMetadataClearArgs& FLoreRevisionTreeMetadataClearArgs::SetEntries(
	TConstArrayView<FLoreRevisionTreeMetadataClearEntry> InEntries) &
{
	Entries = FLoreRevisionTreeMetadataClearEntryArray(InEntries);

	return *this;
}

FLoreRevisionTreeMetadataClearArgs::operator lore_revision_tree_metadata_clear_args_t() const&
{
	lore_revision_tree_metadata_clear_args_t OutArgs = Args;

	OutArgs.entries = Entries;

	return OutArgs;
}

FLoreRevisionTreeCommitArgs::operator lore_revision_tree_commit_args_t() const&
{
	return Args;
}

FLoreServiceSetExecutableArgs& FLoreServiceSetExecutableArgs::SetExecutable(FStringView InExecutable) &
{
	Executable = FLoreString(InExecutable);

	return *this;
}

FLoreServiceSetExecutableArgs::operator lore_service_set_executable_args_t() const&
{
	lore_service_set_executable_args_t OutArgs{};

	OutArgs.executable = Executable;

	return OutArgs;
}

FLoreServiceSetUseAutomaticallyArgs::operator lore_service_set_use_automatically_args_t() const&
{
	return Args;
}

FLoreSharedStoreCreateArgs& FLoreSharedStoreCreateArgs::SetRemoteUrl(FStringView InRemoteUrl) &
{
	RemoteUrl = FLoreString(InRemoteUrl);

	return *this;
}

FLoreSharedStoreCreateArgs& FLoreSharedStoreCreateArgs::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreSharedStoreCreateArgs::operator lore_shared_store_create_args_t() const&
{
	lore_shared_store_create_args_t OutArgs = Args;

	OutArgs.remote_url = RemoteUrl;
	OutArgs.path = Path;

	return OutArgs;
}

FLoreSharedStoreListArgs::operator lore_shared_store_list_args_t() const&
{
	return Args;
}

FLoreSharedStoreSetUseAutomaticallyArgs::operator lore_shared_store_set_use_automatically_args_t() const&
{
	return Args;
}

FLoreStorageOpenArgs& FLoreStorageOpenArgs::SetRepositoryPath(FStringView InRepositoryPath) &
{
	RepositoryPath = FLoreString(InRepositoryPath);

	return *this;
}

FLoreStorageOpenArgs& FLoreStorageOpenArgs::SetRemoteUrl(FStringView InRemoteUrl) &
{
	RemoteUrl = FLoreString(InRemoteUrl);
	Args.has_remote_config = StaticCast<uint8>(!InRemoteUrl.IsEmpty());

	return *this;
}

FLoreStorageOpenArgs::operator lore_storage_open_args_t() const&
{
	lore_storage_open_args_t OutArgs = Args;

	OutArgs.repository_path = RepositoryPath;
	OutArgs.remote_config.remote_url = RemoteUrl;

	return OutArgs;
}

FLoreStoragePutArgs& FLoreStoragePutArgs::SetItems(TArray<FLoreStoragePutItem>&& InItems) &
{
	Items = FLoreStoragePutItemArray(MoveTemp(InItems));

	return *this;
}

FLoreStoragePutArgs::operator lore_storage_put_args_t() const&
{
	lore_storage_put_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageGetArgs& FLoreStorageGetArgs::SetItems(TConstArrayView<FLoreStorageGetItem> InItems) &
{
	Items = FLoreStorageGetItemArray(InItems);

	return *this;
}

FLoreStorageGetArgs::operator lore_storage_get_args_t() const&
{
	lore_storage_get_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageGetResolvedArgs& FLoreStorageGetResolvedArgs::SetItems(
	TConstArrayView<FLoreStorageGetResolvedItem> InItems) &
{
	Items = FLoreStorageGetResolvedItemArray(InItems);

	return *this;
}

FLoreStorageGetResolvedArgs::operator lore_storage_get_resolved_args_t() const&
{
	lore_storage_get_resolved_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStoragePutResolvedArgs& FLoreStoragePutResolvedArgs::SetItems(
	TArray<FLoreStoragePutResolvedItem>&& InItems) &
{
	Items = FLoreStoragePutResolvedItemArray(MoveTemp(InItems));

	return *this;
}

FLoreStoragePutResolvedArgs::operator lore_storage_put_resolved_args_t() const&
{
	lore_storage_put_resolved_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageCloseArgs::operator lore_storage_close_args_t() const&
{
	return Args;
}

FLoreStorageFlushArgs::operator lore_storage_flush_args_t() const&
{
	return Args;
}

FLoreStorageGetMetadataArgs& FLoreStorageGetMetadataArgs::SetItems(
	TConstArrayView<FLoreStorageGetMetadataItem> InItems) &
{
	Items = FLoreStorageGetMetadataItemArray(InItems);

	return *this;
}

FLoreStorageGetMetadataArgs::operator lore_storage_get_metadata_args_t() const&
{
	lore_storage_get_metadata_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageObliterateArgs& FLoreStorageObliterateArgs::SetItems(
	TConstArrayView<FLoreStorageObliterateItem> InItems) &
{
	Items = FLoreStorageObliterateItemArray(InItems);

	return *this;
}

FLoreStorageObliterateArgs::operator lore_storage_obliterate_args_t() const&
{
	lore_storage_obliterate_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageMutableLoadArgs& FLoreStorageMutableLoadArgs::SetItems(
	TConstArrayView<FLoreStorageMutableLoadItem> InItems) &
{
	Items = FLoreStorageMutableLoadItemArray(InItems);

	return *this;
}

FLoreStorageMutableLoadArgs::operator lore_storage_mutable_load_args_t() const&
{
	lore_storage_mutable_load_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageMutableStoreArgs& FLoreStorageMutableStoreArgs::SetItems(
	TConstArrayView<FLoreStorageMutableStoreItem> InItems) &
{
	Items = FLoreStorageMutableStoreItemArray(InItems);

	return *this;
}

FLoreStorageMutableStoreArgs::operator lore_storage_mutable_store_args_t() const&
{
	lore_storage_mutable_store_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageMutableCompareAndSwapArgs& FLoreStorageMutableCompareAndSwapArgs::SetItems(
	TConstArrayView<FLoreStorageMutableCompareAndSwapItem> InItems) &
{
	Items = FLoreStorageMutableCompareAndSwapItemArray(InItems);

	return *this;
}

FLoreStorageMutableCompareAndSwapArgs::operator lore_storage_mutable_compare_and_swap_args_t() const&
{
	lore_storage_mutable_compare_and_swap_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageMutableListArgs& FLoreStorageMutableListArgs::SetItems(
	TConstArrayView<FLoreStorageMutableListItem> InItems) &
{
	Items = FLoreStorageMutableListItemArray(InItems);

	return *this;
}

FLoreStorageMutableListArgs::operator lore_storage_mutable_list_args_t() const&
{
	lore_storage_mutable_list_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageCopyArgs& FLoreStorageCopyArgs::SetItems(
	TConstArrayView<FLoreStorageCopyItem> InItems) &
{
	Items = FLoreStorageCopyItemArray(InItems);

	return *this;
}

FLoreStorageCopyArgs::operator lore_storage_copy_args_t() const&
{
	lore_storage_copy_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStoragePutFileArgs& FLoreStoragePutFileArgs::SetItems(
	TConstArrayView<FLoreStoragePutFileItem> InItems) &
{
	Items = FLoreStoragePutFileItemArray(InItems);

	return *this;
}

FLoreStoragePutFileArgs::operator lore_storage_put_file_args_t() const&
{
	lore_storage_put_file_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageGetFileArgs& FLoreStorageGetFileArgs::SetItems(
	TConstArrayView<FLoreStorageGetFileItem> InItems) &
{
	Items = FLoreStorageGetFileItemArray(InItems);

	return *this;
}

FLoreStorageGetFileArgs::operator lore_storage_get_file_args_t() const&
{
	lore_storage_get_file_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStoragePutFileResolvedArgs& FLoreStoragePutFileResolvedArgs::SetItems(
	TConstArrayView<FLoreStoragePutFileResolvedItem> InItems) &
{
	Items = FLoreStoragePutFileResolvedItemArray(InItems);

	return *this;
}

FLoreStoragePutFileResolvedArgs::operator lore_storage_put_file_resolved_args_t() const&
{
	lore_storage_put_file_resolved_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageGetFileResolvedArgs& FLoreStorageGetFileResolvedArgs::SetItems(
	TConstArrayView<FLoreStorageGetFileResolvedItem> InItems) &
{
	Items = FLoreStorageGetFileResolvedItemArray(InItems);

	return *this;
}

FLoreStorageGetFileResolvedArgs::operator lore_storage_get_file_resolved_args_t() const&
{
	lore_storage_get_file_resolved_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}

FLoreStorageUploadArgs& FLoreStorageUploadArgs::SetItems(
	TConstArrayView<FLoreStorageUploadItem> InItems) &
{
	Items = FLoreStorageUploadItemArray(InItems);

	return *this;
}

FLoreStorageUploadArgs::operator lore_storage_upload_args_t() const&
{
	lore_storage_upload_args_t OutArgs = Args;

	OutArgs.items = Items;

	return OutArgs;
}
