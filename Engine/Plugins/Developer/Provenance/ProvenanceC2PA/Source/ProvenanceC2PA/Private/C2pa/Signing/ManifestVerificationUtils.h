// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/Array.h"
#include "Containers/StringFwd.h"
#include "HAL/Platform.h"
#include "Templates/SharedPointer.h"

class FJsonObject;
class IFileHandle;

namespace UE::ProvenanceC2PA::ManifestVerificationUtils
{
/**
 * Checks a manifest against the content it claims to bind to, and reports what came back.
 *
 * For a manifest that sits beside its content rather than inside it, this is the only way its hard binding can be checked
 * at all: nowhere else are the manifest and the bytes it covers held together, and a verifier handed only the content
 * cannot find the manifest to begin with.
 *
 * @param InContent The content the manifest binds to. Read from its current position, so seek to the start first.
 * @param InFormat The content's media type. The library needs no handler for it to read the manifest, because the
 * manifest is supplied here rather than extracted from the content. Without a handler it cannot locate the manifest
 * either, which makes the report fail the DataHash. @see RemoveManifestLocationMismatch
 * @return What the library reported, or null with the reason logged. A manifest that fails to verify still produces a
 * report - saying so is the point.
 */
TSharedPtr<FJsonObject> ValidateManifestAgainstContent(IFileHandle& InContent, FStringView InFormat, const TArray<uint8>& InManifest);

/** The same as the IFileHandle version, for content already in memory. */
TSharedPtr<FJsonObject> ValidateManifestAgainstContent(const TArray<uint8>& InContent, FStringView InFormat, const TArray<uint8>& InManifest);

/** @return Whether InReport says the content matched the hash the manifest binds it to. */
bool DidDataHashMatch(const TSharedRef<FJsonObject>& InReport);

/**
 * Removes the assertion.dataHash.mismatch failures that only say the library could not locate the manifest in the content.
 *
 * Since c2pa-rs 0.91.0, a DataHash exclusion must match the manifest's location in the content. The library finds that
 * location through an asset handler for the format, and has none for a format such as .uasset. For a manifest supplied
 * separately from the content, it then reports a mismatch for every non-empty exclusion, even though the hash matched.
 * A failure is removed only when the same assertion also reports assertion.dataHash.match, so a real hash mismatch stays.
 *
 * Does nothing for a format the library has a handler for. There the failure means the exclusions do not cover the
 * manifest, or that the content holds no manifest at all. The library words both cases the same as the one removed here.
 *
 * @param InOutValidationResults The validation_results object of a report from ValidateManifestAgainstContent.
 * @param InFormat The media type the report was produced for.
 */
void RemoveManifestLocationMismatch(FJsonObject& InOutValidationResults, FStringView InFormat);
}

#endif // WITH_C2PA
