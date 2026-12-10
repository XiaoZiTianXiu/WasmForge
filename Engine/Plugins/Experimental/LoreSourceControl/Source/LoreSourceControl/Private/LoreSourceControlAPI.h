// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LoreSourceControlState.h"

// Forward declaration(s).
class ILoreSourceControlProgressReceiver;

namespace LoreSourceControlHelpers
{

bool IsFileMergeable(const FString& InFile);

bool IsEmptyOrZeros(const FString& InString);

// Is the given remote compatible with EOS authentication (i.e. on the backend server)?
bool IsCompatibleEosRemote(
	const FString& InRemote
);

// Is the given version compatible with the running editor?
bool IsCompatibleVersion(
	const FString& InCompatibilityVersion
);

// Is the given revision compatible with the running editor?
bool IsCompatibleRevision(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

void CacheLockState(const FString& InRepositoryRoot, const TArray<FLoreSourceControlLock>& InLocks, TArray<FLoreSourceControlState>& InOutStates);

bool CacheMinimalState(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

/** Get the repository remote endpoint (host/port) */
FString GetRepositoryRemote(
	const FString& InRepositoryRoot,
	const FString& InDefault = FString()
);

/** Get the repository url (host/port/path) */
FString GetRepositoryUrl(
	const FString& InRepositoryRemote,
	const FString& InRepositoryId
);

}

extern const FString ID_BranchCategory_Personal;

extern const FString ID_Metadata_CompatibilityVersion;
extern const FString ID_Metadata_MirroredRevision;

namespace LoreSourceControlAPI
{

bool RunAuthLoginInteractive(
	const FString& InRepositoryRoot,
	const FString& InRepositoryUrl,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunAuthLoginToken(
	const FString& InRepositoryRoot,
	const FString& InRepositoryUrl,
	const FString& InToken,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunAuthUserInfo(
	const FString& InRepositoryRoot,
	const TArray<FString>& InUserIds,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TMap<FString, FString>& OutUserInfos
);

bool RunBranchCreate(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InBranchType,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchArchive(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchInfo(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	FLoreSourceControlBranchPtr& OutDescription
);

bool RunBranchDiff(
	const FString& InRepositoryRoot,
	const FString& InSource,
	const FString& InTarget,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<FString>& OutActions
);

bool RunBranchHead(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	FString& OutRevision
);

bool RunBranchReset(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const FString& InBranch,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchStatus(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlState>& OutStates
);

bool RunBranchFileStatus(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlState>& OutStates
);

bool RunBranchStatusLite(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchStatusLite(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchMergeUnresolve(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchMergeAbort(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchMergeInto(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles,
	FString& OutCreatedRevisionId
);

bool RunBranchMergeResolve(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchMergeResolveMine(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchMergeResolveTheirs(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchMergeStartPreview(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<uint64>& OutSizes
);

bool RunBranchMergeStartPreview(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<uint64>& OutSizes,
	FString& OutMergedRevisionId
);

bool RunBranchMergeStart(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchMergeStart(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles,
	FString& OutMergedRevisionId,
	FString& OutStagedRevisionId,
	FString& OutCreatedRevisionId
);

bool RunBranchList(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchList(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlBranchRef>& OutBranches
);

bool RunBranchList(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlBranchRef>& OutBranches
);

bool RunBranchPush(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchPush(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunBranchSwitch(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunBranchSwitchPreview(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunFileDescribe(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const FString& InFile,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunFileHeadStatus(
	const FString& InRepositoryRoot,
	TSet<FString>& OutNotCurrent
);

bool RunFileHistory(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const FString& InFile,
	uint32 InLength,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<TSharedRef<FLoreSourceControlRevision, ESPMode::ThreadSafe>>& OutRevisions
);

bool RunFileMetadataGet(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const FString& InFile,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	FString& OutAssetName,
	FString& OutAssetClass,
	FString& OutMetaJsonAddress,
	FString& OutThumbnailAddress
);

bool RunFileMetadataSet(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InAssetNames,
	const TArray<FString>& InAssetClasses,
	const TArray<FString>& InMetaJsonPaths,
	const TArray<FString>& InThumbnailPaths,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunFileReset(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunFileResetToLastMerged(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunFileStage(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunFileUnstage(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunFileWriteByPath(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const FString& InFile,
	const FString& InOutputFile,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunFileWriteByAddress(
	const FString& InRepositoryRoot,
	const FString& InAddress,
	const FString& InOutputFile,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunLockFileAcquire(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunLockFileQuery(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InOwner,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlLock>& OutLocks
);

bool RunLockFileStatus(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutLockedByYou,
	TSet<FString>& OutLockedByOther
);

bool RunLockFileStatus(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	TSet<FString>& OutLockedByYou,
	TSet<FString>& OutLockedByOther
);

bool RunLockFileStatus(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TMap<FString, FString>& OutLockedBy
);

bool RunLockFileRelease(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunLockFileReleaseOwn(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunLockFileReleaseAll(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InOwnerId,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRepositoryClone(
	const FString& InRepositoryRoot,
	const FString& InRepositoryUrl,
	const FString& InRevision,
	const FString& InView,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRepositoryClonePreview(
	const FString& InRepositoryRoot,
	const FString& InRepositoryUrl,
	const FString& InRevision,
	const FString& InView,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<uint64>& OutSizes
);

bool RunRepositoryCreate(
	const FString& InRepositoryRoot,
	const FString& InRepositoryUrl,
	const FString& InRepositoryId,
	const FString& InRepositoryDescription,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRepositoryFlush(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRepositoryMinimalState(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRepositoryInfo(
	const FString& InRepositoryRoot,
	const FString& InRepositoryUrl,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRepositoryStatus(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlState>& OutStates
);

bool RunRepositoryFileStatus(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlState>& OutStates
);

bool RunRepositoryStatusLite(
	const FString& InRepositoryRoot,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRepositoryStatusLite(
	const FString& InRepositoryRoot,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRepositoryStatusLite(
	const FString& InRepositoryRoot,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles,
	TSet<FString>& OutDirectories
);

bool RunRepositoryStatusRemote(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	bool& bOutRemoteAvailable,
	bool& bOutRemoteAuthorized
);

bool RunRepositoryStatusStaged(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRepositoryStatusStaged(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRepositoryStatusStaged(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles,
	TSet<FString>& OutDirectories
);

bool RunRevisionCommit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRevisionCommit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles,
	FString& OutCreatedRevisionId
);

bool RunRevisionInfo(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	FLoreSourceControlSnapshotPtr& OutRevision
);

bool RunRevisionInfo(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRevisionInfoDelta(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlAssetRef>& OutAssets
);

bool RunRevisionDiff(
	const FString& InRepositoryRoot,
	const FString& InSourceRevision,
	const FString& InTargetRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<FString>& OutActions
);

bool RunRevisionDiff(
	const FString& InRepositoryRoot,
	const FString& InSourceRevision,
	const FString& InTargetRevision,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<FString>& OutFilesFrom,
	TArray<FString>& OutActions
);

bool RunRevisionHistory(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const uint32 InLength,
	const uint64 InDate,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRevisionHistory(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const uint32 InLength,
	const uint64 InDate,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FLoreSourceControlSnapshotRef>& OutRevisions
);

bool RunRevisionMetadataGet(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutKeys,
	TArray<FString>& OutValues
);

bool RunRevisionMetadataGet(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const FString& InKey,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	FString& OutValue
);

bool RunRevisionMetadataSet(
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InKeys,
	const TArray<FString>& InValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

bool RunRevisionRestore(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRevisionRestorePreview(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRevisionSynchronize(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles
);

bool RunRevisionSynchronize(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutFiles,
	FString& OutSyncedRevisionId
);

bool RunRevisionSynchronizePreview(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<uint64>& OutSizes
);

bool RunRevisionSynchronizePreview(
	const FString& InRepositoryRoot,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TArray<FString>& OutFiles,
	TArray<uint64>& OutSizes,
	FString& OutSyncedRevisionId
);

DECLARE_DELEGATE_ThreeParams(FOnEvent, const FString& /*InCorrelationId*/, const FString& /*EventType*/, const FString& /*EventData*/);

bool RunInvoke(
	const FString& InRepositoryRoot,
	const FString& InCorrelationId,
	const FString& InMethod,
	const FString& InArgs,
	const FOnEvent& InHandler,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

void RunSubscribeAsync(
	const FString& InRepositoryRoot
);

bool RunUnsubscribe(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

}

namespace LoreSourceControlProgress
{

// Progress helper to forward to a legacy progress receiver.
struct FScopedProgressFeedback
{
	FScopedProgressFeedback(TSharedPtr<ILoreSourceControlProgressReceiver> InProgressReceiver);
	~FScopedProgressFeedback();

	bool bValid = false;
};

// Progress helper to track progress on an operation.
struct FScopedProgress
{
	FScopedProgress(int64 InTotal);
	~FScopedProgress();

	void EnterDelta(int64 InDelta);
	void EnterProgress(int64 InProgress);

	FGuid ProgressId;
	int64 CurTicks = 0;
	int64 MaxTicks = 0;
};

}