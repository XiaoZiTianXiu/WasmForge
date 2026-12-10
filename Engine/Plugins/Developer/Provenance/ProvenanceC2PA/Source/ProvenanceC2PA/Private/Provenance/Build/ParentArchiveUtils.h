// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"

class IFileHandle;

/**
 * Captures the version an asset's next manifest continues, as a single-ingredient archive.
 *
 * There are exactly two moments this can happen, and both are moments where bytes exist that will not exist again:
 *
 * - **at import**, from the file's own bytes, because adding them as an ingredient validates whatever manifest they
 *   carried and reads their identifiers and thumbnail, and Unreal converts them into its own format straight afterwards;
 * - **at each signature**, from the package just written together with the manifest bound to it, neither of which exists
 *   until the signature is half done.
 *
 * The archive is self-contained. Writing one builds a claim, which resolves whatever the ingredient pointed at and
 * materialises those bytes inside it - so a parent whose manifest sits beside its content rather than inside it survives
 * being stored as a resource and read back much later.
 */
namespace UE::ProvenanceC2PA::ParentArchiveUtils
{
/**
 * @return The ingredient JSON naming the version a manifest continues, labelled Keys::Unreal::Ingredients::ParentLabel.
 *
 * States the label, the relationship and the identifier mirror, and deliberately nothing else - everything the archive
 * already recorded about that version is what should stand, and only a field restated here would override it.
 *
 * Written by hand rather than through IngredientMetaData::MakeIngredientObject, because parentOf is not a relationship
 * that object can express: EIngredientRelationshipC2PA holds only the two a caller may ask for, and a parent is never
 * one of those. It follows from there being an earlier version rather than from anything a caller recorded.
 */
FString MakeParentIngredientJson();

/**
 * Captures InContentFile as the version an imported asset continues.
 *
 * @param InContext Must verify: whatever manifest the file carries is checked as its bytes are read, and that check is
 * the only thing entitling the asset to name it.
 * @param InContentFile Read from the start. Seek it there first.
 * @param InFormat The file's media type. May be empty, though the library documents no detection for the ingredient
 * path, so an empty value can fail here where reading the same file succeeded.
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
bool CaptureFromContentFile(
	C2paFFI::C2paContext& InContext,
	IFileHandle& InContentFile,
	FStringView InFormat,
	TArray<uint8>& OutArchive);

/**
 * Captures content whose manifest sits beside it as the version the asset's next manifest continues.
 *
 * Covers two cases: a host just signed in place, where the manifest was written into a region of the package the library
 * has no handler for, and content with a sidecar. Either way the manifest is registered as a builder resource and the
 * ingredient, stated in the builder's definition, points at it. The content itself is never handed to the builder: the
 * library would take a manifest embedded in it over the one named here. Naming the manifest obliges us to say whether we
 * checked it: checking happens here, and the report goes into the archive. The only edit is removing the dataHash mismatches that just say the library could not locate the
 * manifest (@see ManifestVerificationUtils::RemoveManifestLocationMismatch). Any other edit to the report would sign a
 * claim that the parent was checked when it was not. Fails if the manifest does not bind to the content.
 *
 * @param InContext The context to build the archive with. Checking the manifest uses a verifying context of its own.
 * @param InContentFile The file InManifest binds to, holding the bytes it was signed against. Read in full once, from the
 * start, to check the manifest against it. Must be called before it is written again.
 * @param InFormat The content's media type. The library needs no handler for it, because the manifest is supplied
 * rather than extracted. Not recorded in the archive.
 * @param InManifest The signed manifest store that binds to InContentFile: the one just signed into the host, or the
 * sidecar's bytes.
 * @param OutArchive Receives the single-ingredient archive naming the content as the parent. Left untouched on failure.
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
bool CaptureWithDetachedManifest(
	C2paFFI::C2paContext& InContext,
	IFileHandle& InContentFile,
	FStringView InFormat,
	TConstArrayView<uint8> InManifest,
	TArray<uint8>& OutArchive
	);

/**
 * The same as the IFileHandle version, for content already in memory.
 *
 * @param InContent The whole content InManifest binds to.
 */
bool CaptureWithDetachedManifest(
	C2paFFI::C2paContext& InContext,
	const TArray<uint8>& InContent,
	FStringView InFormat,
	TConstArrayView<uint8> InManifest,
	TArray<uint8>& OutArchive
	);
}

#endif // WITH_C2PA
