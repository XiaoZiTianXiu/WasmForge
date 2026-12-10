// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaCacheEntry.h"
#include "UbaCompactTables.h"

namespace uba
{
	class StorageServer;
	class WorkManager;

	struct CacheBucket
	{
		CacheBucket(u64 id, u32 version);

		ReaderWriterLock m_cacheEntryLookupLock;
		UnorderedMap<CasKey, CacheEntries> m_cacheEntryLookup;

		CompactPathTable m_pathTable;
		CompactCasKeyTable m_casKeyTable;

		u64 m_id;
		u64 totalEntryCount = 0;
		u64 totalEntrySize = 0;
		Atomic<bool> hasDeletedEntries = false;
		Atomic<bool> needsSave = false;

		// Times are in file time from creation of cache database
		Atomic<u64> lastSavedTime = 0;
		Atomic<u64> lastUsedTime = 0; // last entry hit/store - compared against lastSavedTime to decide saves
		Atomic<u64> lastFetchedTime = 0; // any client rpc touching the bucket (table/entry fetches too); not persisted, feeds the web "Last used" column without dirtying the bucket
		u64 oldestUsedTime = 0; 

		u32 index = ~0u;

		ReaderWriterLock activeUseLock;
		Atomic<u32> activeUseCount;

		Atomic<u64> lastMaintenanceTime = 0; // In file time from creation of cache database (same base as lastUsedTime)
		Atomic<u64> lastFullMaintenanceTime = 0; // Last run that held the bucket exclusively (zero clients) - only those compact/save and enforce the cas table max
		Atomic<u64> fullMaintenanceWantedSince = 0; // Set when a run skips the exclusive steps while the bucket is dirty or overflowing; cleared by an exclusive run
		Atomic<u64> lastSqueezeTime = 0; // When the overflow squeeze last sacrificed entries (relative to db creation)
		Atomic<u64> lastSqueezeCount = 0; // Entries that squeeze deleted even though they would have survived configured expiration
		Atomic<u64> lastAgeDeleteTime = 0; // When expiry (normal or squeeze) last deleted entries; zero = nothing age-deleted this boot and the retention number is just staleness, not an enforced floor
		Atomic<u64> lastExpirationSeconds = 0; // Effective expiration used by last maintenance; lower than configured when the caskey table is overflowing
		Atomic<u64> lastCompactedCasKeyTableSize = 0; // Live-data estimate for the overflow squeeze; raw size includes dead offsets that compaction alone removes. Set at load and after each compaction
		Atomic<u32> addsSinceMaintenance = 0;
		Atomic<u32> overwrittenSinceMaintenance = 0; // Entries erased at store time because same inputs produced new outputs
		Atomic<u32> lastClientId = 0; // Last client that touched the bucket; shown on the web page to backtrack what populates what
		Futex lastClientHintLock;
		TString lastClientHint; // Hint (name) of the last client that registered; guarded by lastClientHintLock
		Futex metadataLock;
		Vector<TString> metadata; // Oldest-first; deduped and capped at bucketMaxMetadataCount by CacheServer::HandleAddBucketMetadata, guarded by metadataLock
		Atomic<u64> storedCasBytes = 0; // Output cas bytes published into this bucket since boot (compressed sizes)
		Atomic<u64> storedCasBytesSinceMaintenance = 0;
		Atomic<u64> largestEntryCasBytes = 0; // Largest single entry (sum of its output cas bytes) since boot
		Atomic<bool> maintenanceQueued = false;
		Atomic<bool> isRunningMaintenance = false;
		Atomic<bool> forceMaintenance = false; // Requested from web; runs as soon as the bucket has zero active clients
		Atomic<bool> offsetsScrubbed = false; // First maintenance per boot validates all entry offsets against the tables; keeps the no-op early-out from skipping the scrub
		u64 forceDeletedCursor = 0; // Index into CacheServer::m_forceDeletedCas of first key not yet consumed by this bucket

		struct MaintenanceContext;
		MaintenanceContext* m_maintenanceContext = nullptr;

		struct LoadStats
		{
			Atomic<u32> totalPathTableSize;
			Atomic<u32> totalCasKeyTableSize;
			Atomic<u64> totalCacheEntryCount;
		};

		bool Load(Logger& logger, BinaryReader& reader, u32 databaseVersion, LoadStats& outStats);
		bool Validate(Logger& logger, WorkManager& workManager);
	};
}