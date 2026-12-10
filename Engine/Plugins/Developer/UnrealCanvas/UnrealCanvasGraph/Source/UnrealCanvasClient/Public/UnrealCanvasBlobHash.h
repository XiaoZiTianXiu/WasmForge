// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * The content hash of a result artifact -- the key the conversion cache is addressed by.
 *
 * A port of the web UI's `src/lib/storage/blobHash.ts`, and it has to stay a port rather than an
 * independent answer: both clients convert the same artifacts into the same `<ConversionCacheMountRoot>` entries,
 * so a hash derived differently here would not be a second opinion, it would be a second *entry* --
 * the same mesh imported twice, under two keys, with the cache's whole point (convert once, share
 * across editors and users) quietly lost. Any change to the rule belongs in both files.
 *
 * Three sources, in the web's order:
 *   1. The path. Blob layout is `{root}/blobs/<hh>/<hh>/<sha256>/<filename>`, so the hash is the
 *      file's parent directory. Authoritative shape:
 *      the server's `src/services/storage/backend.rs::named_blob_path_in`.
 *   2. The version's `metadata._contentHashes`, written at persist time keyed by artifact id, for
 *      results that live in the per-version index tree instead (`index/<canvas>/<node>/<version>/
 *      output.glb` -- where every mesh and splat this editor has to show actually sits today).
 *   3. The file's own bytes. This is the web's `safeHash` fallback in `nodeRunner.ts`, which was not
 *      ported at first because nothing on this side ever had a result the first two routes could not
 *      answer for -- every artifact came from a document some client had already persisted. A
 *      Canvas-NATIVE run is the case that does not: it keeps its history in the value store, writes
 *      no cache entry, and leaves the downloaded file in `_downloads/<uuid>.glb`, which is neither
 *      blob-addressed nor accompanied by a `_contentHashes` table. Hashing the bytes is not a fourth
 *      opinion about the key -- it is the SAME function the other two report the output of, so it
 *      resolves to the same conversion-cache entry the web's copy of the file would.
 *
 * The metadata route answers only when the result has exactly ONE distinct hash. With several
 * artifacts there is no per-file key to disambiguate them, and a wrong hash does not fail cleanly:
 * it names some other artifact's cache entry, so the viewer shows the wrong asset with full
 * confidence. Refusing is the only safe answer.
 */
namespace UnrealCanvasBlobHash
{
	/** True for exactly 64 lowercase hex characters. The one shape an Unreal Canvas content hash has. */
	UNREALCANVASCLIENT_API bool IsContentHash(const FString& Candidate);

	/** The hash a blob-store path carries in its parent directory, or empty for any other path --
	 *  notably `<AppDataUploadsFolderName>/` staging files, which are only blob-addressed once their node runs. */
	UNREALCANVASCLIENT_API FString FromBlobPath(const FString& FilePath);

	/** The single distinct hash in a version's `metadata._contentHashes`, or empty when the table is
	 *  absent, malformed, or holds more than one. */
	UNREALCANVASCLIENT_API FString FromMetadata(const TSharedPtr<FJsonObject>& VersionMetadata);

	/**
	 * SHA-256 of a local file's bytes, or empty when it cannot be read or is larger than the web's cap.
	 *
	 * The cap is a SKIP, not a truncation, and copying that exactly is the whole discipline of this
	 * function: hashing the first 512 MB of a 600 MB file would produce a perfectly well-formed 64-hex
	 * string that names a cache entry the web would never write, which is worse than having no hash at
	 * all -- no hash degrades to "cannot preview", a wrong hash shows the wrong asset.
	 */
	UNREALCANVASCLIENT_API FString FromFileContents(const FString& FilePath);

	/** Path first, then the metadata table -- `deriveArtifactHash` in the web's words. */
	UNREALCANVASCLIENT_API FString DeriveArtifactHash(const FString& FilePath, const FString& MetadataHash);
}
