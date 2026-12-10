// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Serialization/CustomVersion.h"

class FArchive;

namespace UE::ProvenanceC2PA
{
/**
 * What precedes an asset's provenance payload and makes it readable again.
 *
 * A type of its own rather than statements inside the save and load functions, because its size is wanted before the
 * payload it introduces exists: a signature has to set aside room for the whole payload before the manifest filling most
 * of it has been built, and this is the one part of that total which can simply be measured. @see GetSerializedSize.
 *
 * Everything here is written as plain bytes, ahead of the reflected payload, so that a reader can get at it before it
 * knows how to read the rest.
 */
struct FAssetDataEnvelope
{
	/**
	 * The shape of the envelope itself, which is a different question from what the payload means.
	 *
	 * Numbered in the engine's own idiom for a wire version rather than with a Count sentinel: nothing iterates these, and
	 * what a reader needs is the newest value it understands. @see EUnrealProvenanceFormatVersionC2PA for the semantic
	 * version, which travels inside the payload and answers a different question.
	 */
	enum class EVersion : uint8
	{
		Initial = 0,

		VersionPlusOne,
		Latest = VersionPlusOne - 1
	};

	/**
	 * Says these bytes are ours before anything tries to read them as a struct.
	 *
	 * Reflected loading of arbitrary bytes does not fail cleanly - it reads whatever the tags happen to say - so the first
	 * thing written is something only this code writes.
	 */
	static constexpr uint32 Magic = 0x43325041;

	uint8 Version = static_cast<uint8>(EVersion::Latest);

	/**
	 * The engine version, because tagged property serialization reads its own tags differently depending on it.
	 *
	 * A memory archive reports the running build's version whatever wrote the bytes, so recording it is what makes a
	 * future change to that format detectable instead of silent.
	 */
	int32 FileVersionUE4 = 0;
	int32 FileVersionUE5 = 0;

	uint8 CustomVersionFormat = static_cast<uint8>(ECustomVersionSerializationFormat::Latest);

	/**
	 * Every registered custom version, not the ones we believe we depend on.
	 *
	 * The payload holds types we do not own - FInstancedStruct and FSoftObjectPath each carry a custom version of their
	 * own - and the point of writing the whole set is not having to audit that list again on every engine upgrade. It is
	 * also the only part of this whose size is not fixed, which is why measuring beats estimating.
	 */
	FCustomVersionContainer CustomVersions;

	/** @return The envelope this build writes: its own package versions, and every custom version registered in it. */
	static FAssetDataEnvelope ForThisBuild();

	/**
	 * @return How many bytes Serialize will write.
	 *
	 * Serializes into a buffer of its own and throws it away, there being no counting archive that agrees with a real one
	 * about FCustomVersionContainer. Cheap next to what a signature does with the answer.
	 */
	int64 GetSerializedSize() const;

	/**
	 * Reads or writes the envelope, whichever InOutArchive is for.
	 *
	 * @return Whether the envelope is usable. Always true when saving. When loading, false where the bytes are not ours
	 * or were written by a build whose envelope this one does not understand - both reported rather than read as
	 * something else.
	 */
	bool Serialize(FArchive& InOutArchive);

	/**
	 * Installs the recorded versions on InOutArchive, so that the payload is read under the rules it was written with.
	 *
	 * Loading only, and **before any archive proxy is constructed over InOutArchive**: SetUEVer does not propagate
	 * through a proxy, and a proxy copies the inner archive's state when it is built, so doing this afterwards would
	 * leave the read using the running build's versions instead of these.
	 */
	void ApplyTo(FArchive& InOutArchive) const;
};
}
