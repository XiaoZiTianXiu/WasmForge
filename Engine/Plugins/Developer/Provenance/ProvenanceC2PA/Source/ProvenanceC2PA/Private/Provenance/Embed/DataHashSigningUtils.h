// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringFwd.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Embed/ProvenanceExcludeRegion.h"

class IFileHandle;

namespace UE::ProvenanceC2PA::DataHashSigningUtils
{
/**
 * Fixes the size of the manifest InBuilder will produce, so a region can be set aside for it before the file it binds to
 * is written.
 *
 * This is what breaks the circularity of a manifest that lives inside the bytes it hashes: the region holding it can only
 * be excluded from that hash if the region exists, at its final size, before the hash is taken. The placeholder both
 * reports the size and stows it, so that SignAgainstHost pads the signed manifest back up to exactly it, and it leaves
 * the DataHash assertion room for ten exclusions, which is more than a host is expected to need.
 *
 * Also stops the manifest from being embedded, since the caller stores it rather than the library.
 *
 * @return How many bytes the manifest will occupy, or 0 with the reason already logged.
 */
int64 CreateManifestPlaceholder(C2paFFI::FC2paBuilder& InBuilder);

/**
 * Signs InBuilder's manifest against InHostFile, leaving InExcludeRegions out of the hash.
 *
 * The exclusions travel inside the DataHash assertion, so anything later checking this manifest applies them without
 * being told about them. That is what lets the manifest be checked against a host it is itself stored in.
 *
 * @param InHostFile The file to bind to, read from its current position, so seek to the start first.
 * @param InExcludeRegions Every range of InHostFile that storing the manifest will change. Must not be empty: a host
 * about to be written with no range left out would fail its own binding.
 * @param InExpectedSize What CreateManifestPlaceholder reported. Checked rather than trusted, because signing only ever
 * pads a manifest up to it.
 * @param OutManifest Receives the signed manifest, at exactly InExpectedSize bytes. Left untouched on failure.
 * @return Whether OutManifest was filled in. The reason for a failure is already logged.
 */
bool SignAgainstHost(
	C2paFFI::FC2paBuilder& InBuilder,
	IFileHandle& InHostFile,
	TConstArrayView<AssetProvenance::FProvenanceExcludeRegion> InExcludeRegions,
	int64 InExpectedSize,
	TArray<uint8>& OutManifest);

/**
 * Signs InBuilder's manifest with a hash over all of InContent, for storing beside the content rather than inside it.
 *
 * @param InBuilder Must not carry a placeholder.
 * @param InContent Read in full from the start.
 * @param InFormat The content's media type.
 * @param OutManifest Receives the signed manifest store. Left untouched on failure.
 * @return Whether OutManifest was filled in. The reason for a failure is already logged.
 */
bool SignDetached(C2paFFI::FC2paBuilder& InBuilder, IFileHandle& InContent, FStringView InFormat, TArray<uint8>& OutManifest);
}

#endif // WITH_C2PA
