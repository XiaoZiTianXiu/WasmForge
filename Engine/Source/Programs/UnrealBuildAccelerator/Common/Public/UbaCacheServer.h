// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaHash.h"
#include "UbaHttpServer.h"
#include "UbaLogger.h"
#include "UbaMap.h"
#include "UbaStorage.h"
#include "UbaStringBuffer.h"
#include "UbaUnorderedMap.h"

namespace uba
{
	template<typename Key, typename Value> struct HashMap2;
	class CompactCasKeyTable;
	class Config;
	class NetworkServer;
	class StorageServer;
	struct BinaryReader;
	struct BinaryWriter;
	struct CacheBucket;
	struct CacheEntry;
	struct CacheEntries;
	struct ConnectionInfo;

	struct CacheServerCreateInfo
	{
		CacheServerCreateInfo(StorageServer& s, const tchar* rd, LogWriter& w = g_consoleLogWriter) : storage(s), rootDir(rd), logWriter(w) {}

		// Storage server
		StorageServer& storage;

		// Root dir
		const tchar* rootDir = nullptr;

		// Log writer
		LogWriter& logWriter;

		// The time cache entries will stay around after they were last used in hours (defaults to two days)
		// Set to zero to never expire
		u64 expirationTimeSeconds = 2*24*60*60;

		// Rate limit for expiration-triggered maintenance of idle buckets. Modified buckets always run
		// maintenance when they reach zero active clients, regardless of this
		u64 bucketMaintenanceIntervalSeconds = 60*60;

		// When disk free space drops below this, oldest cas is evicted (via bucket broadcast) even if cas is under capacity. 0 = disabled
		u64 lowDiskEvictionLimit = 2ull*1024*1024*1024;

		// The amount of reserved memory used per bucket when doing maintenance
		u64 maintenanceReserveSize = 256ull * 1024 * 1024;

		// Max size of cas bucket. When within 2mb it will start decreasing expiry time by one hour
		u64 bucketCasTableMaxSize = 32ull * 1024 * 1024;

		// Max number of server-wide key/value metadata entries. Set to zero for no limit
		u32 maxMetadataCount = 1000;

		// Max number of metadata strings on a bucket
		u32 bucketMaxMetadataCount = 5;

		void Apply(Config& config);
	};

	class CacheServer
	{
	public:
		CacheServer(const CacheServerCreateInfo& info);
		~CacheServer();

		bool Load(bool validateBuckets);
		bool Save();

		void SetForceFullMaintenance();

		void PrintStatusLine(const tchar* additionalInfo);
		bool RunMaintenance(bool force, bool allowSave, const Function<bool()>& shouldExit);

		bool ShouldShutdown();

		// Web handler serving CacheMessageType_HttpRequest (UbaCli cacheproxy tunnel).
		// UbaCacheService registers its router here and also uses it for -http directly.
		void SetWebRequestHandler(const HttpServer::RequestHandler& handler);
		void SetVersionInfo(const tchar* version); // shown on the web page

		void WriteStatusJson(Vector<char>& out, bool includeStallDiagnostics = false); // true also enables+reports stall sampling (web page requests it only while its table shows)
		void WriteClientsJson(Vector<char>& out, u32 maxHistory);
		void WriteBucketsJson(Vector<char>& out, u32 maxCount, const char* sortKey, bool descending, bool problemsOnly); // sorts/filters/truncates server-side; 5000 buckets must not ship 1MB json per poll
		void WriteMaintenanceJson(Vector<char>& out, u32 maxCount);
		#if UBA_FIND_MEM_LEAK
		void WriteMemoryLeakJson(Vector<char>& out); // expensive full container walk; call on demand, never from the dashboard poll
		u64 RequestMemoryLeakCollection();
		#endif
		void DisconnectClient(u32 clientId);
		void RemoveClientHistory(u32 clientId);
		void RequestBucketDelete(u64 bucketId); // Queued; performed by next maintenance (which is forced)
		void RequestMaintenance(); // Queues maintenance for all buckets; each runs as soon as it has zero active clients
		void RequestBucketMaintenance(u64 bucketId); // Queues maintenance for one bucket
		void RequestCasValidation(); // Performed by next maintenance (which is forced). Normalized cas entries are skipped
		void RequestBadCasDelete(); // Deletes the bad cas files found by the last validation
		bool GetBucketMetadata(u64 bucketId, Vector<TString>& out); // false if bucket is unknown
		bool ClearBucketMetadata(u64 bucketId); // false if bucket is unknown

		// Server-wide key/value metadata (distinct from per-bucket metadata above)
		void WriteMetadataJson(Vector<char>& out);
		bool DeleteMetadata(const tchar* key); // false if key is unknown

	private:
		using Bucket = CacheBucket;

