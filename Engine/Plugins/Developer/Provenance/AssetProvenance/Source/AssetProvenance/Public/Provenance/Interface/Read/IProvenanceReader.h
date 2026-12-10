// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
class IGenericManifestReader;
class IUnrealManifestReader;

/** Allows inspecting provenance data about an asset. */
class IProvenanceReader
{
public:

	/**
	 * @return How many versions of the asset its provenance describes, including the one currently being built.
	 *
	 * Every version but one was signed by whoever produced it. The exception is the version still in progress, which
	 * GetActiveManifestIndex points at.
	 *
	 * Answering means reading the asset's provenance data, so it is worth asking once and keeping the answer.
	 */
	virtual int32 NumManifests() const = 0;

	/**
	 * @return The index of the version currently being built - the one every unsigned edit is recorded into - or
	 * INDEX_NONE if the provenance names none.
	 *
	 * What the other versions are history relative to, so this is the one to show as the asset's current state.
	 *
	 * INDEX_NONE where the asset has no provenance at all, and where its provenance names a current version that it
	 * does not itself hold, which means it is malformed.
	 */
	virtual int32 GetActiveManifestIndex() const = 0;

	/**
	 * @return The index of the version the one at InIndex continues, or INDEX_NONE if it continues none.
	 *
	 * The step immediately behind the one asked about, which is what makes the list above a history rather than a set:
	 * walking this from the active manifest visits the asset's versions newest first.
	 *
	 * INDEX_NONE is ordinary rather than a fault. The oldest version in a chain continues nothing, an asset authored in
	 * Unreal begins its own history and continues nothing until it has been signed once, and an index naming no manifest
	 * answers the same way.
	 */
	virtual int32 GetParentManifestIndex(int32 InIndex) const = 0;

	/**
	 * @return Whether Unreal wrote the version at InIndex.
	 *
	 * Which decides how much can be asked of it. A version produced by a camera, another editor or a hosted model
	 * service is still readable, but only through what the specification defines.
	 */
	virtual bool IsUnrealGeneratedManifest(int32 InIndex) const = 0;

	/**
	 * @return A reader for the version at InIndex asking only what the specification defines, or null if there is no
	 * such version.
	 *
	 * Available for every version, Unreal's own included - it simply sees less of those than the reader below does.
	 *
	 * Index order is for presentation and carries no meaning of its own - in particular it is not the order the versions
	 * were produced in. Provenance order is GetParentManifestIndex.
	 *
	 * The reader is owned by this one. A returned pointer stops being valid once the asset's provenance data is written
	 * again, so hold the index rather than the pointer.
	 */
	virtual const IGenericManifestReader* GetGenericManifestReader(int32 InIndex) const = 0;

	/**
	 * @return A reader that knows what Unreal meant by the version at InIndex, or **null unless Unreal wrote it**.
	 *
	 * Null is ordinary rather than a fault: an imported file's own manifest is somebody else's, and there is nothing
	 * Unreal-specific to read out of it. Fall back to the generic reader, which answers for any version.
	 *
	 * Owned and invalidated on the same terms as the reader above.
	 */
	virtual const IUnrealManifestReader* GetUnrealManifestReader(int32 InIndex) const = 0;

	virtual ~IProvenanceReader() = default;
};
}
