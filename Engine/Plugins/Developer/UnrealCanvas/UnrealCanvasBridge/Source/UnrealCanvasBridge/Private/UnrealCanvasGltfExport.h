// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UObject;

namespace UE::UnrealCanvasBridge
{
	/**
	 * Runs Work on the game thread outside FTSTicker::Tick. Anything that runs
	 * the glTF exporter needs this: its material bake pumps the core ticker
	 * (FMaterialBakingProcessor::CreateMaterialProxies), and FTSTicker::Tick is
	 * not re-entrant, so exporting from inside a ticker callback crashes. The
	 * first hop gets onto the game thread from any thread, the second runs Work
	 * from the editor timer manager, which ticks at a different point in the
	 * frame. OnNoEditor runs instead when there is no GEditor.
	 */
	void RunOnEditorTimer(TFunction<void()> Work, TFunction<void()> OnNoEditor);

	/**
	 * Exports a static or skeletal mesh to a .glb with skin weights. A Nanite
	 * static mesh exports its full geometry instead of its fallback mesh: its
	 * hi-res source model when the import kept one, else its LOD0 source
	 * model. Call from RunOnEditorTimer. Vertex colors export only with
	 * bExportVertexColors: an asset's often hold masks rather than color.
	 */
	bool ExportMeshToGlb(UObject* Mesh, const FString& OutPath, FString& OutError, bool bExportVertexColors = false);

	/**
	 * Exports Asset as ExportMeshToGlb does, as an asset export the editor's export listeners see, so AssetProvenance
	 * writes the provenance Asset carries beside the file, as it does for a file the user exports. After a successful
	 * export, the sidecar an earlier export left beside OutPath is deleted whether or not a new one gets written, unless
	 * another file in that folder shares OutPath's name, which may own it; then it is kept (Provenance::RemoveSidecar).
	 * A failed export leaves the file an earlier export wrote to OutPath in place. Call from RunOnEditorTimer.
	 */
	bool ExportAssetToGlb(UObject& Asset, const FString& OutPath, FString& OutError);
}
