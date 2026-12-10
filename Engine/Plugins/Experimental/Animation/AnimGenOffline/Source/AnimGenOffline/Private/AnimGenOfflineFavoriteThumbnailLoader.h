// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/ObjectThumbnail.h"
#include "Templates/Atomic.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class UTexture2D;

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineFavoriteThumbnailSource
	{
		FString PackageFilename;
		FName AssetFullName;
		TArray<FString> ExternalCacheFilenames;
		FObjectThumbnail CachedThumbnail;
	};

	struct FAnimGenOfflineFavoriteThumbnailRequest
	{
		TAtomic<bool> bCanceled{false};
		TAtomic<bool> bComplete{false};
		FObjectThumbnail Thumbnail;
		int32 SourceIndex = INDEX_NONE;
		// Set on the game thread before the worker starts. Identifies the source list for the session thumbnail cache.
		TArray<FName> SourceNames;
		// One entry per source the worker examined, taken before reading it. Readable only after bComplete.
		TArray<uint64> SourceSignatures;
		// FPlatformTime::Seconds() stamps for latency diagnostics. The worker stamps are readable only after bComplete.
		double QueuedSeconds = 0.0;
		double StartedSeconds = 0.0;
		double FinishedSeconds = 0.0;
	};

	/**
	 * The result of looking up a favorite card's thumbnail in the session cache.
	 * Texture is null and bResolved is true when the cache knows that none of the sources has a thumbnail.
	 */
	struct FAnimGenOfflineCachedFavoriteThumbnail
	{
		UTexture2D* Texture = nullptr;
		int32 SourceIndex = INDEX_NONE;
		bool bResolved = false;
	};

	// Inputs must be snapshots prepared on the game thread. Results are readable only after bComplete.
	TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> LoadFavoriteThumbnailAsync(
		TArray<FAnimGenOfflineFavoriteThumbnailSource>&& Sources);
	bool CanStartFavoriteThumbnailLoad();
	// How many thumbnail workers may run at once, at most eight and at most half of the thread pool, but always at least one.
	int32 GetMaxConcurrentFavoriteThumbnailLoads();

	/**
	 * Fingerprints what a thumbnail source would decode to, without decoding it. Safe on any thread.
	 * Hashes the in-memory thumbnail bytes the decoder would read, raw pixels when present and compressed data otherwise, together
	 * with the size and time stamp of the package and of every external cache file.
	 * @param Source The source to fingerprint. Its cached thumbnail is read but not changed.
	 * @return A value that changes whenever the thumbnail this source supplies may have changed.
	 */
	uint64 GetFavoriteThumbnailSourceSignature(FAnimGenOfflineFavoriteThumbnailSource& Source);

	/**
	 * Looks up the decoded thumbnail a previous Add Character window loaded for the same ordered sources. Game thread only.
	 * Every source up to the one that supplied the cached image is fingerprinted again, so an edited, captured, or resaved
	 * thumbnail is never served stale. Sources after that one are not touched.
	 * @param Sources The same ordered sources a load request would receive.
	 * @return The cached texture and the index of the source that supplied it, or bResolved false when the sources must be loaded.
	 */
	FAnimGenOfflineCachedFavoriteThumbnail FindCachedFavoriteThumbnail(TArrayView<FAnimGenOfflineFavoriteThumbnailSource> Sources);

	/**
	 * Remembers the outcome of a completed, uncanceled load for later windows. Game thread only.
	 * @param Request The completed request, which carries the source names and the fingerprints its worker took.
	 * @param Texture The texture created from the request's thumbnail, or null when no source had a thumbnail.
	 */
	void AddCachedFavoriteThumbnail(const FAnimGenOfflineFavoriteThumbnailRequest& Request, UTexture2D* Texture);

	// Forgets every cached thumbnail. Game thread only.
	void ResetFavoriteThumbnailCache();

	// Cancels and joins all workers and releases cached textures before engine objects or this module can be torn down.
	void ShutdownFavoriteThumbnailLoader();
	// Accepts new loads again after a shutdown that did not end the editor session.
	void RestartFavoriteThumbnailLoader();
}
