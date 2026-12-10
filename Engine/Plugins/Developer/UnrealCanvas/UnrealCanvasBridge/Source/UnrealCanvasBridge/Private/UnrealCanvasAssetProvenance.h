// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "JsonDomBuilder.h"
#include "Provenance/Data/Options/EProvenanceSaveFlags.h"

class UObject;

/**
 * Gives the assets an Unreal Canvas tool makes the provenance of the file they came from.
 *
 * The app signs a detached C2PA manifest for the file it sends and passes its path as the tool's ProvenancePath
 * argument. Most of the ways a tool makes assets never reach AssetProvenance's import listener, which reads the manifest
 * a file embeds or the sidecar beside it: promotion copies cached assets, a cutout is built from decoded pixels, and a
 * skybox imports re-encoded images. So each tool hands its assets over here.
 */
namespace UE::UnrealCanvasBridge::Provenance
{
	/** The schema of a tool's ProvenancePath argument: the manifest of the content its ContentArgument names or carries. */
	FJsonDomBuilder::FObject MakeProvenancePathProperty(const TCHAR* ContentArgument);

	/**
	 * Copies the provenance sidecar beside SourceFile, if it has one, beside CopiedFile under CopiedFile's name, where
	 * AssetProvenance's import listener looks for it. A tool that imports a renamed copy of a file calls this so the
	 * copy keeps the provenance a mesh can only carry in a sidecar.
	 *
	 * @return Whether a sidecar was copied.
	 */
	bool CopySidecar(const FString& SourceFile, const FString& CopiedFile);

	/**
	 * Deletes the provenance sidecar beside File, named as AssetProvenance names a sidecar, when no other file in that
	 * folder shares File's name: File is then the only file it can describe. A tool that has just written File calls
	 * this, so the sidecar of its earlier bytes does not sit beside the new ones. A sibling (Chair.fbx beside Chair.glb)
	 * may own the sidecar, so it is left.
	 */
	void RemoveSidecar(const FString& File);

	/**
	 * Attaches the provenance in ManifestFile to each of Assets, replacing any they carry.
	 *
	 * @param ManifestFile The tool's ProvenancePath argument. Empty attaches nothing.
	 * @param ContentFile The file the app sent, which the manifest binds. A manifest that does not bind it attaches nothing.
	 * @param Assets What the tool made from ContentFile. An object that cannot hold asset user data (a splat) is skipped.
	 * @param Flags Whether the packages of the assets are saved, or only marked dirty for the tool's own save.
	 * @return How many of Assets now carry the provenance.
	 */
	int32 AttachFromManifest(
		const FString& ManifestFile,
		const FString& ContentFile,
		TConstArrayView<UObject*> Assets,
		UE::AssetProvenance::EProvenanceSaveFlags Flags = UE::AssetProvenance::EProvenanceSaveFlags::None
		);

	/** The same, for content the app sent as bytes rather than as a file. Format is their file extension. */
	int32 AttachFromManifest(
		const FString& ManifestFile,
		TConstArrayView<uint8> ContentBytes,
		FStringView Format,
		TConstArrayView<UObject*> Assets,
		UE::AssetProvenance::EProvenanceSaveFlags Flags = UE::AssetProvenance::EProvenanceSaveFlags::None
		);
}
