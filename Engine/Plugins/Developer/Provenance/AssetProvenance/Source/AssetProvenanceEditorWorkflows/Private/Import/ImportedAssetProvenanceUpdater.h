// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "Settings/ImportSettings.h"
#include "Templates/UnrealTemplate.h"

class UObject;

namespace UE::AssetProvenance
{
class IAssetProvenanceModule;
class IUnrealAssetProvenanceManager;
}

namespace UE::AssetProvenanceEditorWorkflows
{
/** Brings an imported asset's provenance in line with the file it was imported from, as FImportSettings asks. */
class FImportedAssetProvenanceUpdater : public FNoncopyable
{
public:

	/** @param InSettings Read on every import, so a change made in Project Settings applies to the next one. Must outlive this. */
	FImportedAssetProvenanceUpdater(
		AssetProvenance::IAssetProvenanceModule& InProvenanceModule UE_LIFETIMEBOUND,
		AssetProvenance::IUnrealAssetProvenanceManager& InProvenanceManager UE_LIFETIMEBOUND,
		const FImportSettings& InSettings
		);

	/**
	 * Removes InAsset's provenance, then attaches InSourceFile's if the settings ask for it. The package is only marked
	 * dirty, never saved.
	 *
	 * @param InAsset The asset an import just created or updated.
	 * @param InSourceFile The file InAsset was imported from. Unset removes InAsset's provenance without replacing it.
	 */
	void UpdateImportedAsset(UObject& InAsset, const TOptional<FString>& InSourceFile);

private:

	AssetProvenance::IAssetProvenanceModule& ProvenanceModule;
	AssetProvenance::IUnrealAssetProvenanceManager& ProvenanceManager;
	const FImportSettings& Settings;
};
}
