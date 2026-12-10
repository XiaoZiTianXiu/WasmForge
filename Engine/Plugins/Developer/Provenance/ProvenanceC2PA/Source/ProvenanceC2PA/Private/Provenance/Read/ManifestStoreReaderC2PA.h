// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Included rather than forward declared, because TUniquePtr needs the complete type to destroy one.
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Provenance/Read/ReadManifestsC2PA.h"

namespace UE::ProvenanceC2PA
{
/**
 * Answers everything IProvenanceReader asks of one manifest store, whatever the store happens to be in.
 *
 * Every version an asset or a file describes lives in a single store: the version it names as active, and each version
 * behind it as a sibling its ingredients link to. That shape is the same wherever the store came from, so answering
 * questions about it does not need to know - which is the whole reason this is separate from what feeds it.
 *
 * What the active version means does depend on where the store came from, and callers care about the difference.
 * @see FWorkingStoreReaderC2PA for an asset, where it is the version still being built, and IContentFileProvenance for a
 * file, where it is the version the file was signed with.
 */
class FManifestStoreReaderC2PA : public AssetProvenance::IProvenanceReader
{
public:

	/** @param InManifests What to answer from, which for a store that cannot change is everything this will ever need. */
	explicit FManifestStoreReaderC2PA(FReadManifestsC2PA InManifests);

	//~ Begin IProvenanceReader Interface
	virtual int32 NumManifests() const override;
	virtual int32 GetActiveManifestIndex() const override;
	virtual int32 GetParentManifestIndex(int32 InIndex) const override;
	virtual bool IsUnrealGeneratedManifest(int32 InIndex) const override;
	virtual const AssetProvenance::IGenericManifestReader* GetGenericManifestReader(int32 InIndex) const override;
	virtual const AssetProvenance::IUnrealManifestReader* GetUnrealManifestReader(int32 InIndex) const override;
	//~ End IProvenanceReader Interface

protected:

	/** Mutable because a refresh reconciles the readers with the store they were built from rather than changing what the store says. */
	mutable FReadManifestsC2PA Manifests;

	/**
	 * Brings Manifests up to date with whatever it was built from, and runs before every question below is answered.
	 *
	 * Does nothing by default, which is right for a store that cannot change under the reader - a file on disk was read
	 * in full before this existed. @see FWorkingStoreReaderC2PA, whose store is written every time the asset is edited.
	 */
	virtual void RefreshManifests() const {}
};
}
