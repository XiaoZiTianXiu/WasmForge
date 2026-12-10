// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "Containers/Array.h"
#include "Containers/ContainersFwd.h"
#include "Containers/UnrealString.h"

struct FFileSandboxCore_ManifestData;

namespace UE::FileSandboxCore
{
struct FRevertItems
{
	/** FAssetData of the files added. */
	TArray<FAssetData> AddedFiles;
	/** Absolute files paths to deleted or edited files. */
	TArray<FString> DeletedOrEdited;
};

/** 
 * Splits up InFilesToRevert into files that were added during sandbox and files that were edited or deleted.
 * @param InFilesToRevert Absolute file paths to .uassets
 * @param InManifest Used to determine whether the file path is added, edited, or removed.
 */
FRevertItems ComputeRevertedItems(TConstArrayView<FString> InFilesToRevert, const FFileSandboxCore_ManifestData& InManifest);

/** Deletes the assets. */
bool DeleteAssets(TConstArrayView<FAssetData> InAssetsToDelete, const bool bShowConfirmation);
}

