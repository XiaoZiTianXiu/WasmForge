// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// No WITH_C2PA guard: this says nothing about the library, and the readers holding one are compiled either way.
#include "Containers/Array.h"
#include "Containers/UnrealString.h"

namespace UE::ProvenanceC2PA
{
/**
 * Bytes a manifest store can be read out of, and everything the library has to be told in order to read them.
 *
 * Two kinds of bytes answer every question the read side asks: an asset's archived working store, and a content file
 * carrying a signed manifest. They hold the same shape of store and differ only in how they have to be opened, so
 * carrying that alongside the bytes is what lets one reader serve both.
 */
struct FManifestStoreSourceC2PA
{
	/**
	 * The bytes the store lives in. Not owned, and must outlive every reader built over it.
	 *
	 * A reference rather than a view because both kinds of source are an array that belongs to whoever handed it here -
	 * the asset for an archive, the provenance object for a file - and both replace their readers whenever it changes.
	 */
	const TArray<uint8>& Bytes;

	/** MIME type or extension of Bytes. @see Keys::Standard::ManifestStoreMimeType, which is what an archive is read as. */
	FString MediaType;

	/**
	 * The manifest store, where it sits beside Bytes rather than inside it, as with a sidecar. Bytes is then the content
	 * the store binds to. Not owned, and must outlive every reader built over it. Null where the store is inside Bytes.
	 */
	const TArray<uint8>* DetachedManifest = nullptr;

	/**
	 * Whether the signature over Bytes is one worth checking.
	 *
	 * False for a working store archive, which is bound to an empty asset and signed with a generated self-signed
	 * certificate, so verifying it fails the read itself. @see C2paContextUtils::CreateWorkingStoreReadContext.
	 *
	 * True for a content file, where the signature is the point: it is what says whether the manifest can be trusted at
	 * all, and reading one without checking it would report a history nothing vouches for as though it were established.
	 */
	bool bVerify = true;

	/**
	 * Whether Bytes holding no readable store is a surprise.
	 *
	 * True for a working store archive, which Unreal wrote itself and should always read back, so a failure there is
	 * something to hear about. False for a content file, most of which carry no provenance at all and are read on the
	 * chance that they do - warning about those would fire on every image anybody imports.
	 */
	bool bExpectsStore = true;
};
}
