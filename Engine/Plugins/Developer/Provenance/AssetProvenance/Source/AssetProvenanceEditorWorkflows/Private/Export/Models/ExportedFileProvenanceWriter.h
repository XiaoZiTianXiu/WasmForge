// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Export/Data/EExportTarget.h"
#include "Misc/Optional.h"
#include "Settings/EExportMode.h"

namespace UE::AssetProvenance
{
class IProvenanceStandard;
class IUnrealAssetProvenance;
}

/** Writes an asset's provenance into, or next to, a file the asset was exported to. Logs the reason for every failure. */
namespace UE::AssetProvenanceEditorWorkflows::ExportedFileProvenanceWriter
{
/** @return Where InFile's provenance goes under InMode, or unset when it gets none. */
TOptional<EExportTarget> GetTarget(EExportMode InMode, AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile);

/** @return The sidecar file for InFile: the same directory and base name, with the standard's sidecar extension. */
FString GetSidecarPath(const AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile);

/**
 * Signs InProvenance into InFile, replacing the file and any provenance already embedded in it.
 *
 * @return Whether InFile now carries InProvenance. On failure InFile is left as the exporter wrote it.
 */
bool Embed(AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile);

/**
 * Signs InProvenance against InFile and writes it to InSidecarPath, overwriting a file that is already there.
 *
 * @return Whether the sidecar was written. On failure no sidecar is left behind.
 */
bool WriteSidecar(AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile, const FString& InSidecarPath);
}
