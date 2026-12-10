// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/ManifestStoreReaderC2PA.h"

#include "Dom/JsonObject.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA
{
FManifestStoreReaderC2PA::FManifestStoreReaderC2PA(FReadManifestsC2PA InManifests)
	: Manifests(MoveTemp(InManifests))
{
}

int32 FManifestStoreReaderC2PA::NumManifests() const
{
	RefreshManifests();
	return Manifests.GenericReaders.Num();
}

int32 FManifestStoreReaderC2PA::GetActiveManifestIndex() const
{
	RefreshManifests();
	return Manifests.ActiveIndex;
}

int32 FManifestStoreReaderC2PA::GetParentManifestIndex(int32 InIndex) const
{
	RefreshManifests();

	// Worked out when the list was built rather than by walking the store again here, which is what lets one answer cover
	// both a signed manifest that names its parent by label and one still being recorded that can name nothing at all.
	//
	// A parent naming a version the list does not hold reads the same as no parent, which is what a truncated chain looks
	// like and what there is to point at either way.
	return Manifests.ParentIndices.IsValidIndex(InIndex) ? Manifests.ParentIndices[InIndex] : INDEX_NONE;
}

bool FManifestStoreReaderC2PA::IsUnrealGeneratedManifest(int32 InIndex) const
{
	RefreshManifests();
	return Manifests.UnrealReaders.IsValidIndex(InIndex) && Manifests.UnrealReaders[InIndex].IsValid();
}

const AssetProvenance::IGenericManifestReader* FManifestStoreReaderC2PA::GetGenericManifestReader(int32 InIndex) const
{
	RefreshManifests();
	return Manifests.GenericReaders.IsValidIndex(InIndex) ? Manifests.GenericReaders[InIndex].Get() : nullptr;
}

const AssetProvenance::IUnrealManifestReader* FManifestStoreReaderC2PA::GetUnrealManifestReader(int32 InIndex) const
{
	RefreshManifests();
	return Manifests.UnrealReaders.IsValidIndex(InIndex) ? Manifests.UnrealReaders[InIndex].Get() : nullptr;
}
}
