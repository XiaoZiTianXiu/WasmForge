// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LoreSourceControlSchema.h"
#include "UObject/ObjectMacros.h"

namespace LoreSourceControlCached
{

/**
 * Resets cached values.
 */
void Reset();

/**
 * Sets the *** cached *** local rewound state for the given repository root.
 */
void SetLocalRewound(const FString& InRepositoryRoot, bool bRewound);

/**
 * Gets the *** cached *** current user id.
 */
FString GetUserId();

/**
 * Gets the *** cached *** current user name.
 */
FString GetUserName();

/**
 * Gets the *** cached *** local rewound state for the given repository root.
 */
bool GetLocalRewound(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** remote available state for the given repository root.
 */
bool GetRemoteAvailable(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** remote authorized state for the given repository root.
 */
bool GetRemoteAuthorized(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** local number of changes for the given repository root.
 */
uint32 GetLocalFileChanges(const FString& InRepositoryRoot);
uint32 GetLocalFileChanges(const FString& InRepositoryRoot, TSet<FString>& OutFiles);

/**
 * Gets the *** cached *** local directory changes for the given repository root.
 */
uint32 GetLocalDirectoryChanges(const FString& InRepositoryRoot);
uint32 GetLocalDirectoryChanges(const FString& InRepositoryRoot, TArray<FString>& OutDirectories);

/**
 * Gets the *** cached *** local repository id for the given repository root.
 */
FString GetLocalRepositoryId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** staged revision id for the given repository root.
 * Or empty if there is no staged state.
 * This is the revision that's currently being prepared for commit.
 */
FString GetStagedRevisionId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** staged merge revision id for the given repository root.
 * Or empty if there is no staged merge state.
 * This is the revision that's merged into the branch and is currently staged to be resolved.
 */
FString GetMergedRevisionId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** current revision id for the given repository root.
 */
FString GetCurrentRevisionId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** local branch id / name for the given repository root.
 * This is the non-personal branch that we're on.
 */
FString GetLocalBranchId(const FString& InRepositoryRoot);
FString GetLocalBranchName(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** local revision id for the given repository root.
 * This is the revision that's taking into account past merges and ongoing merges.
 * This returns a revision id that exists on the parent timeline if on a personal branch.
 */
FString GetLocalRevisionId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** latest revision id for the given repository root.
 * This returns a revision id that exists on the parent timeline if on a personal branch.
 */
FString GetLatestRevisionId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** branch list for the given repository root.
 * Includes personal branches.
 */
TArray<FLoreSourceControlBranchRef> GetBranches(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** revisions for the given repository root.
 */
TArray<FLoreSourceControlSnapshotRef> GetRevisions(const FString& InRepositoryRoot, const FString& InHead);

/**
 * Gets the *** cached *** branch id for the given repository root.
 */
FString GetBranchId(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch name for the given repository root.
 */
FString GetBranchName(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** default branch id for the given repository root.
 */
FString GetBranchDefaultId(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** default branch name for the given repository root.
 */
FString GetBranchDefaultName(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** branch id / name of the given revision for the given repository root.
 */
FString GetBranchIdFromRevision(const FString& InRepositoryRoot, const FString& InRevision, bool bUpdateCache = false);
FString GetBranchNameFromRevision(const FString& InRepositoryRoot, const FString& InRevision, bool bUpdateCache = false);

/**
 * Gets the *** cached *** branch category for the given repository root.
 */
FString GetBranchCategory(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch creator for the given repository root.
 */
FString GetBranchCreator(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch head local for the given repository root.
 */
FString GetBranchHeadIdLocal(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch head remote for the given repository root.
 */
FString GetBranchHeadIdRemote(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch parent id for the given repository root.
 */
FString GetBranchParentId(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch point for the given repository root.
 */
FString GetBranchPoint(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** branch sync point for the given repository root.
 * This is the revision that's the last one to be merged in from the parent branch into the current branch.
 */
FString GetBranchSyncPoint(const FString& InRepositoryRoot);

/**
 * Gets the *** cached *** remote branch archive status for the given repository root.
 */
bool GetBranchArchivedRemote(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** local branch archive status for the given repository root.
 */
bool GetBranchArchivedLocal(const FString& InRepositoryRoot, const FString& InBranch = FString());

/**
 * Gets the *** cached *** revision compatibility version for the given revision id.
 */
FString GetRevisionCompatibilityVersion(const FString& InRepositoryRoot, const FString& InRevisionId);

/**
 * Gets the *** cached *** revision number for the given revision id.
 */
uint64 GetRevisionNumber(const FString& InRevisionId);

}

namespace LoreSourceControlTexts
{

static const FText GetAutoRestoreMessage(uint64 InRevisionNumber)
{
	FText NAME_Restore(FText::Format(NSLOCTEXT("LoreSourceControl", "LoreAutoRestore", "[Restore as Latest] Revision {0}"), InRevisionNumber));
	return NAME_Restore;
}

static const FText& GetAutoSaveMessage()
{
	static FText NAME_Save(NSLOCTEXT("LoreSourceControl", "LoreAutoSave", "[Automatic Backup] {Count} {Count}|plural(one=change,other=changes)"));
	return NAME_Save;
}

static const FText GetAutoSaveMirrorMessage(const FString& InRevision)
{
	FText NAME_Save(FText::Format(NSLOCTEXT("LoreSourceControl", "LoreAutoSaveMirror", "[Mirror From] Revision '{0}'"), FText::FromString(InRevision)));
	return NAME_Save;
}

static const FText GetAutoSaveMergeMessage(const FString& InBranch)
{
	FText NAME_Merge(FText::Format(NSLOCTEXT("LoreSourceControl", "LoreAutoSaveMerge", "[Merge From] Branch '{0}'"), FText::FromString(InBranch)));
	return NAME_Merge;
}

static const FText GetAutoSaveMergeResolvedMessage(const FString& InBranch)
{
	FText NAME_MergeResolved(FText::Format(NSLOCTEXT("LoreSourceControl", "LoreAutoSaveMergeResolved", "[Merge From] Branch '{0}' (resolved)"), FText::FromString(InBranch)));
	return NAME_MergeResolved;
}

static const FText& GetAutoSaveRevertMessage()
{
	static FText NAME_Revert(NSLOCTEXT("LoreSourceControl", "LoreAutoSaveRevert", "[Revert] {Count} {Count}|plural(one=change,other=changes)"));
	return NAME_Revert;
}

}