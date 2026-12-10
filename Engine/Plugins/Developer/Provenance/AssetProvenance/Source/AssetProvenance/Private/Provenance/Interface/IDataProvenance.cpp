// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Interface/IDataProvenance.h"

#include "Provenance/Interface/Read/IProvenanceReader.h"

namespace UE::AssetProvenance
{
const IUnrealManifestReader* IDataProvenance::ReadWorkingManifest() const
{
	// Not an implementation of its own: the working manifest is one of the versions Read() reports, and the one it names
	// as active. Anything else here would be a second answer to a question already answered.
	const IProvenanceReader& ProvenanceReader = Read();

	// No guard on the index. GetUnrealManifestReader answers null for one that names nothing, which is what an asset
	// carrying no provenance should come back as anyway.
	return ProvenanceReader.GetUnrealManifestReader(ProvenanceReader.GetActiveManifestIndex());
}
}
