// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Why `FUnrealCanvasResultCache::FindStillImage` came back with the path it did.
 *
 * Exists for one reason: an empty path used to mean "there is nothing, stop asking", and now it can
 * also mean "not yet". A caller that caches the first empty answer -- which is the sane thing to do
 * for a disk probe that runs per cell per rebuild -- would otherwise never see a poster frame that
 * arrives a moment later.
 */
enum class EUnrealCanvasStillState : uint8
{
	/** No poster frame for this version, and none is coming. */
	None,

	/** A decodable poster frame is on disk at the returned path. */
	Ready,

	/**
	 * The version records a poster frame in a format this engine cannot decode, and the server has
	 * been asked to convert it. The path is empty; ask again shortly and it may not be.
	 */
	Pending,
};

/**
 * Unreal Canvas's on-disk result cache, read directly.
 *
 * A persisted canvas does NOT carry its result files: `persistence.ts` strips `versions[].files` on
 * every save, because the bytes live in the cache and duplicating their paths into the document
 * would strand them the moment a canvas is copied. So a node that has produced something looks
 * empty in the JSON, and the files come from here:
 *
 *     {root}/index/{canvasId}/{nodeId}/{versionId}/meta.json  ->  { "files": [ ...absolute... ] }
 *
 * Reading it directly rather than over HTTP is deliberate at this layer: the editor and the server
 * are the same machine by construction (the whole point of the native UI is mounting these files in
 * UE), so a viewer wants a path, not a stream. The server still owns *writing* the cache.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasResultCache
{
public:
	/** Process-wide instance. */
	static FUnrealCanvasResultCache& Get();

	/**
	 * Sets the storage roots, in search order.
	 *
	 * These come from `GET /api/project` -> `storage.root` plus `storage.layers[].path`: Unreal Canvas
	 * supports overlay storage layers, so "the storage root" is a stack rather than a path, and a
	 * result written against one layer must still resolve when another is mounted over it.
	 */
	void SetRoots(TArray<FString> InRoots);

	const TArray<FString>& GetRoots() const { return Roots; }

	/** False until the roots are known -- previews stay in their "not resolved yet" state rather
	 *  than reporting a missing result, which would be a different and wrong story. */
	bool IsConfigured() const { return Roots.Num() > 0; }

	/**
	 * The files a version produced, in the order the producer recorded them (so index 0 is the
	 * primary deliverable). Returns false when the version has no cache entry, which is the normal
	 * state for a node that has never run, and for one whose cache was evicted.
	 */
	bool ReadVersionFiles(
		const FString& CanvasId,
		const FString& NodeId,
		const FString& VersionId,
		TArray<FString>& OutFiles) const;

	/** The version's cache directory under the first root that has one. Empty when none does. */
	FString FindVersionDir(const FString& CanvasId, const FString& NodeId, const FString& VersionId) const;

	/**
	 * A still image standing in for a version whose deliverable is not one -- the poster frame
	 * the server records for every video generation.
	 *
	 * The cache entry keeps it as a `data:` URL inside `meta.json` rather than as a file, which is
	 * fine for a browser and useless to Slate, so the first caller writes it out under
	 * `{root}/unreal-cache/thumbs` and every caller after that gets a path. Derived data in the
	 * derived-data directory: the entry itself is never touched, so the web UI's view of the result
	 * is unchanged and a deleted thumb costs one decode to rebuild.
	 *
	 * Empty when the version has no recorded thumbnail -- the caller is meant to fall back to whatever
	 * it shows for a result with no picture, not to show a broken one.
	 *
	 * **WebP is the common case, not the exception.** Two thirds of the recorded thumbnails on a real
	 * store are `image/webp` (1238 of 1886, measured 2026-08-27), which UE cannot decode: `EImageFormat`
	 * has no entry for it and there is no libwebp in `Source/ThirdParty`. Rather than reporting those
	 * as "no picture" -- which is what makes a refused tile look broken -- this asks the server to
	 * convert one (`POST /api/image/transcode-inline`; it links `image-webp` already) and reports
	 * `Pending`. The conversion lands in the same thumbs directory the fast path probes, so a later
	 * call picks it up with nothing else changing. Nothing here ever blocks: the request is fired and
	 * this returns immediately, and a caller that does not pass `OutState` sees exactly the old
	 * behaviour.
	 */
	FString FindStillImage(
		const FString& CanvasId,
		const FString& NodeId,
		const FString& VersionId,
		EUnrealCanvasStillState* OutState = nullptr) const;

	/**
	 * The same poster frame, for a caller that already knows the version's DIRECTORY.
	 *
	 * Exists because a caller can arrive here holding either of two things and they are not
	 * interchangeable. The Slate editor knows the ids and asks the roots where that version lives; a
	 * Canvas document holds an absolute path to the deliverable and no ids at all -- its results are
	 * addressed by `FUnrealCanvasArtifact::Path` on purpose -- so `FindStillImage` above can only ever answer
	 * "empty" for it, which is what left every video cell in a Canvas versions strip showing a bare
	 * number. The directory is the one fact both callers can produce: `index/{canvas}/{node}/{version}`
	 * for one, `FPaths::GetPath(Artifact.Path)` for the other, and it is the same directory.
	 *
	 * Everything downstream -- the timestamp-keyed thumb name, the two-extension probe, the base64
	 * decode, the webp hand-off to the server -- is shared rather than copied, which matters more
	 * than the parameter: a second implementation would be a second answer to "does this version have a
	 * picture", and the interesting states (`Pending`, in-flight transcodes) are exactly the ones a
	 * copy gets subtly wrong.
	 */
	FString FindStillImageInVersionDir(const FString& VersionDir, EUnrealCanvasStillState* OutState = nullptr) const;

	/**
	 * The same poster frame again, for a caller holding the entry as one string.
	 *
	 * `{canvasId}/{nodeId}/{versionId}` -- the form a Canvas artifact carries (`FUnrealCanvasArtifact::CacheEntry`),
	 * because a value struct wants one field rather than three and the three are never useful apart.
	 * Splits and delegates; a key that is not three segments is not an error, it is a caller with no
	 * entry, and it answers empty.
	 */
	FString FindStillImageForEntry(const FString& EntryKey, EUnrealCanvasStillState* OutState = nullptr) const;

	/**
	 * Where a still for this entry SHOULD be written: `{root}/screenshots/{canvas}/{node}/{version}.png`.
	 *
	 * Public because something now writes one. Until a viewer could capture its own angle, the layout was
	 * the web's and this side only ever read it -- so the path existed twice inside the reader and nowhere
	 * a writer could reach.
	 *
	 * The same function for both directions, which is the point: a writer that built this path itself
	 * would agree with the reader right up until either moved, and the failure mode is silent. The
	 * thumbnail is written, nothing ever looks there, and the node goes on showing whatever it showed
	 * before -- indistinguishable from a capture that did not happen.
	 *
	 * Empty when there is no storage root or the key is not three segments; a caller with no entry is a
	 * caller with nowhere to put a thumbnail, not an error.
	 */
	FString MakeStillImagePathForEntry(const FString& EntryKey) const;

	/**
	 * Re-bases an absolute path recorded inside a canvas document onto this machine's storage roots.
	 *
	 * Some producers write result paths into the document itself (`versions[].metadata._outputValues`
	 * -- the named passes of an `unrealRender`, a python node's output), and unlike `versions[].files`
	 * those survive a save. They are absolute paths on *whoever ran the node*, so a canvas that has
	 * been shared, copied, or opened from a different storage root carries paths under someone else's
	 * home directory. Trusting them is how a node with a perfectly good result renders as a failure.
	 *
	 * Re-basing is sound because everything below a storage root is layout the server owns and
	 * reproduces identically everywhere, and under `blobs/` the tail is a content hash -- so the same
	 * tail names the same bytes wherever the root happens to live.
	 *
	 * Returns the path unchanged when it already exists, when nothing under a root matches, or when it
	 * is not storage-shaped at all; the caller decides what to do about a path that does not resolve,
	 * and this deliberately does not invent one.
	 */
	FString ResolveRecordedPath(const FString& RecordedPath) const;

	/**
	 * The cheapest file that can stand in for `SourcePath` at `DesiredMaxDim` pixels on its long edge.
	 *
	 * The server writes resized variants beside their source as `{stem}-{dim}.<MipVariantTag>.{png|jpg}`
	 * (`services/image_mips.rs`, tiers 512/1024/2048). Picking one up costs a stat and saves decoding
	 * a 4K source into a 200px node tile. Never generates: a miss returns the source, and a node body
	 * that decodes one full-size image is still far better than a node body that shows nothing.
	 */
	static FString FindDisplayFile(const FString& SourcePath, int32 DesiredMaxDim);

	/** The mip tiers the server generates. Public so a caller can reason about what it will get. */
	static const TArray<int32>& GetMipTiers();

