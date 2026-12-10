// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"

#include "ImportSettings.generated.h"

/**
 * How importing an asset treats the provenance of the file it is imported from.
 *
 * Reflected, and so at global scope with the module's name on it, because UHT has no support for a reflected type inside
 * a namespace. Use the alias below, not this name - except in a UPROPERTY, which UHT resolves before the alias exists.
 *
 * Exported because a USTRUCT without an API macro gets NO_API on StaticStruct, which reflection from another module needs.
 */
USTRUCT()
struct ASSETPROVENANCEEDITORWORKFLOWS_API FAssetProvenanceEditorWorkflows_ImportSettings
{
	GENERATED_BODY()

	/**
	 * Attaches the provenance of an imported file to the asset imported from it: the provenance embedded in the file, or
	 * if it embeds none, what its sidecar holds (the file's name with the standard's sidecar extension, as exporting
	 * writes it). A sidecar that does not bind the file attaches nothing.
	 *
	 * Reimporting, or importing over an existing asset, removes the asset's provenance whether or not this is set,
	 * because the provenance no longer describes the asset's content. With this set, the new file's provenance replaces it.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Import")
	bool bImportProvenance = true;
};

namespace UE::AssetProvenanceEditorWorkflows
{
using FImportSettings = FAssetProvenanceEditorWorkflows_ImportSettings;
}