		bool RunMaintenanceInternal(const Function<bool()>& shouldExit, bool allowSave);
		bool RunBucketMaintenance(Bucket& bucket, bool allowSave, bool forceAllSteps);
		void QueueBucketMaintenance(Bucket& bucket, bool highPriority = false);
		bool BucketNeedsMaintenance(Bucket& bucket, u64 nowFileTime, u64 forceDeletedCasSize);
		void RebuildBucketCasRefs(Bucket& bucket); // Parallel refcount rebuild after bucket deserialize
		CasKey GetNormalizedCasKey(Bucket& bucket, u32 casKeyOffset);
		bool AddCacheEntryRefs(Bucket& bucket, CacheEntries& cacheEntries, CacheEntry& entry, u32 clientId);
		void ReleaseCacheEntryRefs(Bucket& bucket, const CacheEntry& entry, Vector<CasKey>& outZeroRefKeys, u32 validTableSize = ~0u, const HashMap2<u32, u32>* oldToNewCasKeyOffset = nullptr);
		void QueueCasDrops(Vector<CasKey>& zeroRefKeys);
		void AppendForceDeletedCas(const UnorderedSet<CasKey>& keys);
		bool SaveBucket(Bucket& bucket, Vector<u8>& temp);
		bool SaveNoLock();
		bool SaveDbNoLock();
		void TrimMetadataNoLock();
		bool DeleteEmptyBuckets();
		void OnDisconnected(u32 clientId);
		#if UBA_FIND_MEM_LEAK
		void AppendMemoryLeakRuntimeJson(Vector<char>& out, bool includeMimallocBins);
		#endif

		struct Connection;
		struct ConnectionBucket;
		struct ClientHistory;

		ConnectionBucket& GetConnectionBucket(const ConnectionInfo& connectionInfo, BinaryReader& reader, u32* outClientVersion = nullptr);
		Bucket& GetBucket(BinaryReader& reader, const tchar* reason);
		Bucket& GetBucket(u64 id, const tchar* reason, bool addCommon = true, bool stampUse = true);
		void RegisterBucketUse(Bucket& bucket, u32 clientId, u32 haveSize);
		u32 GetMaintenanceWorkerCount();
		u32 GetBucketWorkerCount();

