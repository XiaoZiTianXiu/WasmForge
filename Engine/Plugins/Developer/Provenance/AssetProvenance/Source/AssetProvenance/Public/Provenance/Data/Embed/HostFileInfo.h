// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Embed/ProvenanceExcludeRegion.h"
#include "Templates/UniquePtr.h"

namespace UE::AssetProvenance
{
/** A host file as it sits on disk with a region reserved in it, ready for provenance data to be bound to it. */
struct FHostFileInfo
{
	/**
	 * How many bytes were set aside. Zero means the reservation failed and nothing else here is meaningful.
	 *
	 * May exceed what was asked for, in which case the embedder pads the remainder itself.
	 * May be less than what asked for; this does not mean failure. The embedder could store the file externally: this is up to the embedder.
	 */
	uint64 ReservedSize = 0;

	/**
	 * The file to hash. Read from its current position, so seek to the start first: the binding, the check of it, and
	 * naming the host as an ingredient each read it once.
	 */
	TUniquePtr<IFileHandle> HostBytes;

	/** Every range of HostBytes that writing the provenance data will change. */
	TArray<FProvenanceExcludeRegion> ExcludeRegions;

	/** The host's media type, e.g. "application/vnd.epicgames.unreal.uasset". */
	FString Format;
};
}
