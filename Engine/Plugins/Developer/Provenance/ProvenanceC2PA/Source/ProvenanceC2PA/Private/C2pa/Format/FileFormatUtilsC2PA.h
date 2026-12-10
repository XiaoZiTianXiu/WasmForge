// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Provenance/Data/Embed/FileFormat.h"

namespace UE::ProvenanceC2PA::FileFormatUtils
{
/** @return The known formats the library can read embedded manifests from. */
TArray<AssetProvenance::FFileFormat> GetReadableFormats();

/** @return The known formats the library can embed manifests into. */
TArray<AssetProvenance::FFileFormat> GetEmbeddableFormats();

/**
 * Calls one of the library's c2pa_*_supported_mime_types functions.
 *
 * Despite their names, these return extensions and MIME types mixed in one list, e.g. "jpg", "jpeg", "image/jpeg".
 * @return Every string the library reported, or empty with a warning logged if the list could not be read.
 */
TArray<FString> ReadLibraryFormats(const char* const* (*InQuery)(uintptr_t*));
}

#endif // WITH_C2PA
