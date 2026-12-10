// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/Array.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class FJsonObject;
struct FEngineIdentitySettings;

namespace UE::ProvenanceC2PA
{
struct FManifestStoreSourceC2PA;
}

/**
 * What is left of reading and writing C2PA manifest stores directly.
 *
 * Most of what was here is gone. An asset's unsigned work used to live in a store that was archived, restored and
 * rewritten on every edit - which is what made the healing necessary, and what recording the work as data replaced.
 * @see ManifestFromHistory, which is where a manifest is assembled now.
 *
 * What remains is reading: a store is still how a *signed* manifest is read back, whether it came from a file, from the
 * archive naming the version an asset continues, or from a prompt's own bytes inside one.
 */
namespace UE::ProvenanceC2PA::WorkingStoreUtils
{
/**
 * Captures a content file as a store another asset can record it from.
 *
 * The one thing here that still writes a store rather than reading one, and the odd one out now: every other capture
 * produces a single-ingredient archive. It works because the store it builds holds exactly one ingredient and no
 * actions, and adding a store as an ingredient takes the active manifest's first ingredient - so what the consumer ends
 * up naming is the file. @see ParentArchiveUtils for the shape the rest of the code uses.
 *
 * @param InContent The whole content file, manifest included. Must outlive the call.
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
bool CaptureWorkingStoreFromContentFile(
	C2paFFI::C2paContext& InContext,
	const TArray<uint8>& InContent,
	FStringView InFormat,
	const FEngineIdentitySettings& InEngineIdentity,
	TArray<uint8>& OutArchive);

/**
 * Reads InArchive back as the JSON a manifest store serializes to.
 *
 * @param InContext Must be one that does not verify: an archive is bound to an empty asset and signed with a generated
 * certificate, so verifying it fails the read itself.
 * @param OutJson Receives the manifest store as JSON. Left untouched on failure.
 * @return Whether OutJson was filled in. The reason for a failure is already logged.
 */
bool ReadWorkingStoreJson(C2paFFI::C2paContext& InContext, const TArray<uint8>& InArchive, FString& OutJson);

/**
 * Reads the bytes a manifest holds under InUri, such as the text behind a prompt ingredient.
 *
 * Anything binary a manifest carries lives in an assertion of its own, named from wherever refers to it, so the JSON a
 * store reads back as holds the reference and not the content. Getting at the content means a live reader, which is why
 * this exists rather than the bytes simply being there.
 *
 * **Costs a whole store read**, the reader being opened and closed around the one resource. Callers asking repeatedly
 * should remember the answer. @see FUnrealManifestJsonReaderC2PA, which does.
 *
 * @param InUri Names the resource within the store, as read out of whatever referred to it.
 * @param OutBytes Receives the content. Left untouched on failure.
 * @return Whether OutBytes was filled in. The reason for a failure is already logged.
 */
bool ReadStoreResource(const FManifestStoreSourceC2PA& InSource, FStringView InUri, TArray<uint8>& OutBytes);

/**
 * Reads InSource back as a manifest store, opening it however its kind of bytes has to be opened.
 *
 * @return The store, or null if the source is empty or could not be read, with the reason already logged. Reading is
 * expensive, so a caller asking repeatedly should remember the answer.
 */
TSharedPtr<FJsonObject> ReadStore(const FManifestStoreSourceC2PA& InSource);
}

#endif // WITH_C2PA
