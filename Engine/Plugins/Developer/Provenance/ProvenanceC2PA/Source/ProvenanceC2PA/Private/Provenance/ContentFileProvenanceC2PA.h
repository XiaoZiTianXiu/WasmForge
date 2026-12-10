// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Memory/SharedBuffer.h"
#include "Misc/Attribute.h"
#include "Provenance/Interface/IContentFileProvenance.h"
#include "Provenance/Read/ManifestStoreReaderC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

class FJsonObject;

namespace UE::ProvenanceC2PA
{
/**
 * Reports what one content file carries, and nothing beyond it.
 *
 * Everything answered here comes out of the store the file arrived with, which is why the active version is the one it
 * was signed with. Nothing writes, so the store cannot change once this exists and the readers below never rebuild.
 *
 * Noncopyable because those readers hold a reference to this object's own bytes, which a copy would leave pointing at
 * the original.
 */
class FContentFileProvenanceC2PA : public AssetProvenance::IContentFileProvenance, public FNoncopyable
{
public:

	/**
	 * @param InContent The file, read in full. Kept because the store lives inside it and reading a prompt's text goes
	 * back to it, which is what lets the handle it came from be closed.
	 * @param InDetachedManifest The store, where it was read from a sidecar rather than from inside InContent. Empty
	 * where the store is embedded.
	 * @param InFormat MIME type or extension of InContent, or empty to have the library work it out. Must not be empty
	 * with a detached manifest.
	 * @param InStore The store already read out of the file. The readers are built from it here rather than passed in
	 * ready-made, so that the bytes they refer to are this object's copy rather than whoever read the file first.
	 * @param InEngineIdentitySettings Read when this file is captured as an ingredient, that being a manifest of its own.
	 */
	FContentFileProvenanceC2PA(
		TArray<uint8> InContent,
		TArray<uint8> InDetachedManifest,
		FString InFormat,
		TSharedPtr<FJsonObject> InStore,
		TAttribute<FEngineIdentitySettings> InEngineIdentitySettings
		);

	//~ Begin IContentFileProvenance Interface
	virtual const AssetProvenance::IProvenanceReader& Read() const override;
	virtual TValueOrError<TSharedRef<AssetProvenance::ICapturedIngredient>, AssetProvenance::FCaptureAsIngredientError> CaptureAsIngredient() override;
	//~ End IContentFileProvenance Interface

private:

	/** Declared first: the manifest readers hold a store source referring to it. */
	const TArray<uint8> Content;

	/** Empty where the store is inside Content. Declared before the readers for the same reason as Content. */
	const TArray<uint8> DetachedManifest;

	const FString Format;

	TAttribute<FEngineIdentitySettings> EngineIdentitySettings;

	FManifestStoreReaderC2PA ManifestReader;

	/**
	 * What CaptureAsIngredient produced, or null until it first runs.
	 *
	 * Kept without anything having to invalidate it, unlike the same member on FUnrealDataProvenanceC2PA: the file it
	 * describes was read once and nothing here can edit it.
	 */
	FSharedBuffer CapturedIngredient;
};
}
