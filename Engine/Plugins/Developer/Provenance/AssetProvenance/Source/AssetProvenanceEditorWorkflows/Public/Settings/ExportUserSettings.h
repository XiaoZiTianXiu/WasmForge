// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Settings/ESidecarConflictHandling.h"
#include "UObject/ObjectMacros.h"

#include "ExportUserSettings.generated.h"

/** The user's own preferences for exporting provenance. */
USTRUCT()
struct ASSETPROVENANCEEDITORWORKFLOWS_API FAssetProvenanceEditorWorkflows_ExportUserSettings
{
	GENERATED_BODY()

	/**
	 * What to do when the sidecar file an export writes already exists.
	 *
	 * The command line overrides this: -ExportedProvenanceOverwritesSidecars (or =true) overwrites, and
	 * -ExportedProvenanceOverwritesSidecars=false skips. Unattended exports never ask, so they skip unless told otherwise.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Export")
	EAssetProvenanceEditorWorkflows_SidecarConflictHandling SidecarConflict = EAssetProvenanceEditorWorkflows_SidecarConflictHandling::Ask;
};

namespace UE::AssetProvenanceEditorWorkflows
{
using FExportUserSettings = FAssetProvenanceEditorWorkflows_ExportUserSettings;
}
