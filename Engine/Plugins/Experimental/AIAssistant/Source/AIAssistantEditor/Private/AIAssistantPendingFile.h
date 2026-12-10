// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

#include "AIAssistantStagingBackend.h"

struct FAssetData;

namespace UE::AIAssistant
{

/** User-facing name for one asset. */
FString GetAssetDisplayName(const FAssetData& AssetData);

/**
 * Name one row of the pending file list after the one asset in its package
 * that the user thinks of as "the asset".
 *
 * A package usually holds exactly one, but not always.  Selection is, in order:
 *
 * - the package's main asset (the one whose name matches the package): the
 *   UBlueprint of the pair above, the UWorld of a level;
 * - failing that, the first remaining asset. A One-File-Per-Actor package has
 *   no main asset, because it is named for a hash of the actor GUID rather
 *   than for the actor it holds - and that actor is exactly what to name it;
 * - failing that, the package's short name, for a package the asset registry
 *   holds nothing for (created this session, or not yet scanned).
 *
 * Redirectors are never selected: one is an artifact of a rename, not the
 * asset the user changed.
 *
 * @param LongPackageName Package being named.
 * @param Assets Assets the registry holds for it; may be empty.
 * @return Display name; never empty.
 */
FString GetPackageDisplayName(
	const FString& LongPackageName, TConstArrayView<FAssetData> Assets);

/**
 * Build the pending-file row for a package a tool call touched.
 *
 * @param LongPackageName Package the tool call modified or created.
 * @param KnownStatus Status the caller already knows to be true. Pass this
 *        whenever it is known: the fallback infers the status from whether the
 *        package is on disk, and by the time a row is built the tool call's
 *        packages have already been saved, so a package the agent created
 *        looks exactly like one it edited.
 * @return The row to show the user, or unset when the package must never be
 *         shown (see the filtering rules in the implementation).
 */
TOptional<FPendingFileMetadata> MakePendingFileForPackage(
	const FString& LongPackageName,
	TOptional<EPendingFileStatus> KnownStatus = TOptional<EPendingFileStatus>());

/**
 * Build the pending-file row for a file a tool call wrote.
 *
 * @param FullPath Absolute path to the file the tool call wrote.
 * @param Status How the file changed; passed through to the row unaltered.
 * @return The row to show the user, or unset when the file must never be shown.
 */
TOptional<FPendingFileMetadata> MakePendingFileForFile(
	const FString& FullPath, EPendingFileStatus Status);

} // namespace UE::AIAssistant