private:
	/**
	 * Asks the server to convert one undecodable thumbnail into a PNG beside the ones this cache
	 * writes itself, and returns immediately.
	 *
	 * `Stem` is the full thumb path minus its extension -- the same stem the fast path probes -- so
	 * the conversion becomes visible to the next caller with no bookkeeping anywhere else. `Subtype`
	 * is only ever logged; the server sniffs the bytes and is the authority on what they are.
	 */
	void RequestTranscode(
		const FString& VersionId,
		const FString& Subtype,
		const FString& DataUrl,
		const FString& Stem) const;

	/**
	 * Asks the server to cut the first frame out of a video version, for the versions that record no
	 * thumbnail at all.
	 *
	 * **The web never needed one.** It draws a video into a `<video>` element and the browser renders
	 * frame zero for free, so the server writes a `thumbnail` for images and does not for video --
	 * and every video version in the corpus therefore arrives here with nothing to show. A 96-pixel
	 * strip cell cannot answer that with a media player: `UnrealCanvas.AuditVersions` counted 133 webm cells
	 * falling back to their version NUMBER, which is a version strip that cannot be navigated by eye.
	 *
	 * Extracted rather than requested from the server's own store, because there is nothing to request:
	 * no thumbnail was ever recorded for these and a backfill would have to re-walk every result the
	 * corpus holds. `/api/ffmpeg/extract-frame` writes to a path the CALLER names, so this points it
	 * straight at the same stem the fast path probes -- no bytes cross the wire and the next poll finds
	 * the file with no bookkeeping. Shares the in-flight/refused ledger with RequestTranscode for the
	 * reason documented there: the retry reaching this is a 1Hz poll per visible cell.
	 *
	 * Returns true when a request was issued, so the caller can report Pending rather than None.
	 */
	bool RequestVideoPoster(
		const FString& VersionId,
		const TSharedPtr<FJsonObject>& Meta,
		const FString& Stem) const;

	/**
	 * Thumb stems with a transcode in flight, and stems whose transcode was refused.
	 *
	 * `FindStillImage` runs per cell per rebuild and the retry that reaches it is a 1Hz poll, so
	 * without the first set one undecodable thumbnail becomes a request per tile per second. Without
	 * the second, a thumbnail the server cannot convert either -- a corrupt blob, an old server
	 * with no such route -- becomes that same storm forever, since nothing is ever written to make
	 * the fast path stop missing.
	 *
	 * A separate heap object, held shared, purely so the HTTP completion can be given a weak handle
	 * to it instead of a raw `this`. The process-wide cache outlives every request, but the automation
	 * tests build their own local instances against a scratch root, and one of those going out of
	 * scope with a request still in flight would write through a dangling pointer -- a use-after-free
	 * that only appears when the machine has no server, which is exactly the machine a test
	 * failure is least likely to be reproduced on.
	 */
	struct FTranscodeLedger
	{
		TSet<FString> InFlight;
		TSet<FString> Refused;
	};

	TArray<FString> Roots;

	/**
	 * Mutable because it is memoisation, not state a caller can observe: `FindStillImage` is a
	 * question about the store, and it stays const. Game-thread only, like everything on this class:
	 * viewers call it while building, and `PostForBytes` completes on the game thread too, so the
	 * two never race and no lock is needed.
	 */
	mutable TSharedRef<FTranscodeLedger> Transcodes = MakeShared<FTranscodeLedger>();
};
