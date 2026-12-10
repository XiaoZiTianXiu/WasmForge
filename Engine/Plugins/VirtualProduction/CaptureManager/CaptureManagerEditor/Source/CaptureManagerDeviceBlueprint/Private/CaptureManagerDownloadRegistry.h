// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerTakeId.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Misc/Optional.h"
#include "Misc/ScopeLock.h"

namespace UE::CaptureManager
{

/**
 * Active take downloads of one device session, keyed by take name, and the handshake that keeps a cancellation
 * from being lost between Register() and the export being started.
 *
 * The device's CancelExport only reaches an export once StartExport has returned, so a cancellation is latched
 * on the entry and the export is canceled by exactly one side: the canceller if the export was already published,
 * otherwise the downloader when it publishes. Callers invoke the device outside this registry's lock.
 */
struct FDownloadRegistry
{
	enum class ECancelResult : uint8
	{
		/** No download of that take is registered. */
		NotFound,
		/** Latched before the export was published; the downloader will not start or will cancel it. */
		Latched,
		/** The export is published; the caller must cancel it with OutTakeId. */
		CancelExport,
		/** A cancellation was already requested; nothing further to do. */
		AlreadyRequested,
	};

	/** Returns 0 if TakeName is already registered. */
	FTakeId Register(const FString& InTakeName)
	{
		FScopeLock Lock(&Mutex);
		if (ActiveDownloads.Contains(InTakeName))
		{
			return 0;
		}
		const FTakeId Id = NextId++;
		ActiveDownloads.Add(InTakeName, FEntry{ Id });
		return Id;
	}

	void Unregister(const FString& InTakeName)
	{
		FScopeLock Lock(&Mutex);
		ActiveDownloads.Remove(InTakeName);
	}

	TOptional<FTakeId> Find(const FString& InTakeName)
	{
		FScopeLock Lock(&Mutex);
		if (const FEntry* Found = ActiveDownloads.Find(InTakeName))
		{
			return Found->Id;
		}
		return {};
	}

	ECancelResult RequestCancel(const FString& InTakeName, FTakeId& OutTakeId)
	{
		FScopeLock Lock(&Mutex);
		FEntry* Found = ActiveDownloads.Find(InTakeName);
		if (!Found)
		{
			return ECancelResult::NotFound;
		}
		if (Found->bCancelRequested)
		{
			return ECancelResult::AlreadyRequested;
		}

		Found->bCancelRequested = true;
		OutTakeId = Found->Id;
		return Found->bExportPublished ? ECancelResult::CancelExport : ECancelResult::Latched;
	}

	/** True if a cancellation was latched; the downloader should then not start the export. */
	bool IsCancelRequested(const FString& InTakeName)
	{
		FScopeLock Lock(&Mutex);
		const FEntry* Found = ActiveDownloads.Find(InTakeName);
		return Found && Found->bCancelRequested;
	}

	/**
	 * Call after StartExport has returned. Returns true if a cancellation was latched before publication, in which
	 * case the caller must cancel the export itself; later requests return ECancelResult::CancelExport instead.
	 */
	bool PublishExportStarted(const FString& InTakeName)
	{
		FScopeLock Lock(&Mutex);
		FEntry* Found = ActiveDownloads.Find(InTakeName);
		if (!Found)
		{
			return false;
		}
		Found->bExportPublished = true;
		return Found->bCancelRequested;
	}

private:
	struct FEntry
	{
		FTakeId Id = 0;
		bool bCancelRequested = false;
		bool bExportPublished = false;
	};

	FCriticalSection Mutex;
	TMap<FString, FEntry> ActiveDownloads;
	FTakeId NextId = 1;
};

}
