// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Provenance/Errors/RecordThumbnailError.h"
#include "Templates/ValueOrError.h"

class UObject;

namespace UE::AssetProvenance
{
class IManifestBuilder;

/** An asset's thumbnail in a file format, ready to be handed to a manifest. */
struct FEncodedThumbnail
{
	TArray64<uint8> Bytes;

	/** What Bytes is encoded as, e.g. "image/png". */
	FString MimeType;
};

/**
 * Encodes the thumbnail Unreal already holds for an asset, so that a manifest can show what was signed.
 *
 * Reads what is cached rather than rendering: rendering means driving the RHI and can capture an asset whose shaders and
 * textures are still compiling, which is too much to do behind a save or a signature. An asset nobody has looked at
 * therefore has nothing here, and that is an ordinary outcome rather than a failure.
 *
 * PNG when the thumbnail has any transparency and JPEG when it does not - JPEG cannot carry an alpha channel, and PNG
 * costs several times as many bytes for an image that does not need one.
 *
 * @return The encoded thumbnail, or why there is none. A failure to encode is already logged; NoThumbnail is not, being
 * an ordinary state rather than a fault.
 */
TValueOrError<FEncodedThumbnail, FRecordThumbnailError> EncodeCachedThumbnail(UObject& InAsset);

/**
 * Encodes InAsset's cached thumbnail and records it into InBuilder.
 *
 * Takes the builder rather than the provenance data so that a caller who is watching what gets recorded is the one whose
 * builder receives it. Reaching past that to the standard's own builder would record the thumbnail where nothing notices,
 * and the asset would be left carrying the previous one.
 */
TValueOrError<void, FRecordThumbnailError> RecordThumbnailInto(UObject& InAsset, IManifestBuilder& InBuilder);
}
