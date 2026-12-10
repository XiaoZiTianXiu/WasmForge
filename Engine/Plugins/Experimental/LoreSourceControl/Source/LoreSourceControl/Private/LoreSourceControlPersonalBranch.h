// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace LoreSourceControlPersonalBranch
{

/** Checks if the personal branch is active */
bool IsActive(const FString& InRepositoryRoot);

/** Checks if commits on the personal branch are allowed */
bool IsCommitAllowed(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors);

/** Verifies the personal branch if the user is on one */
bool Verify(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

/** Creates the personal branch if the user is not on one */
/** Relies on cached branch state, so callers must call CacheMinimalState first */
bool Ensure(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors
);

/** Creates the personal branch if not already on a personal branch */
/** Commits any pending changes with given commit message */
/** After returning, the user WILL be on a personal branch */
bool AutoCommit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles
);

/** Creates the personal branch if not already on a personal branch and there are local changes to commit */
/** Commits any pending changes with given commit message */
/** After returning, the user MIGHT be on a personal branch */
bool OptionalCommit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles
);

/** Switches to the given personal branch at the given revision */
/** Fails if the personal branch is owned by another user, use Mirror instead */
bool Switch(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles
);

/** Mirrors the given personal branch of another user at the given revision onto a personal branch of our own */
/** Reuses a personal branch mirrored earlier from the same revision, otherwise creates a new one from the same branch point */
bool Mirror(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles
);

/** Deletes the personal branch and switches to its parent branch */
bool RevertAll(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles
);

}