		bool HandleMessage(const ConnectionInfo& connectionInfo, u8 messageType, BinaryReader& reader, BinaryWriter& writer);
		bool HandleStoreEntry(ConnectionBucket& bucket, BinaryReader& reader, BinaryWriter& writer, u32 clientVersion, u32 clientId);
		bool HandleStoreEntryDone(const ConnectionInfo& connectionInfo, BinaryReader& reader);
		bool CheckFetchTableRequest(Bucket& bucket, u32 clientId, u32 haveSize, u32 size, const tchar* tableName);
		bool HandleFetchPathTable(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleFetchCasTable(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleFetchPathTable2(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleFetchCasTable2(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleFetchEntries(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleReportUsedEntry(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleAddBucketMetadata(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleFetchBucketMetadata(BinaryReader& reader, BinaryWriter& writer, u32 clientId);
		bool HandleAddMetadata(BinaryReader& reader, BinaryWriter& writer);
		bool HandleFetchMetadata(BinaryReader& reader, BinaryWriter& writer);
		bool HandleExecuteCommand(BinaryReader& reader, BinaryWriter& writer);
		bool HandleHttpRequest(BinaryReader& reader, BinaryWriter& writer);

		MutableLogger m_logger;
		NetworkServer& m_server;
		StorageServer& m_storage;

		StringBuffer<MaxPath> m_rootDir;

		Atomic<u64> m_cacheKeyFetchCount = 0;
		Atomic<u64> m_cacheKeyHitCount = 0;
		Atomic<bool> m_isRunningMaintenance = false;
		Atomic<bool> m_bucketIsOverflowing = false;
		Atomic<bool> m_forceMaintenance = false;

		Futex m_bucketsLock;
		Map<u64, Bucket> m_buckets;

		struct MetadataEntry
		{
			TString value;
			u64 lastAccessId = 0;
		};
		Futex m_metadataLock;
		Map<TString, MetadataEntry> m_metadata; // Server-wide key/value store; persisted in the top-level cachedb file
		u64 m_metadataAccessId = 0; // Monotonic LRU ordering, guarded by m_metadataLock

		Futex m_connectionsLock;
		Map<u32, Connection> m_connections;

		static constexpr u32 MaxClientHistory = 200;
		Vector<ClientHistory> m_clientHistory; // newest first, guarded by m_connectionsLock

		Futex m_pendingBucketDeletesLock;
		UnorderedSet<u64> m_pendingBucketDeletes;

		struct MaintenanceEntry
		{
			u64 id = 0; // Monotonic; stable row identity for the web page (rows shift as new runs prepend)
			u64 startTime = 0;
			u64 durationMs = 0;
			u64 bucketId = 0; // 0 = forced global run
			u32 bucketIndex = ~0u;
			u32 entriesAdded = 0;
			u32 overwrittenCount = 0;
			u64 addedCasBytes = 0;
			u64 deletedCasCount = 0;
			u64 deletedEntryCount = 0;
			u64 expiredEntryCount = 0;
			u64 corruptEntryCount = 0; // entries dropped because their offsets didn't resolve against the tables (historical corruption or a live client-reported bad reference)
			u64 casCount = 0;
			u64 casTotalBytes = 0;
			u64 totalEntryCount = 0;
			u64 oldestEntryMs = 0;
			u64 longestUnusedMs = 0;
		};
		static constexpr u32 MaxMaintenanceHistory = 100;
		Futex m_maintenanceHistoryLock;
		Vector<MaintenanceEntry> m_maintenanceHistory; // newest first
		u64 m_maintenanceHistoryIdCounter = 0; // guarded by m_maintenanceHistoryLock

		Atomic<bool> m_validateCasRequested;
		Atomic<u64> m_lastCasValidationTime; // 0 = never ran
		Atomic<u64> m_lastCasValidationDurationMs;
		Atomic<u64> m_lastCasValidationBad;
		Atomic<u64> m_lastCasValidationTotal;
		Vector<TString> m_lastCasValidationBadFiles; // guarded by m_maintenanceHistoryLock, capped

		Atomic<u64> m_corruptStoreRejects; // store messages rejected due to corrupt/out-of-bounds data
		Atomic<u64> m_versionMismatchCount; // connects refused due to network version mismatch

		HttpServer::RequestHandler m_webRequestHandler;
		TString m_versionInfo;

		UnorderedSet<CasKey> m_trackedDeletes;

		// Cas keys force-deleted while possibly still referenced by cache entries (capacity eviction, bad cas).
		// Monotonic list; each bucket consumes from its own forceDeletedCursor during maintenance.
		Futex m_forceDeletedCasLock;
		Vector<CasKey> m_forceDeletedCas;
		Atomic<u64> m_forceDeletedCasTotal; // Since boot; shown on web page

		UnorderedSet<CasKey> m_zeroRefCasCandidates; // two-sweep gc of unreferenced cas; only touched by service loop
		#if UBA_FIND_MEM_LEAK
		Atomic<u64> m_memoryLeakZeroRefCandidateCount = 0;
		Atomic<u64> m_memoryLeakZeroRefCandidateNodeBytes = 0;
		Atomic<u64> m_memoryLeakZeroRefCandidateBucketBytes = 0;
		#endif
		Futex m_casGcStatsLock;
		StorageImpl::CasGcStats m_casGcStats; // latest complete sweep, guarded by m_casGcStatsLock
		u64 m_nextStorageGcTime = 0;
		u64 m_nextEvictionTime = 0;
		u32 m_lastSweepBucketIndex = ~0u; // round-robin position for the sweep
		u32 m_nextBucketIndex = 0;
		u64 m_nextSaveTime = 0;
		Atomic<u32> m_bucketsInMaintenance;

		u64 m_lastRateSampleTime = 0; // network throughput peaks, sampled by the service loop
		u64 m_lastRateSentBytes = 0;
		u64 m_lastRateRecvBytes = 0;
		Atomic<u64> m_peakSendBytesPerSecond;
		Atomic<u64> m_peakRecvBytesPerSecond;

		Atomic<bool> m_shutdownRequested = false;
		Atomic<u64> m_totalEntryCount = 0;

		u64 m_maintenanceReserveSize = 0;
		u64 m_bucketCasTableMaxSize = 0;
		u32 m_maxMetadataCount = 0;
		u32 m_bucketMaxMetadataCount = 0;
		u64 m_creationTime = 0;
		u64 m_bootTime = 0;
		Atomic<u64> m_lastMaintenance; // written by concurrent bucket maintenance runs
		Atomic<u64> m_longestMaintenance;
		u64 m_expirationTimeSeconds = 0;
		u64 m_bucketMaintenanceIntervalSeconds = 0;
		u64 m_lowDiskEvictionLimit = 0;
		u32 m_peakConnectionCount = 0; // reset by every maintenance stats report
		Atomic<u32> m_peakConnectionCountSinceBoot;
		Atomic<bool> m_dbfileDirty = false;

		bool m_shouldWipe = false;
		bool m_forceAllSteps = false;

		StringKey m_statusLineKey;

		CacheServer(const CacheServer&) = delete;
		CacheServer& operator=(const CacheServer&) = delete;
	};
}
