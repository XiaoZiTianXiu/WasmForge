// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** The byte ranges of a saved package that change when the provenance payload stored in it does. */
struct FPackageRegions
{
	/** Where the reserved payload bytes sit. */
	int64 PayloadOffset = INDEX_NONE;
	int64 PayloadSize = 0;

	/** Where the engine stores its own hash of the package, which moves with any change to the payload. */
	int64 SavedHashOffset = INDEX_NONE;

	/** How far the engine's hash reaches: the payload table of contents, or the whole file when there is none. */
	int64 SavedHashEnd = 0;

	bool IsValid() const { return PayloadOffset != INDEX_NONE && SavedHashOffset != INDEX_NONE; }
};

/**
 * Locates the two ranges of InPackageBytes that a hard binding over the package has to exclude.
 *
 * The payload is found by searching for InMarker rather than by walking the export map, because the marker is something
 * we put there and the export map is a versioned structure whose parsing would be one more thing to keep working. The
 * export map is read anyway and logged, so that whether the two agree is answerable.
 *
 * @param InMarker Unique bytes written at the start of the reserved payload.
 * @param InPayloadSize How many bytes were reserved, marker included.
 * @return Whether both ranges were found. The reason for a failure is already logged.
 */
bool FindPackageRegions(const TArray<uint8>& InPackageBytes, const TArray<uint8>& InMarker, int64 InPayloadSize, FPackageRegions& OutRegions);

/**
 * Writes InPayload over the reserved region and repairs the engine's package hash.
 *
 * The engine hashes the package into its own header and does so before the bytes reach disk, so patching afterwards
 * leaves that hash describing bytes that are no longer there. It is recomputed here the way the engine computes it: the
 * field is zeroed first, because the engine hashes the buffer before writing the value into the range it hashed.
 *
 * @param InPayload Must be no larger than FPackageRegions::PayloadSize, or every offset after it would move. Anything
 * shorter is zero-filled up to that size, so the region's contents are fully determined either way.
 * @return Whether the package was patched. The reason for a failure is already logged.
 */
bool PatchPackage(TArray<uint8>& InOutPackageBytes, const FPackageRegions& InRegions, TConstArrayView<uint8> InPayload);
}
