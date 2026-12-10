// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaCacheServer.h"
#include "UbaCacheBucket.h"
#include "UbaCompactTables.h"
#include "UbaConfig.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaDirectoryIterator.h"
#include "UbaFileAccessor.h"
#include "UbaHashMap.h"
#include "UbaNetworkServer.h"
#include "UbaStorageServer.h"
#include "UbaTcpSocketInfo.h"
#include "UbaTrace.h"
#include <algorithm>

#if UBA_FIND_MEM_LEAK
#include "UbaMimalloc.h"
#endif

#if defined(__clang__) && PLATFORM_WINDOWS && (defined(_M_X64) || defined(_M_IX86))
#include <x86intrin.h>
#endif

#if PLATFORM_WINDOWS
#include <psapi.h>
#elif PLATFORM_LINUX
#include <unistd.h>
#endif

//#include <oodle2.h>

// TODO
// - Serialize bucket to memory under the maintenance lock and flush to disk after release to shorten the client stall

#define UBA_TRACK_WORK_SCOPE(name) //TrackWorkScope tws(m_server, TCV(name));
#define UBA_CACHE_SERVER_ADD_HINT(name, start) //wc.tracker.AddHint(TCV(name), start);

#if PLATFORM_WINDOWS
#define UBA_FORCEINLINE __forceinline
#else
#define UBA_FORCEINLINE inline __attribute__ ((always_inline))
#endif

namespace uba
{
	// v10: per-entry inputCasRefs replaces per-key inputsThatAreOutputs
	// v11: added bucket metadata strings
	// v12: added server-wide key/value metadata
	// v13: added last-access ordering for server-wide metadata
	static constexpr u32 CacheFileVersion = 13;
	static constexpr u32 CacheFileCompatibilityVersion = 3;

	bool IsCaseInsensitive(u64 id) { return (id & (1ull << 32)) == 0; }

	void AppendJson(Vector<char>& out, const char* format, ...)
	{
		char buffer[1024];
		va_list args;
		va_start(args, format);
		int len = vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);
		if (len <= 0)
			return;
		if (len >= int(sizeof(buffer)))
			len = int(sizeof(buffer)) - 1;
		out.reserve(out.size() + len);
		for (int i = 0; i != len; ++i)
			out.push_back(buffer[i]);
	}

	#if UBA_FIND_MEM_LEAK
	struct MemoryLeakNamedValue
	{
		const char* sourceName;
		const char* jsonName;
		u64 value = 0;
		bool found = false;
	};

	#if PLATFORM_LINUX
	static bool ReadMemoryLeakValueFile(const char* path, u64& outValue, bool& outUnlimited)
	{
		FILE* file = fopen(path, "r");
		if (!file)
			return false;
		char text[64];
		bool read = fgets(text, sizeof(text), file) != nullptr;
		fclose(file);
		if (!read)
			return false;
		if (strncmp(text, "max", 3) == 0)
		{
			outValue = 0;
			outUnlimited = true;
			return true;
		}
		char* end = nullptr;
		unsigned long long value = strtoull(text, &end, 10);
		if (end == text)
			return false;
		outValue = u64(value);
		outUnlimited = false;
		return true;
	}

	static bool ReadMemoryLeakNamedValues(const char* path, MemoryLeakNamedValue* values, u32 valueCount, u64 multiplier = 1)
	{
		FILE* file = fopen(path, "r");
		if (!file)
			return false;
		char line[256];
		char name[64];
		unsigned long long value;
		bool foundAny = false;
		while (fgets(line, sizeof(line), file))
		{
			if (sscanf(line, "%63s %llu", name, &value) != 2)
				continue;
			for (u32 i = 0; i != valueCount; ++i)
			{
				MemoryLeakNamedValue& candidate = values[i];
				if (strcmp(name, candidate.sourceName) != 0)
					continue;
				candidate.value = u64(value) * multiplier;
				candidate.found = true;
				foundAny = true;
				break;
			}
		}
		fclose(file);
		return foundAny;
	}
	#endif

	static void AppendCgroupMemoryLeakJson(Vector<char>& out)
	{
		#if PLATFORM_LINUX
		u64 currentBytes = 0;
		u64 maxBytes = 0;
		bool currentUnlimited = false;
		bool maxUnlimited = false;
		bool hasCurrent = ReadMemoryLeakValueFile("/sys/fs/cgroup/memory.current", currentBytes, currentUnlimited);
		bool hasMax = ReadMemoryLeakValueFile("/sys/fs/cgroup/memory.max", maxBytes, maxUnlimited);
		if (!hasCurrent)
		{
			AppendJson(out, "{\"available\":false}");
			return;
		}

		MemoryLeakNamedValue memoryStat[] =
		{
			{ "anon", "anonBytes" },
			{ "file", "fileBytes" },
			{ "kernel", "kernelBytes" },
			{ "kernel_stack", "kernelStackBytes" },
			{ "pagetables", "pageTableBytes" },
			{ "sock", "socketBytes" },
			{ "shmem", "sharedMemoryBytes" },
			{ "file_mapped", "mappedFileBytes" },
			{ "inactive_file", "inactiveFileBytes" },
			{ "active_file", "activeFileBytes" },
			{ "slab", "slabBytes" },
		};
		MemoryLeakNamedValue memoryEvents[] =
		{
			{ "low", "low" },
			{ "high", "high" },
			{ "max", "max" },
			{ "oom", "oom" },
			{ "oom_kill", "oomKill" },
			{ "oom_group_kill", "oomGroupKill" },
		};
		MemoryLeakNamedValue hostMemory[] = { { "MemAvailable:", "availableBytes" } };
		ReadMemoryLeakNamedValues("/sys/fs/cgroup/memory.stat", memoryStat, u32(sizeof(memoryStat) / sizeof(memoryStat[0])));
		ReadMemoryLeakNamedValues("/sys/fs/cgroup/memory.events", memoryEvents, u32(sizeof(memoryEvents) / sizeof(memoryEvents[0])));
		ReadMemoryLeakNamedValues("/proc/meminfo", hostMemory, u32(sizeof(hostMemory) / sizeof(hostMemory[0])), 1024);

		AppendJson(out, "{\"available\":true,\"currentBytes\":%llu,\"limitBytes\":%llu,\"unlimited\":%s",
			(unsigned long long)currentBytes, (unsigned long long)(hasMax ? maxBytes : 0), hasMax && maxUnlimited ? "true" : "false");
		auto appendValues = [&](const char* name, MemoryLeakNamedValue* values, u32 valueCount)
			{
				AppendJson(out, ",\"%s\":{", name);
				bool first = true;
				for (u32 i = 0; i != valueCount; ++i)
				{
					const MemoryLeakNamedValue& value = values[i];
					if (!value.found)
						continue;
					AppendJson(out, "%s\"%s\":%llu", first ? "" : ",", value.jsonName, (unsigned long long)value.value);
					first = false;
				}
				AppendJson(out, "}");
			};
		appendValues("stat", memoryStat, u32(sizeof(memoryStat) / sizeof(memoryStat[0])));
		appendValues("events", memoryEvents, u32(sizeof(memoryEvents) / sizeof(memoryEvents[0])));
		appendValues("host", hostMemory, u32(sizeof(hostMemory) / sizeof(hostMemory[0])));
		AppendJson(out, "}");
		#else
		AppendJson(out, "{\"available\":false}");
		#endif
	}

	static void AppendMimallocMemoryLeakJson(Vector<char>& out, bool includeBins)
	{
		UbaMimallocStats stats;
		if (!uba_mimalloc_get_stats(&stats))
		{
			AppendJson(out, "{\"available\":false}");
			return;
		}

		u64 categorizedLiveBytes = stats.normal.current + stats.large.current + stats.huge.current;
		AppendJson(out, "{\"available\":true,\"statLevel\":%u", stats.statLevel);
		AppendJson(out, ",\"process\":{\"rssBytes\":%llu,\"peakRssBytes\":%llu,\"commitBytes\":%llu,\"peakCommitBytes\":%llu,\"pageFaults\":%llu}",
			(unsigned long long)stats.processRssBytes, (unsigned long long)stats.peakProcessRssBytes, (unsigned long long)stats.processCommitBytes,
			(unsigned long long)stats.peakProcessCommitBytes, (unsigned long long)stats.pageFaults);
		auto appendByteCount = [&](const char* name, const UbaMimallocStatCount& value)
			{
				AppendJson(out, ",\"%s\":{\"currentBytes\":%llu,\"peakBytes\":%llu,\"allocatedBytes\":%llu,\"freedBytes\":%llu}", name,
					(unsigned long long)value.current, (unsigned long long)value.peak, (unsigned long long)value.allocated, (unsigned long long)value.freed);
			};
		appendByteCount("reserved", stats.reserved);
		appendByteCount("committed", stats.committed);
		appendByteCount("pageCommitted", stats.pageCommitted);
		appendByteCount("malloc", stats.mallocBytes);
		appendByteCount("normal", stats.normal);
		appendByteCount("large", stats.large);
		appendByteCount("huge", stats.huge);
		AppendJson(out, ",\"derived\":{\"liveBlockBytes\":%llu,\"apiAllocationLiveBytes\":%llu,\"committedOutsideLiveBlocksBytes\":%llu}",
			(unsigned long long)categorizedLiveBytes, (unsigned long long)stats.mallocBytes.current,
			(unsigned long long)(stats.committed.current > categorizedLiveBytes ? stats.committed.current - categorizedLiveBytes : 0));
		AppendJson(out, ",\"pages\":{\"current\":%llu,\"peak\":%llu,\"allocated\":%llu,\"freed\":%llu,\"abandonedCurrent\":%llu,\"abandonedPeak\":%llu}",
			(unsigned long long)stats.pages.current, (unsigned long long)stats.pages.peak, (unsigned long long)stats.pages.allocated,
			(unsigned long long)stats.pages.freed, (unsigned long long)stats.abandonedPages.current, (unsigned long long)stats.abandonedPages.peak);
		AppendJson(out, ",\"segments\":{\"current\":%llu,\"peak\":%llu,\"abandonedCurrent\":%llu,\"abandonedPeak\":%llu,\"cachedCurrent\":%llu,\"cachedPeak\":%llu}",
			(unsigned long long)stats.segments.current, (unsigned long long)stats.segments.peak, (unsigned long long)stats.abandonedSegments.current,
			(unsigned long long)stats.abandonedSegments.peak, (unsigned long long)stats.segmentCache.current, (unsigned long long)stats.segmentCache.peak);
		AppendJson(out, ",\"threads\":{\"current\":%llu,\"peak\":%llu,\"started\":%llu,\"finished\":%llu}",
			(unsigned long long)stats.threads.current, (unsigned long long)stats.threads.peak, (unsigned long long)stats.threads.allocated, (unsigned long long)stats.threads.freed);
		AppendJson(out, ",\"operations\":{\"purgedCurrentBytes\":%llu,\"purgedTotalBytes\":%llu,\"resetCurrentBytes\":%llu,\"resetTotalBytes\":%llu,\"mmapCalls\":%llu,\"commitCalls\":%llu,\"resetCalls\":%llu,\"purgeCalls\":%llu,\"pagesExtended\":%llu,\"pagesNotRetired\":%llu,\"pageSearches\":%llu,\"pageSearchCount\":%llu}",
			(unsigned long long)stats.purged.current, (unsigned long long)stats.purged.allocated, (unsigned long long)stats.reset.current,
			(unsigned long long)stats.reset.allocated, (unsigned long long)stats.mmapCalls.count, (unsigned long long)stats.commitCalls.count,
			(unsigned long long)stats.resetCalls.count, (unsigned long long)stats.purgeCalls.count, (unsigned long long)stats.pagesExtended.count,
			(unsigned long long)stats.pageNoRetire.count, (unsigned long long)stats.searches.total, (unsigned long long)stats.searches.count);

		if (includeBins)
		{
			AppendJson(out, ",\"sizeBins\":[");
			bool first = true;
			for (u32 binIndex = 0; binIndex != stats.binCount; ++binIndex)
			{
				const UbaMimallocStatCount& blocks = stats.bins[binIndex];
				if (blocks.current == 0 && blocks.peak == 0 && blocks.allocated == 0 && blocks.freed == 0)
					continue;
				u64 blockSize = stats.binSizeBytes[binIndex];
				AppendJson(out, "%s{\"index\":%u,\"blockSizeBytes\":%llu,\"currentBlocks\":%llu,\"peakBlocks\":%llu,\"allocatedBlocks\":%llu,\"freedBlocks\":%llu,\"currentBlockBytes\":%llu}",
					first ? "" : ",", binIndex, (unsigned long long)blockSize, (unsigned long long)blocks.current, (unsigned long long)blocks.peak,
					(unsigned long long)blocks.allocated, (unsigned long long)blocks.freed, (unsigned long long)(blockSize * blocks.current));
				first = false;
			}
			AppendJson(out, "]");
		}
		AppendJson(out, "}");
	}
	#endif

	u64 GetProcessMemoryUsage(Logger& logger)
	{
		// Actual process working set/rss. Note system-wide numbers (GetMemoryInfo) are useless inside containers
#if PLATFORM_WINDOWS
		PROCESS_MEMORY_COUNTERS pmc;
		if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
			return pmc.WorkingSetSize;
#elif PLATFORM_LINUX
		if (FILE* f = fopen("/proc/self/statm", "r"))
		{
			unsigned long long sizePages = 0, rssPages = 0;
			int res = fscanf(f, "%llu %llu", &sizePages, &rssPages);
			fclose(f);
			if (res == 2)
				return u64(rssPages) * u64(getpagesize());
		}
#endif
		(void)logger;
		return 0;
	}

	void AppendJsonEscaped(Vector<char>& out, const char* str)
	{
		for (const char* it = str; *it; ++it)
		{
			char c = *it;
			if (c == '"' || c == '\\')
			{
				out.push_back('\\');
				out.push_back(c);
			}
			else if (u8(c) < 0x20)
				AppendJson(out, "\\u%04x", u32(u8(c)));
			else
				out.push_back(c);
		}
	}


	struct BitArray
	{
		void Init(MemoryBlock& memoryBlock, u32 bitCount, const tchar* hint)
		{
			u32 bytes = AlignUp((bitCount+7) / 8, 8u); // Align up to 64 bits
			data = (u64*)memoryBlock.Allocate(bytes, 8, hint);
			memset(data, 0, bytes);
			count = bytes / 8;
		}

		UBA_FORCEINLINE void Set(u32 bitIndex)
		{
			u32 index = bitIndex / 64;
			UBA_ASSERTF(index < count, TC("Out of bounds (%u/%u). Bit index : %u"), index, count, bitIndex);
			u32 bitOffset = bitIndex - index * 64;
			data[index] |= 1ull << bitOffset;
		}

		UBA_FORCEINLINE bool IsSet(u32 bitIndex)
		{
			u32 index = bitIndex / 64;
			UBA_ASSERTF(index < count, TC("Out of bounds (%u/%u). Bit index : %u"), index, count, bitIndex);
			u32 bitOffset = bitIndex - index * 64;
			return (data[index] & (1ull << bitOffset)) != 0;
		}

		UBA_FORCEINLINE u32 CountSetBits()
		{
			u64 bits = 0;
			for (u64 i=0,e=count; i!=e; ++i)
				bits += CountBits(data[i]);
			return u32(bits);
		}

		template<typename Func>
		void Traverse(const Func& func)
		{
			u32 index = 0;
			for (u64 i=0,e=count; i!=e; ++i)
			{
				u64 v = data[i];
				while (v)
				{
					u64 bitIndex = FindFirstBit(v);
					func(index + u32(bitIndex));
					v &= ~(1ull << bitIndex);
				}
				index += 64;
			}
		}

		static UBA_FORCEINLINE u64 CountBits(u64 bits)
		{
			#if defined(__clang__)
			return __builtin_popcountll(bits);
			#elif PLATFORM_WINDOWS && defined(_M_X64)
			return __popcnt64(bits);
			#else
			// https://en.wikipedia.org/wiki/Hamming_weight
			bits -= (bits >> 1) & 0x5555555555555555ull;
			bits = (bits & 0x3333333333333333ull) + ((bits >> 2) & 0x3333333333333333ull);
			bits = (bits + (bits >> 4)) & 0x0f0f0f0f0f0f0f0full;
			return (bits * 0x0101010101010101) >> 56;
			#endif
		}

		static UBA_FORCEINLINE u64 FindFirstBit(u64 v)
		{
			#if PLATFORM_WINDOWS && (defined(_M_X64) || defined(_M_IX86))
			// Use TZCNT intrinsic on Windows x86/x64
			return _tzcnt_u64(v);
			#elif PLATFORM_WINDOWS && defined(_M_ARM64) && !defined(__clang__)
			// Use the ARM64 equivalent
			return _CountTrailingZeros64(v);
			#elif PLATFORM_WINDOWS && defined(_M_ARM64)
			// clang-cl does not declare MSVC's _CountTrailingZeros64
			return __builtin_ctzll(v);
			#elif PLATFORM_LINUX && (defined(__x86_64__) || defined(__i386__))
			// Use GCC's built-in TZCNT equivalent for x86/x64
			return __builtin_ia32_tzcnt_u64(v);
			#elif PLATFORM_LINUX && defined(__aarch64__)
			// Use the ARM64 equivalent
			return __builtin_ctzll(v);
			#else
			u64 pos = 0;
			if (v >= 1ull<<32) { v >>= 32; pos += 32; }
			if (v >= 1ull<<16) { v >>= 16; pos += 16; }
			if (v >= 1ull<< 8) { v >>=  8; pos +=  8; }
			if (v >= 1ull<< 4) { v >>=  4; pos +=  4; }
			if (v >= 1ull<< 2) { v >>=  2; pos +=  2; }
			if (v >= 1ull<< 1) {           pos +=  1; }
			return pos;
			#endif
		}

		u64* data = nullptr;
		u32 count = 0;
	};

	struct CacheBucket::MaintenanceContext
	{
		MemoryBlock memoryBlock;
		BitArray deletedOffsets;
		bool isInitialized = false;
		bool shouldTest = false;
	};

	struct CacheServer::ConnectionBucket
	{
		ConnectionBucket(u64 i, u32 version) : pathTable(IsCaseInsensitive(i), 0, 0, version), id(i) {}
		CompactPathTable pathTable;
		CompactCasKeyTable casKeyTable;

		Futex deferredCacheEntryLookupLock;
		UnorderedMap<CasKey, CacheEntry> deferredCacheEntryLookup;
		u64 id;
		u32 index = ~0u;
	};

	struct CacheServer::Connection
	{
		u32 clientVersion;
		UnorderedMap<u64, ConnectionBucket> storeBuckets;
		u64 storeEntryCount = 0;
		UnorderedSet<Bucket*> usedBuckets; // Buckets this client touched (fetch or store); each holds one activeUseCount ref until disconnect
		u64 fetchEntryCount = 0;
		u64 fetchEntryHitCount = 0;
		u64 connectTime = 0;
		TString hint;
		bool readonly = false;
		bool observer = false; // Observers (cacheproxy web) don't block maintenance and are not kicked by it
		TcpSocketInfo lastTcpInfo; // last sample while connected; carried into history so disconnected rows keep mss/retrans/ts
	};

	struct CacheServer::ClientHistory
	{
		u32 id = 0;
		u32 clientVersion = 0;
		bool readonly = false;
		u64 connectDurationMs = 0;
		u64 disconnectTime = 0;
		u64 storeEntryCount = 0;
		u64 fetchEntryCount = 0;
		u64 fetchEntryHitCount = 0;
		u64 sendBytes = 0;
		u64 recvBytes = 0;
		u64 sendQueuePeakBytes = 0;
		u32 peakConnections = 0;
		TString hint;
		TString reason; // why the server dropped the client (empty = client closed normally)
		TcpSocketInfo tcpInfo; // last tcp sample before disconnect (mss/retrans/timestamps etc)
	};

	void CacheServerCreateInfo::Apply(Config& config)
	{
		const ConfigTable* tablePtr = config.GetTable(TC("CacheServer"));
		if (!tablePtr)
			return;
		const ConfigTable& table = *tablePtr;
		table.GetValueAsU64(expirationTimeSeconds, TC("ExpirationTimeSeconds"));
		table.GetValueAsU64(bucketMaintenanceIntervalSeconds, TC("BucketMaintenanceIntervalSeconds"));
		table.GetValueAsBytes(lowDiskEvictionLimit, TC("LowDiskEvictionLimit"));
		table.GetValueAsBytes(maintenanceReserveSize, TC("MaintenanceReserveSize"));
		table.GetValueAsBytes(bucketCasTableMaxSize, TC("BucketCasTableMaxSize"));
		table.GetValueAsU32(maxMetadataCount, TC("MaxMetadataCount"));
		table.GetValueAsU32(bucketMaxMetadataCount, TC("BucketMaxMetadataCount"));
	}

	CacheServer::CacheServer(const CacheServerCreateInfo& info)
	:	m_logger(info.logWriter, TC("UbaCacheServer"))
	,	m_server(info.storage.GetServer())
	,	m_storage(info.storage)
	{
		m_bootTime = GetTime();

		m_maintenanceReserveSize = info.maintenanceReserveSize;
		m_expirationTimeSeconds = info.expirationTimeSeconds;
		m_bucketMaintenanceIntervalSeconds = info.bucketMaintenanceIntervalSeconds;
		m_lowDiskEvictionLimit = info.lowDiskEvictionLimit;
		m_bucketCasTableMaxSize = info.bucketCasTableMaxSize;
		m_maxMetadataCount = info.maxMetadataCount;
		m_bucketMaxMetadataCount = info.bucketMaxMetadataCount;

		m_rootDir.count = GetFullPathNameW(info.rootDir, m_rootDir.capacity, m_rootDir.data, NULL);
		m_rootDir.Replace('/', PathSeparator).EnsureEndsWithSlash();

		m_storage.m_trackedDeletes = &m_trackedDeletes;

		m_server.RegisterService(CacheServiceId,
			[this](const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)
			{
				return HandleMessage(connectionInfo, messageInfo.type, reader, writer);
			},
			[](u8 messageType)
			{
				return ToString(CacheMessageType(messageType));
			}
		);

		m_server.RegisterOnClientDisconnected(CacheServiceId, [this](const Guid& clientUid, u32 clientId)
			{
				OnDisconnected(clientId);
			});
	}

	CacheServer::~CacheServer()
	{
		m_storage.m_trackedDeletes = nullptr;
		
		m_server.UnregisterOnClientDisconnected(CacheServiceId);
		m_server.UnregisterService(CacheServiceId);
	}

	bool CacheServer::Load(bool validateBuckets)
	{
		u64 startTime = GetTime();

		StringBuffer<> fileName(m_rootDir);
		fileName.EnsureEndsWithSlash().Append(TCV("cachedb"));

		FileAccessor file(m_logger, fileName.data);
		if (!file.OpenMemoryRead(0, false))
		{
			m_logger.Detail(TC("No database found. Starting a new one at %s"), fileName.data);
			m_creationTime = GetSystemTimeAsFileTime();
			m_dbfileDirty = true;
			return true;
		}
		BinaryReader reader(file.GetData(), 0, file.GetSize());

		u32 databaseVersion = reader.ReadU32();
		if (databaseVersion < CacheFileCompatibilityVersion || databaseVersion > CacheFileVersion)
		{
			m_logger.Detail(TC("Can't load database of version %u. Starting a new one at %s"), databaseVersion, fileName.data);
			return true;
		}
		if (databaseVersion == 3)
			m_creationTime = GetSystemTimeAsFileTime() - 1;
		else
			m_creationTime = reader.ReadU64();

		if (databaseVersion != CacheFileVersion)
			m_dbfileDirty = true;

		if (databaseVersion >= 12)
		{
			u32 metadataCount = reader.ReadU32();
			while (metadataCount--)
			{
				TString key = reader.ReadString();
				TString value = reader.ReadString();
				u64 lastAccessId = databaseVersion >= 13 ? reader.ReadU64() : ++m_metadataAccessId;
				m_metadataAccessId = Max(m_metadataAccessId, lastAccessId);
				m_metadata[std::move(key)] = { std::move(value), lastAccessId };
			}
			u64 oldMetadataCount = m_metadata.size();
			TrimMetadataNoLock();
			if (m_metadata.size() != oldMetadataCount)
				m_dbfileDirty = true;
		}

		CacheBucket::LoadStats stats;

		if (databaseVersion == 4)
		{
			u32 bucketCount = reader.ReadU32();
			while (bucketCount--)
			{
				Bucket& bucket = GetBucket(reader.ReadU64(), TC("Loading"), true, false);
				if (bucket.Load(m_logger, reader, databaseVersion, stats))
					RebuildBucketCasRefs(bucket);
			}
		}
		else
		{
			StringBuffer<MaxPath> bucketsDir(m_rootDir);
			bucketsDir.EnsureEndsWithSlash().Append(TCV("buckets"));
			TraverseDir(m_logger, bucketsDir, [&](const DirectoryEntry& e)
				{
					StringBuffer<128> keyName;
					keyName.Append(e.name, e.nameLen);
					u64 id;
					if (!keyName.Parse(id))
						return;
					GetBucket(id, TC("Loading"), false, false);
				});

			Futex toDeleteLock;
			Set<u64> toDelete;

			m_server.ParallelFor(GetBucketWorkerCount(), m_buckets, [&](const WorkContext&, auto& it)
				{
					u64 key = it->first;
					Bucket& bucket = it->second;

					StringBuffer<MaxPath> bucketFilename(bucketsDir);
					bucketFilename.EnsureEndsWithSlash().AppendValue(key);
					FileAccessor bucketFile(m_logger, bucketFilename.data);
					if (!bucketFile.OpenMemoryRead(0, false))
					{
						m_logger.Detail(TC("Failed to open bucket file %s"), bucketFilename.data);
						return;
					}
					BinaryReader reader(bucketFile.GetData(), 0, bucketFile.GetSize());
					u32 bucketVersion = reader.ReadU32();

					if (bucket.Load(m_logger, reader, bucketVersion, stats))
						if (!validateBuckets || bucket.Validate(m_logger, m_server))
						{
							bucket.lastCompactedCasKeyTableSize = bucket.m_casKeyTable.GetSize(); // saved buckets were compacted in the same exclusive pass
							RebuildBucketCasRefs(bucket);
							return;
						}

					bucketFile.Close();

					m_logger.Info(TC("Found invalid bucket %s. Deleting"), bucketFilename.data);
					DeleteFileW(bucketFilename.data);
					SCOPED_FUTEX(toDeleteLock, lock);
					toDelete.insert(key);

				}, TCV("LoadBucket"));

			for (auto key : toDelete)
				m_buckets.erase(key);

		}

		u64 totalEntries = 0;
		for (auto& kv : m_buckets)
			totalEntries += kv.second.totalEntryCount;
		m_totalEntryCount = totalEntries;

		u64 duration = GetTime() - startTime;
		m_logger.Detail(TC("Database loaded from %s (v%u)  in %s (%llu bucket(s) containing %s paths, %s keys, %s cache entries)"), fileName.data, databaseVersion, TimeToText(duration).str, m_buckets.size(), BytesToText(stats.totalPathTableSize).str, BytesToText(stats.totalCasKeyTableSize).str, CountToText(stats.totalCacheEntryCount.load()).str);
		return true;
	}

	CacheBucket::CacheBucket(u64 id, u32 version) : m_pathTable(IsCaseInsensitive(id), 0, 0, version), m_id(id) {}

	bool CacheBucket::Load(Logger& logger, BinaryReader& reader, u32 databaseVersion, LoadStats& outStats)
	{
		if (databaseVersion != CacheFileVersion)
			needsSave = true;

		if (databaseVersion > 8)
			m_pathTable.AddCommonStringSegments();

		u32 pathTableSize = reader.ReadU32();
		if (pathTableSize)
		{
			u64 skipCommonSegments = m_pathTable.GetSize();
			BinaryReader pathTableReader(reader.GetPositionData(), skipCommonSegments, pathTableSize);
			m_pathTable.ReadMem(pathTableReader, true);
			reader.Skip(pathTableSize);
		}
		outStats.totalPathTableSize += pathTableSize;

		u32 casKeyTableSize = reader.ReadU32();
		if (casKeyTableSize)
		{
			BinaryReader casKeyTableReader(reader.GetPositionData(), 0, casKeyTableSize);
			m_casKeyTable.ReadMem(casKeyTableReader, true);
			reader.Skip(casKeyTableSize);

			m_casKeyTable.Debug(m_pathTable);
		}
		outStats.totalCasKeyTableSize += casKeyTableSize;

		if (databaseVersion >= 11)
		{
			u32 metadataCount = reader.ReadU32();
			metadata.reserve(metadataCount);
			while (metadataCount--)
				metadata.push_back(reader.ReadString());
		}

		u32 entryLookupCount = reader.ReadU32();
		m_cacheEntryLookup.reserve(entryLookupCount);

		while (entryLookupCount--)
		{
			auto insres = m_cacheEntryLookup.try_emplace(reader.ReadCasKey());
			UBA_ASSERT(insres.second);
			auto& cacheEntries = insres.first->second;
			cacheEntries.ReadFromDisk(logger, reader, databaseVersion);

			for (auto& entry : cacheEntries.entries)
			{
				u64 used = entry.lastUsedTime ? entry.lastUsedTime : entry.creationTime;
				if (used > lastUsedTime) // lastUsedTime is not persisted per bucket; rebuild from entry times
					lastUsedTime = used;
			}
			totalEntryCount += cacheEntries.entries.size();
		}

		outStats.totalCacheEntryCount += totalEntryCount;
		return true;
	}

	// Refcounts are not persisted; rebuilt from entry outputs and recorded input refs after deserialize.
	// Runs a parallel pass over the entry lookup since large buckets have millions of entries
	void CacheServer::RebuildBucketCasRefs(Bucket& bucket)
	{
		Atomic<u64> droppedEntryCount;
		m_server.ParallelFor<100>(GetMaintenanceWorkerCount(), bucket.m_cacheEntryLookup, [&, keptOffsets = Vector<u32>(), takenOutputs = Vector<u32>()](const WorkContext&, auto& li) mutable
		{
			auto getNormalizedKey = [&](u32 casKeyOffset)
				{
					CasKey casKey;
					bucket.m_casKeyTable.GetKey(casKey, casKeyOffset);
					if (IsExecutable(casKey))
						casKey = AsExecutable(casKey, false);
					return casKey;
				};

			CacheEntries& cacheEntries = li->second;

			// One lock per entry list; shared with the other workers. Safe to hold since nothing can drop cas during load
			SCOPED_READ_LOCK(m_storage.m_casLookupLock, refLock);
			for (auto entryIt = cacheEntries.entries.begin(); entryIt != cacheEntries.entries.end();)
			{
				auto& entry = *entryIt;

				bool outputMissing = false;
				takenOutputs.clear();
				BinaryReader outputsReader(entry.outputCasKeyOffsets);
				while (outputsReader.GetLeft())
				{
					u32 casKeyOffset = u32(outputsReader.Read7BitEncoded());
					if (!m_storage.AddCacheRefNoLock(getNormalizedKey(casKeyOffset)))
					{
						outputMissing = true;
						break;
					}
					takenOutputs.push_back(casKeyOffset);
				}

				if (outputMissing) // Output cas vanished while server was down; entry can never serve a fetch
				{
					for (u32 casKeyOffset : takenOutputs) // zero-ref cas is picked up by the periodic gc
						m_storage.ReleaseCacheRefNoLock(getNormalizedKey(casKeyOffset));
					if (entryIt->id == cacheEntries.primaryId)
						cacheEntries.primaryId = ~0u;
					entryIt = cacheEntries.entries.erase(entryIt);
					++droppedEntryCount;
					bucket.hasDeletedEntries = true; // tables now hold unused offsets; first maintenance compacts
					bucket.needsSave = true;
					continue;
				}

				BinaryReader refsReader(entry.inputCasRefs);
				keptOffsets.clear();
				u64 keptRefsSize = 0;
				while (refsReader.GetLeft())
				{
					u32 casKeyOffset = u32(refsReader.Read7BitEncoded());
					if (!m_storage.AddCacheRefNoLock(getNormalizedKey(casKeyOffset)))
						continue;
					keptOffsets.push_back(casKeyOffset);
					keptRefsSize += Get7BitEncodedCount(casKeyOffset);
				}
				if (keptRefsSize != entry.inputCasRefs.size()) // some recorded input cas vanished while server was down; rewrite so release stays symmetric
				{
					entry.inputCasRefs.resize(keptRefsSize);
					BinaryWriter keptWriter(entry.inputCasRefs.data(), 0, keptRefsSize);
					for (u32 casKeyOffset : keptOffsets)
						keptWriter.Write7BitEncoded(casKeyOffset);
					bucket.needsSave = true;
				}

				++entryIt;
			}
		}, TCV("RebuildCasRefs"));

		if (u64 dropped = droppedEntryCount.load())
		{
			bucket.totalEntryCount -= Min(bucket.totalEntryCount, dropped);
			m_logger.Detail(TC("  Bucket %u dropped %llu cache entries with missing output cas while loading"), bucket.index, dropped);
		}
	}

	bool CacheBucket::Validate(Logger& logger, WorkManager& workManager)
	{
		Atomic<bool> success = true;
		workManager.ParallelFor(16, m_cacheEntryLookup, [&](const WorkContext&, auto& it)
			{
				if (!it->second.Validate(logger))
					success = false;
			}, TCV("ValidateBucket"));
		return success;
	}

	bool CacheServer::Save()
	{
		for (auto& kv : m_buckets)
		{
			Bucket& bucket = kv.second;
			if (bucket.lastSavedTime < bucket.lastUsedTime)
				bucket.needsSave = true;
		}

		return SaveNoLock();
	}

	struct FileWriter
	{
		static constexpr u64 TempBufferSize = 1024*1024;

		FileWriter(Logger& l, const tchar* fn)
		:	logger(l)
		,	fileName(fn)
		,	tempFileName(StringBuffer<MaxPath>(fn).Append(TCV(".tmp")).data)
		,	file(logger, tempFileName.c_str())
		{
			tempBuffer = (u8*)malloc(TempBufferSize);
		}

		~FileWriter()
		{
			free(tempBuffer);
		}

		void WriteBytes(const void* data, u64 size)
		{
			if (size > TempBufferSize)
			{
				if (tempBufferPos)
				{
					written += tempBufferPos;
					success &= file.Write(tempBuffer, tempBufferPos);
					tempBufferPos = 0;
				}
				success &= file.Write(data, size);
				written += size;
				return;
			}

			u8* readPos = (u8*)data;
			u64 left = size;
			while (left)
			{
				if (tempBufferPos != TempBufferSize)
				{
					u64 toWrite = Min(TempBufferSize - tempBufferPos, left);
					memcpy(tempBuffer+tempBufferPos, readPos, toWrite);
					tempBufferPos += toWrite;
					left -= toWrite;
					readPos += toWrite;
				}
				else
				{
					written += tempBufferPos;
					success &= file.Write(tempBuffer, tempBufferPos);
					tempBufferPos = 0;
				}
			}
		}

		template<typename T>
		void Write(const T& v)
		{
			WriteBytes(&v, sizeof(v));
		}

		bool Create() { return file.CreateWrite(); }

		bool Close()
		{
			success &= file.Write(tempBuffer, tempBufferPos);
			written += tempBufferPos;

			if (!success)
				return false;

			if (!file.Close())
				return false;

			if (!MoveFileExW(tempFileName.data(), fileName.data(), MOVEFILE_REPLACE_EXISTING))
				return logger.Error(TC("Can't move file from %s to %s (%s)"), tempFileName.data(), fileName.data(), LastErrorToText().data);

			return true;
		}

		Logger& logger;
		bool success = true;
		u8* tempBuffer = nullptr;
		u64 tempBufferPos = 0;
		u64 written = 0;
		TString fileName;
		TString tempFileName;
		FileAccessor file;
	};

	bool CacheServer::SaveBucket(Bucket& bucket, Vector<u8>& temp)
	{
		u64 saveStart = GetTime();

		StringBuffer<MaxPath> bucketsDir(m_rootDir);
		bucketsDir.EnsureEndsWithSlash().Append(TCV("buckets"));
		if (!m_storage.CreateDirectory(bucketsDir.data))
			return false;
		bucketsDir.EnsureEndsWithSlash();
		StringBuffer<MaxPath> bucketsFile(bucketsDir);
		bucketsFile.AppendValue(bucket.m_id);

		FileWriter file(m_logger, bucketsFile.data);
		
		if (!file.Create())
			return false;

		file.Write(CacheFileVersion);

		u32 pathTableSize = bucket.m_pathTable.GetSize();
		file.Write(pathTableSize);
		file.WriteBytes(bucket.m_pathTable.GetMemory(), pathTableSize);

		u32 casKeyTableSize = bucket.m_casKeyTable.GetSize();
		file.Write(casKeyTableSize);
		file.WriteBytes(bucket.m_casKeyTable.GetMemory(), casKeyTableSize);

		{
			SCOPED_FUTEX(bucket.metadataLock, metadataLock);
			u32 metadataCount = u32(bucket.metadata.size());
			file.Write(metadataCount);
			for (auto& str : bucket.metadata)
			{
				temp.resize(GetStringWriteSize(str.c_str(), str.size()));
				BinaryWriter metadataWriter(temp.data(), 0, temp.size());
				metadataWriter.WriteString(str);
				UBA_ASSERT(metadataWriter.GetPosition() == temp.size());
				file.WriteBytes(temp.data(), temp.size());
			}
		}

		u32 entryLookupCount = u32(bucket.m_cacheEntryLookup.size());
		file.Write(entryLookupCount);

		for (auto& kv2 : bucket.m_cacheEntryLookup)
		{
			file.Write(kv2.first);

			temp.resize(kv2.second.GetTotalSize(CacheNetworkVersion, true));
			BinaryWriter writer(temp.data(), 0, temp.size());
			kv2.second.Write(writer, CacheNetworkVersion, true);
			UBA_ASSERT(writer.GetPosition() == temp.size());
			file.WriteBytes(temp.data(), temp.size());
		}

		if (!file.Close())
			return false;

		bucket.lastSavedTime = GetSystemTimeAsFileTime() - m_creationTime;

		StringBuffer<256> log;
		log.Appendf(TC("    Bucket %u saved"), bucket.index);
		u32 version = bucket.m_pathTable.GetVersion();
		if (version != CacheBucketVersion)
			log.Appendf(TC(" (v%u)"), version);
		log.Appendf(TC(" - %s (%s)"), BytesToText(file.written).str, TimeToText(GetTime() - saveStart).str);
		m_logger.Log(LogEntryType_Detail, log);
		return true;
	}

	bool CacheServer::SaveNoLock()
	{
		if (!SaveDbNoLock())
			return false;

		Atomic<bool> success = true;

		// Note: DeleteEmptyBuckets is only safe from the forced maintenance path (bucket nodes must never be erased while clients can hold Bucket references)

		m_server.ParallelFor(GetBucketWorkerCount(), m_buckets, [&, temp = Vector<u8>()](const WorkContext&, auto& it) mutable
			{
				Bucket& bucket = it->second;
				if (!bucket.needsSave || bucket.m_cacheEntryLookup.empty())
					return;
				SCOPED_WRITE_LOCK(bucket.activeUseLock, activeUseLock); // serialize against RunBucketMaintenance's exclusive save of the same bucket
				if (!bucket.needsSave || bucket.m_cacheEntryLookup.empty())
					return;
				if (SaveBucket(bucket, temp))
					bucket.needsSave = false;
				else
					success = false;
			}, TCV("SaveNoLock"));

		return success;
	}

	bool CacheServer::SaveDbNoLock()
	{
		if (!m_dbfileDirty.exchange(false))
			return true;
		StringBuffer<MaxPath> fileName(m_rootDir);
		fileName.EnsureEndsWithSlash().Append(TCV("cachedb"));

		FileWriter file(m_logger, fileName.data);
		
		if (!file.Create())
		{
			m_dbfileDirty = true;
			return false;
		}

		file.Write(CacheFileVersion);

		file.Write(m_creationTime);

		{
			SCOPED_FUTEX(m_metadataLock, lock);
			u32 metadataCount = u32(m_metadata.size());
			file.Write(metadataCount);
			Vector<u8> temp;
			for (auto& kv : m_metadata)
			{
				temp.resize(GetStringWriteSize(kv.first.c_str(), kv.first.size()) + GetStringWriteSize(kv.second.value.c_str(), kv.second.value.size()) + sizeof(u64));
				BinaryWriter writer(temp.data(), 0, temp.size());
				writer.WriteString(kv.first);
				writer.WriteString(kv.second.value);
				writer.WriteU64(kv.second.lastAccessId);
				UBA_ASSERT(writer.GetPosition() == temp.size());
				file.WriteBytes(temp.data(), temp.size());
			}
		}

		if (!file.Close())
		{
			m_dbfileDirty = true;
			return false;
		}
		return true;
	}

	void CacheServer::TrimMetadataNoLock()
	{
		while (m_maxMetadataCount && m_metadata.size() > m_maxMetadataCount)
		{
			auto oldest = m_metadata.begin();
			auto it = oldest;
			for (++it; it != m_metadata.end(); ++it)
				if (it->second.lastAccessId < oldest->second.lastAccessId)
					oldest = it;
			m_metadata.erase(oldest);
		}
	}

	bool CacheServer::DeleteEmptyBuckets()
	{
		SCOPED_FUTEX(m_bucketsLock, bucketsLock); // clients are kicked in the forced path but http status/buckets json readers iterate m_buckets any time
		for (auto it=m_buckets.begin(); it!=m_buckets.end();)
		{
			Bucket& bucket = it->second;
			if (!bucket.m_cacheEntryLookup.empty())
			{
				++it;
				continue;
			}

			StringBuffer<MaxPath> bucketsFile(m_rootDir);
			bucketsFile.EnsureEndsWithSlash().Append(TCV("buckets")).EnsureEndsWithSlash().AppendValue(it->first);
			DeleteFileW(bucketsFile.data);
			m_logger.Detail(TC("    Bucket %u was empty. Deleted"), bucket.index);
			it = m_buckets.erase(it);
		}
		return true;
	}

	void CacheServer::SetForceFullMaintenance()
	{
		m_forceAllSteps = true;
	}

	void CacheServer::PrintStatusLine(const tchar* additionalInfo)
	{
		SCOPED_READ_LOCK(m_storage.m_casLookupLock, lookupLock);
		u64 totalCasCount = m_storage.m_casLookup.size();
		lookupLock.Leave();

		SCOPED_FUTEX(m_storage.m_accessLock, accessLock);
		u64 totalCasSize = m_storage.m_casTotalBytes;
		accessLock.Leave();

		SCOPED_FUTEX_READ(m_bucketsLock, bucketsLock);
		u64 bucketCount = m_buckets.size();
		u32 maxPathTable = 0;
		u32 maxKeyTable = 0;
		for (auto& kv : m_buckets)
		{
			maxPathTable = Max(maxPathTable, kv.second.m_pathTable.GetSize());
			maxKeyTable = Max(maxKeyTable, kv.second.m_casKeyTable.GetSize());
		}
		bucketsLock.Leave();

		StringBuffer<> text;
		text.Appendf(TC("CasFiles: %s (%s) Buckets: %llu Entries: %s MaxPathTable: %s MaxKeyTable: %s%s"), CountToText(totalCasCount).str, BytesToText(totalCasSize).str, bucketCount, CountToText(m_totalEntryCount).str, BytesToText(maxPathTable).str, BytesToText(maxKeyTable).str, additionalInfo);
		if (u64 evictedTotal = m_forceDeletedCasTotal.load())
			text.Appendf(TC(" EvictedReferencedCas: %s"), CountToText(evictedTotal).str);

		StringKey statusLineKey = ToStringKeyNoCheck(text.data, text.count);
		if (statusLineKey == m_statusLineKey)
			return;
		m_statusLineKey = statusLineKey;
		m_logger.Log(LogEntryType_Info, text);
	}

	CasKey CacheServer::GetNormalizedCasKey(Bucket& bucket, u32 casKeyOffset)
	{
		CasKey casKey;
		bucket.m_casKeyTable.GetKey(casKey, casKeyOffset);
		if (IsExecutable(casKey))
			casKey = AsExecutable(casKey, false);
		return casKey;
	}

	bool CacheServer::AddCacheEntryRefs(Bucket& bucket, CacheEntries& cacheEntries, CacheEntry& entry, u32 clientId)
	{
		// All outputs must be referencable; an entry with a missing output cas can never serve a fetch
		Vector<u32> takenOutputs;
		u64 outputCasBytes = 0;
		BinaryReader outputsReader(entry.outputCasKeyOffsets);
		while (outputsReader.GetLeft())
		{
			u32 casKeyOffset = u32(outputsReader.Read7BitEncoded());
			CasKey casKey = GetNormalizedCasKey(bucket, casKeyOffset);
			u64 casSize = 0;
			if (m_storage.AddCacheRef(casKey, &casSize))
			{
				takenOutputs.push_back(casKeyOffset);
				outputCasBytes += casSize;
				continue;
			}
			m_logger.Info(TC("Client %u cache entry dropped because output cas %s disappeared before entry was published"), clientId, CasKeyString(casKey).str);
			Vector<CasKey> zeroRefKeys;
			for (u32 takenOffset : takenOutputs)
			{
				CasKey takenKey = GetNormalizedCasKey(bucket, takenOffset);
				if (m_storage.ReleaseCacheRef(takenKey))
					zeroRefKeys.push_back(takenKey);
			}
			QueueCasDrops(zeroRefKeys);
			return false;
		}

		// Validate the entry's shared ranges up front and compute the exact ref output size. Ranges must be
		// monotonic, non-overlapping and inside the shared offsets the entry was built against; anything else is a
		// corrupt entry that must be dropped (and an unvalidated range sum could demand an absurd allocation below)
		u64 refWorstCase = entry.extraInputCasKeyOffsets.size();
		{
			BinaryReader r(entry.sharedInputCasKeyOffsetRanges);
			u64 prevEnd = 0;
			u64 sharedInputCasKeyOffsetsSize = cacheEntries.sharedInputCasKeyOffsets.size();
			while (r.GetLeft())
			{
				u64 begin = r.Read7BitEncoded();
				u64 end = r.Read7BitEncoded();
				if (begin < prevEnd || begin > end || end > sharedInputCasKeyOffsetsSize)
				{
					m_logger.Error(TC("Client %u cache entry dropped because its shared input offset ranges are corrupt (%llu-%llu, prev end %llu, shared size %llu)"), clientId, (unsigned long long)begin, (unsigned long long)end, (unsigned long long)prevEnd, (unsigned long long)cacheEntries.sharedInputCasKeyOffsets.size());
					Vector<CasKey> zeroRefKeys;
					for (u32 takenOffset : takenOutputs)
					{
						CasKey takenKey = GetNormalizedCasKey(bucket, takenOffset);
						if (m_storage.ReleaseCacheRef(takenKey))
							zeroRefKeys.push_back(takenKey);
					}
					QueueCasDrops(zeroRefKeys);
					return false;
				}
				refWorstCase += end - begin;
				prevEnd = end;
			}
		}

		// Inputs whose cas exists in casdb hold a ref too. Record exactly which offsets took a ref so release stays
		// symmetric. Offsets are re-emitted with the same encoding they arrive with, so refWorstCase is exact - and
		// multiple mb for a big link entry, far beyond any stack buffer (BinaryWriter bounds checks compile out in shipping)
		StackBinaryWriterWithOverflow<256*1024> refWriter(refWorstCase);
		auto refInputOffset = [&](u32 casKeyOffset)
			{
				if (m_storage.AddCacheRef(GetNormalizedCasKey(bucket, casKeyOffset)))
					refWriter.Write7BitEncoded(casKeyOffset);
			};

		BinaryReader extraReader(entry.extraInputCasKeyOffsets);
		while (extraReader.GetLeft())
			refInputOffset(u32(extraReader.Read7BitEncoded()));

		BinaryReader rangeReader(entry.sharedInputCasKeyOffsetRanges);
		while (rangeReader.GetLeft())
		{
			u64 begin = rangeReader.Read7BitEncoded();
			u64 end = rangeReader.Read7BitEncoded();
			BinaryReader inputReader(cacheEntries.sharedInputCasKeyOffsets.data(), begin, end);
			while (inputReader.GetLeft())
				refInputOffset(u32(inputReader.Read7BitEncoded()));
		}

		entry.inputCasRefs.resize(refWriter.GetPosition());
		memcpy(entry.inputCasRefs.data(), refWriter.GetData(), refWriter.GetPosition());

		// Usage stats for the web page: how many cas bytes this bucket's stores bring in and the largest single entry
		bucket.storedCasBytes += outputCasBytes;
		bucket.storedCasBytesSinceMaintenance += outputCasBytes;
		u64 prevLargest = bucket.largestEntryCasBytes.load();
		while (outputCasBytes > prevLargest && !bucket.largestEntryCasBytes.compare_exchange_weak(prevLargest, outputCasBytes));

		return true;
	}

	void CacheServer::ReleaseCacheEntryRefs(Bucket& bucket, const CacheEntry& entry, Vector<CasKey>& outZeroRefKeys, u32 validTableSize, const HashMap2<u32, u32>* oldToNewCasKeyOffset)
	{
		auto releaseOffset = [&](u32 casKeyOffset)
			{
				if (oldToNewCasKeyOffset)
					if (auto newOffset = oldToNewCasKeyOffset->Find(casKeyOffset))
						casKeyOffset = *newOffset;
				if (u64(casKeyOffset) + sizeof(CasKey) >= validTableSize) // corrupt offset; resolving it would read outside the table and no valid ref can exist for it
					return;
				CasKey casKey = GetNormalizedCasKey(bucket, casKeyOffset);
				if (m_storage.ReleaseCacheRef(casKey))
					outZeroRefKeys.push_back(casKey);
			};
		BinaryReader outputsReader(entry.outputCasKeyOffsets);
		while (outputsReader.GetLeft())
			releaseOffset(u32(outputsReader.Read7BitEncoded()));
		BinaryReader refsReader(entry.inputCasRefs);
		while (refsReader.GetLeft())
			releaseOffset(u32(refsReader.Read7BitEncoded()));
	}

	void CacheServer::QueueCasDrops(Vector<CasKey>& zeroRefKeys)
	{
		if (zeroRefKeys.empty())
			return;
		m_server.AddWork([this, keys = std::move(zeroRefKeys)](const WorkContext&)
			{
				for (auto& key : keys)
					m_storage.DropCasFileIfUnreferenced(key, TC("CasRefZero"));
			}, 1, TC("DropUnreferencedCas"));
		zeroRefKeys = {};
	}

	void CacheServer::AppendForceDeletedCas(const UnorderedSet<CasKey>& keys)
	{
		if (keys.empty())
			return;
		m_forceDeletedCasTotal += keys.size();
		SCOPED_FUTEX(m_forceDeletedCasLock, lock);
		m_forceDeletedCas.insert(m_forceDeletedCas.end(), keys.begin(), keys.end());
	}

	bool CacheServer::BucketNeedsMaintenance(Bucket& bucket, u64 nowFileTime, u64 forceDeletedCasSize)
	{
		// Maintenance must have something to do. The callers guarantee the bucket has zero active clients.
		// forceDeletedCasSize is passed in (callers read it once under m_forceDeletedCasLock) so the sweep
		// doesn't take the lock per bucket; a stale cursor read just delays that bucket one poll
		if (bucket.forceMaintenance) // Explicitly requested from web
			return true;
		if (m_bucketCasTableMaxSize && bucket.m_casKeyTable.GetSize() >= m_bucketCasTableMaxSize) // Overflowing; wants a compaction opportunity
		{
			// Rate limited: the overflow only clears if compaction shrinks the table below the max, and when it
			// can't (live data over the max, or clients hogging the bucket) an unconditional trigger re-queues a
			// no-op maintenance every sweep forever
			u64 lastMaintenance = bucket.lastMaintenanceTime;
			u64 secondsSinceMaintenance = lastMaintenance ? GetFileTimeAsSeconds(nowFileTime - (m_creationTime + lastMaintenance)) : ~0ull;
			if (secondsSinceMaintenance > m_bucketMaintenanceIntervalSeconds)
				return true;
		}
		if (bucket.forceDeletedCursor < forceDeletedCasSize) // Cas was force-deleted (eviction/bad cas); entries referencing it must be dropped so space can be reclaimed
			return true;
		if (bucket.addsSinceMaintenance) // Modified since last run; new entries need an expire/compact/save pass
			return true;
		if (bucket.needsSave) // Left dirty by a run that lacked exclusivity; wants a save opportunity. Self-clears on the first exclusive run; while clients camp on the bucket the sweep's interval check paces retries
			return true;
		if (m_expirationTimeSeconds && bucket.oldestUsedTime) // Oldest entry passed expiration; rate limited so an idle bucket isn't rescanned every poll
		{
			u64 lastMaintenance = bucket.lastMaintenanceTime;
			u64 secondsSinceMaintenance = lastMaintenance ? GetFileTimeAsSeconds(nowFileTime - (m_creationTime + lastMaintenance)) : ~0ull;
			if (secondsSinceMaintenance > m_bucketMaintenanceIntervalSeconds)
				if (GetFileTimeAsSeconds(nowFileTime - (m_creationTime + bucket.oldestUsedTime)) > m_expirationTimeSeconds)
					return true;
		}
		return false;
	}

	void CacheServer::QueueBucketMaintenance(Bucket& bucket, bool highPriority)
	{
		if (bucket.maintenanceQueued.exchange(true))
			return;
		m_server.AddWork([this, &bucket](const WorkContext&)
			{
				auto queuedGuard = MakeGuard([&]() { bucket.maintenanceQueued = false; });
				RunBucketMaintenance(bucket, true, false);
			}, 1, TC("BucketMaintenance"), ColorWork, highPriority ? WorkPriority_High : WorkPriority_Normal);
	}

	// Safe to run while clients are using the bucket: the delete pass takes the same per-cache-key locks as
	// fetch/store, so hot buckets that never reach zero clients still expire entries, consume force-deleted
	// broadcasts and release refs. Table compaction and save require exclusivity; they run only if the bucket
	// can be taken idle and otherwise wait for the next idle maintenance
	bool CacheServer::RunBucketMaintenance(Bucket& bucket, bool allowSave, bool forceAllSteps)
	{
		if (bucket.isRunningMaintenance.exchange(true))
			return true;
		bool wasForced = bucket.forceMaintenance.exchange(false);
		++m_bucketsInMaintenance;
		auto runningGuard = MakeGuard([&]() { bucket.isRunningMaintenance = false; --m_bucketsInMaintenance; });

		// Claim the bucket exclusively up front when it is idle - this is the zero-clients-compact guarantee.
		// Deciding only at the end of the delete pass loses the race against reconnecting clients every time on
		// a hot bucket, and compaction never runs. Clients arriving during the run wait in RegisterBucketUse
		bool exclusive = bucket.activeUseLock.TryEnter();
		if (exclusive && bucket.activeUseCount != 0)
		{
			bucket.activeUseLock.Leave();
			exclusive = false;
		}
		auto exclusiveGuard = MakeGuard([&]() { if (exclusive) bucket.activeUseLock.Leave(); });

		u64 startTime = GetTime();

		u32 addsSinceMaintenance = bucket.addsSinceMaintenance;
		bucket.addsSinceMaintenance = 0;
		u32 overwrittenSinceMaintenance = bucket.overwrittenSinceMaintenance;
		bucket.overwrittenSinceMaintenance = 0;
		u64 storedCasBytesSinceMaintenance = bucket.storedCasBytesSinceMaintenance.exchange(0); // zero when adds are zero, so safe to reset before the early-out

		// Consume cas keys force-deleted (capacity eviction / bad cas) since this bucket's last maintenance
		Vector<CasKey> pendingDeletedCas;
		{
			SCOPED_FUTEX(m_forceDeletedCasLock, lock);
			pendingDeletedCas.insert(pendingDeletedCas.end(), m_forceDeletedCas.begin() + bucket.forceDeletedCursor, m_forceDeletedCas.end());
			bucket.forceDeletedCursor = m_forceDeletedCas.size();
		}

		// Keep only keys whose cas is actually gone (a re-stored cas is valid again since content-addressed),
		// then probe (one hash lookup per key) whether any key maps into this bucket at all. During eviction
		// every wave pokes every bucket but most keys don't map into most buckets
		bool foundDeletedCasKey = false;
		{
			u64 kept = 0;
			for (auto& cas : pendingDeletedCas)
			{
				if (m_storage.CasEntryExists(cas))
					continue;
				pendingDeletedCas[kept++] = cas;
				if (!foundDeletedCasKey)
					bucket.m_casKeyTable.TraverseOffsets(cas, [&](u32) { foundDeletedCasKey = true; });
			}
			pendingDeletedCas.resize(kept);
		}

		u64 now = GetSystemTimeAsFileTime();

		// Nothing to do? Return before allocating the maintenance context - no scan, no history row, no last-maintenance stamp
		u64 idleLastUseTimeLimit = 0;
		if (m_expirationTimeSeconds)
		{
			u64 secondsSinceCreation = GetFileTimeAsSeconds(now - m_creationTime);
			if (secondsSinceCreation > m_expirationTimeSeconds)
				idleLastUseTimeLimit = GetSecondsAsFileTime(secondsSinceCreation - m_expirationTimeSeconds);
		}
		if (!wasForced && !forceAllSteps && !foundDeletedCasKey && bucket.offsetsScrubbed
			&& !addsSinceMaintenance && !overwrittenSinceMaintenance && !bucket.hasDeletedEntries && (!allowSave || !bucket.needsSave)
			&& (!idleLastUseTimeLimit || (bucket.oldestUsedTime && bucket.oldestUsedTime >= idleLastUseTimeLimit))
			&& (!m_bucketCasTableMaxSize || bucket.m_casKeyTable.GetSize() < m_bucketCasTableMaxSize))
			return true;

		m_lastMaintenance = startTime;

		u32 workerCountToUse = GetMaintenanceWorkerCount();

		Atomic<u64> deleteEntryCount = 0;
		Atomic<u64> expiredEntryCount = 0;
		Atomic<u64> squeezedEntryCount = 0;
		Atomic<u64> overflowedEntryCount = 0;
		Atomic<u64> missingOutputEntryCount = 0;
		Atomic<u64> strippedInputRefCount = 0;
		Atomic<u64> corruptEntryCount = 0;
		Atomic<u64> deletedCasCount = 0;

		Atomic<u64> activeDropCount = 0;
		auto dropCasGuard = MakeGuard([&]() { while (activeDropCount != 0) Sleep(1); });

		UBA_ASSERT(!bucket.m_maintenanceContext);
		auto& context = *(bucket.m_maintenanceContext = new Bucket::MaintenanceContext(TC("MaintenanceContext")));
		auto deleteContext = MakeGuard([&]() { delete bucket.m_maintenanceContext; bucket.m_maintenanceContext = nullptr; });
		if (!context.memoryBlock.Init(m_maintenanceReserveSize, nullptr, true)) // Try to use large blocks
			context.memoryBlock.Init(m_maintenanceReserveSize, nullptr, false);

		// Bit table with the caskey offsets that resolve to force-deleted cas keys (pendingDeletedCas already filtered above)
		foundDeletedCasKey = false;
		u32 deletedOffsetsCapacity = bucket.m_casKeyTable.GetSize(); // entries stored while the pass runs can reference offsets past this; those are never force-deleted
		context.deletedOffsets.Init(context.memoryBlock, deletedOffsetsCapacity, TC("DeletedOffsets"));
		for (auto& cas : pendingDeletedCas)
			bucket.m_casKeyTable.TraverseOffsets(cas, [&](u32 casKeyOffset) // There can be multiple offsets since caskey can be the same but path different
				{
					if (casKeyOffset >= deletedOffsetsCapacity) // appended by a concurrent store; refers to live re-stored cas
						return;
					foundDeletedCasKey = true;
					context.deletedOffsets.Set(casKeyOffset);
				});

		Futex zeroRefKeysLock;
		Vector<CasKey> zeroRefKeys;

		auto queueDrops = [&]()
			{
				if (zeroRefKeys.empty())
					return;
				deletedCasCount += zeroRefKeys.size();
				activeDropCount += zeroRefKeys.size();
				m_server.AddWork([this, &activeDropCount, k = std::move(zeroRefKeys)](const WorkContext&)
					{
						for (auto& key : k)
							m_storage.DropCasFileIfUnreferenced(key, TC("BucketMaintenance"));
						activeDropCount -= k.size();
					}, 1, TC("DropCasKeysBatch"));
				zeroRefKeys = {};
			};

		u64 bucketOldest = 0;
		u32 deleteIteration = 0;

		struct EntryListRef { CasKey key; CacheEntries* entries; };
		Vector<EntryListRef> entryLists;

		while (true)
		{
			auto& deletedOffsets = context.deletedOffsets;

			// Snapshot the lookups so the delete pass can run while stores insert new cache keys.
			// CacheEntries nodes are stable in the map and only erased further down in this function
			entryLists.clear();
			{
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lookupLock);
				entryLists.reserve(bucket.m_cacheEntryLookup.size());
				for (auto& kv : bucket.m_cacheEntryLookup)
					entryLists.push_back({kv.first, &kv.second});
			}

			// Tighten expiration when the caskey table is overflowing with LIVE data so this pass frees table space
			// (recomputed each iteration from updated oldestUsedTime). Two gates keep entries safe:
			// - lastCompactedCasKeyTableSize, not raw size: raw counts dead offsets that compaction alone removes,
			//   and sacrificing entries for those turned a hot bucket into a 3d->4s expiration death ratchet
			// - exclusive: without compaction following in the same run the table cannot shrink, so tightening
			//   would delete entries and buy nothing
			u64 bucketExpirationTimeSeconds = m_expirationTimeSeconds;
			u64 lastUseTimeLimit = 0; // Relative to creation of cache database
			if (exclusive && m_bucketCasTableMaxSize && bucket.oldestUsedTime && bucket.lastCompactedCasKeyTableSize >= m_bucketCasTableMaxSize)
			{
				u64 longestUnusedSeconds = GetFileTimeAsSeconds(now - m_creationTime - bucket.oldestUsedTime);
				bucketExpirationTimeSeconds = Min(longestUnusedSeconds, bucketExpirationTimeSeconds);
				bucketExpirationTimeSeconds -= bucketExpirationTimeSeconds/10; // proportional step; a flat -1h was negligible against 60h of retention but a third of a 3h working set
				m_logger.Detail(TC("    Set temporary expiration time for bucket %u to %s to reduce cas table size"), bucket.index, TimeToText(MsToTime(bucketExpirationTimeSeconds*1000), true).str);
			}
			bucket.lastExpirationSeconds = bucketExpirationTimeSeconds; // shown on web page to spot buckets forced below configured expiration
			if (bucketExpirationTimeSeconds)
			{
				u64 secondsSinceCreation = GetFileTimeAsSeconds(now - m_creationTime);
				if (secondsSinceCreation > bucketExpirationTimeSeconds)
					lastUseTimeLimit = GetSecondsAsFileTime(secondsSinceCreation - bucketExpirationTimeSeconds);
			}
			u64 configuredLastUseTimeLimit = lastUseTimeLimit; // differs only while squeezing; entries deleted above it are squeeze sacrifices
			if (bucketExpirationTimeSeconds != m_expirationTimeSeconds)
			{
				configuredLastUseTimeLimit = 0;
				u64 secondsSinceCreation = GetFileTimeAsSeconds(now - m_creationTime);
				if (m_expirationTimeSeconds && secondsSinceCreation > m_expirationTimeSeconds)
					configuredLastUseTimeLimit = GetSecondsAsFileTime(secondsSinceCreation - m_expirationTimeSeconds);
			}

			Futex bucketLock;
			Vector<CasKey> keysToErase;
			bucketOldest = 0;
			bucket.oldestUsedTime = 0;
			bucket.totalEntryCount = 0;
			bucket.totalEntrySize = 0;

			m_server.ParallelFor<100>(workerCountToUse, entryLists, [&, localZeroRefKeys = Vector<CasKey>(), keptOffsets = Vector<u32>(), knownTableSize = deletedOffsetsCapacity, pathOffsetsScrubbed = bool(bucket.offsetsScrubbed)](const WorkContext&, auto& li) mutable
			{
				UBA_TRACK_WORK_SCOPE("TraverseEntry");

				// Offsets must resolve inside the caskey table. Concurrent stores append past the size captured at
				// pass start, so re-read the current size once before declaring an offset corrupt
				StringBuffer<MaxPath> pathScratch;
				CasKey keyScratch;
				auto validOffset = [&](u64 offset)
					{
						if (offset + 1 + sizeof(CasKey) > knownTableSize)
						{
							knownTableSize = bucket.m_casKeyTable.GetSize();
							if (offset + 1 + sizeof(CasKey) > knownTableSize)
								return false;
						}
						// In-range is not enough - a misaligned (mid-entry) offset still fits inside the table
						// but decodes garbage. Only pay for resolving it once per bucket per boot
						// (bucket.offsetsScrubbed) - the write path that produced this class of corruption is
						// fixed, so anything written after boot is trusted; only pre-existing persisted entries
						// need the expensive check
						if (pathOffsetsScrubbed)
							return true;
						pathScratch.Clear();
						return bucket.m_casKeyTable.GetPathAndKey(pathScratch, keyScratch, bucket.m_pathTable, offset);
					};

				CacheEntries& entries = *li->entries;
				SCOPED_WRITE_LOCK(entries.lock, entriesLock); // same lock as fetch/store; keeps the pass safe on buckets in active use

				// Entries with offsets outside the tables were written by historical bugs (compaction while a store was
				// in flight); they make clients spin forever fetching table data the server can never provide. Shared
				// offsets are validated once; entries whose ranges point into corrupt shared data are dropped below
				u64 sharedSize = entries.sharedInputCasKeyOffsets.size();
				bool sharedCorrupt = false;
				{
					BinaryReader sharedReader(entries.sharedInputCasKeyOffsets);
					u64 offset;
					while (sharedReader.GetLeft())
						if (!sharedReader.TryRead7BitEncoded(offset) || !validOffset(offset))
						{
							sharedCorrupt = true;
							break;
						}
				}
				auto entryOffsetsValid = [&](const CacheEntry& entry)
					{
						BinaryReader rangesReader(entry.sharedInputCasKeyOffsetRanges);
						u64 begin, end;
						u64 previousEnd = 0;
						while (rangesReader.GetLeft())
						{
							if (!rangesReader.TryRead7BitEncoded(begin) || !rangesReader.TryRead7BitEncoded(end) || begin < previousEnd || begin > end || end > sharedSize)
								return false;
							previousEnd = end;
						}
						for (const Vector<u8>* offsets : { &entry.extraInputCasKeyOffsets, &entry.outputCasKeyOffsets, &entry.inputCasRefs })
						{
							BinaryReader r(*offsets);
							u64 offset;
							while (r.GetLeft())
								if (!r.TryRead7BitEncoded(offset) || !validOffset(offset))
									return false;
						}
						return true;
					};

				// There is currently no idea keeping more than 256kb worth of entries per lookup key (because that is what fetch max returns).. so let's wipe out
				// all the entries that overflow that number
				u64 entriesSize = entries.GetSharedSize();
				u64 capacityLeft = SendMaxSize - 32 - entriesSize;

				u64 entriesOldestUsed = 0;
				u64 entriesNewestUsed = 0;
				u64 entriesOldest = 0;

				localZeroRefKeys.clear();

				for (auto i=entries.entries.begin(), e=entries.entries.end(); i!=e;)
				{
					auto& entry = *i;
					bool deleteEntry = false;
					u64 neededSize = entries.GetEntrySize(entry, CacheNetworkVersion, false);

					// Drop entries with offsets outside the tables (see comment above); checked first so the
					// bounded release below is used instead of resolving garbage offsets
					if (sharedCorrupt || !entryOffsetsValid(entry))
					{
						deleteEntry = true;
						++corruptEntryCount;
					}

					// Check if this entry is outside capacity of network message
					if (!deleteEntry && neededSize > capacityLeft)
					{
						deleteEntry = true;
						capacityLeft = 0;
						++overflowedEntryCount;
					}

					// Check if entry has expired
					if (!deleteEntry && entry.creationTime < lastUseTimeLimit && entry.lastUsedTime < lastUseTimeLimit)
					{
						deleteEntry = true;
						++expiredEntryCount;
						if (entry.creationTime >= configuredLastUseTimeLimit || entry.lastUsedTime >= configuredLastUseTimeLimit)
							++squeezedEntryCount; // would have survived configured expiration; sacrificed to shrink the caskey table
					}

					// Check outputs against force-deleted cas (only case where a referenced cas can disappear)
					if (foundDeletedCasKey && !deleteEntry)
					{
						BinaryReader outputsReader(entry.outputCasKeyOffsets);
						while (outputsReader.GetLeft())
						{
							u32 casKeyOffset = u32(outputsReader.Read7BitEncoded());
							if (casKeyOffset >= deletedOffsetsCapacity || !deletedOffsets.IsSet(casKeyOffset))
								continue;
							deleteEntry = true;
							++missingOutputEntryCount;
							break;
						}
						if (!deleteEntry)
						{
							// Inputs are only hashes used for matching, so the entry stays valid when an input's cas is
							// force-deleted. Strip the recorded ref so releases stay symmetric and the cas can be deleted
							BinaryReader refsReader(entry.inputCasRefs);
							keptOffsets.clear();
							u64 keptRefsSize = 0;
							bool strippedRef = false;
							while (refsReader.GetLeft())
							{
								u32 casKeyOffset = u32(refsReader.Read7BitEncoded());
								if (casKeyOffset < deletedOffsetsCapacity && deletedOffsets.IsSet(casKeyOffset))
								{
									strippedRef = true;
									++strippedInputRefCount;
									CasKey casKey = GetNormalizedCasKey(bucket, casKeyOffset);
									if (m_storage.ReleaseCacheRef(casKey))
										localZeroRefKeys.push_back(casKey);
									continue;
								}
								keptOffsets.push_back(casKeyOffset);
								keptRefsSize += Get7BitEncodedCount(casKeyOffset);
							}
							if (strippedRef)
							{
								entry.inputCasRefs.resize(keptRefsSize);
								BinaryWriter keptWriter(entry.inputCasRefs.data(), 0, keptRefsSize);
								for (u32 casKeyOffset : keptOffsets)
									keptWriter.Write7BitEncoded(casKeyOffset);
								bucket.needsSave = true;
							}
						}
					}

					if (deleteEntry)
					{
						ReleaseCacheEntryRefs(bucket, entry, localZeroRefKeys, knownTableSize); // all valid offsets are below knownTableSize; corrupt ones must not be resolved
						if (i->id == entries.primaryId)
							entries.primaryId = ~0u;
						bucket.hasDeletedEntries = true;
						++deleteEntryCount;
						i = entries.entries.erase(i);
						e = entries.entries.end();
						continue;
					}

					entriesSize += neededSize;
					capacityLeft -= neededSize;

					u64 lastUsedTime = entry.lastUsedTime;
					if (!lastUsedTime)
						lastUsedTime = entry.creationTime;
					if (!entriesOldestUsed || lastUsedTime < entriesOldestUsed)
						entriesOldestUsed = lastUsedTime;
					if (lastUsedTime > entriesNewestUsed)
						entriesNewestUsed = lastUsedTime;
					if (!entriesOldest || entry.creationTime < entriesOldest)
						entriesOldest = entry.creationTime;

					++i;
				}

				{
					SCOPED_FUTEX(bucketLock, lock2);
					if (entriesOldestUsed && (!bucket.oldestUsedTime || entriesOldestUsed < bucket.oldestUsedTime))
						bucket.oldestUsedTime = entriesOldestUsed;
					if (entriesNewestUsed > bucket.lastUsedTime) // lastUsedTime is not persisted; self-heal from entry times so web page shows real last use after restart
						bucket.lastUsedTime = entriesNewestUsed;
					if (entriesOldest && (!bucketOldest || entriesOldest < bucketOldest))
						bucketOldest = entriesOldest;

					if (entries.entries.empty())
						keysToErase.push_back(li->key);
					else
					{
						bucket.totalEntrySize += entriesSize;
						bucket.totalEntryCount += entries.entries.size();
					}
				}

				if (!localZeroRefKeys.empty())
				{
					SCOPED_FUTEX(zeroRefKeysLock, lock3);
					zeroRefKeys.insert(zeroRefKeys.end(), localZeroRefKeys.begin(), localZeroRefKeys.end());
				}
			}, TCV("ParallelForEntries1"), WorkPriority_High);

			queueDrops();

			// Compaction, save and erasing emptied lookup nodes need the bucket exclusively. A bucket in use skips
			// them; entries are already deleted and refs released, the rest happens on the next maintenance that
			// catches the bucket idle. Note lookup nodes MUST NOT be erased while clients are attached - a client
			// with a deferred store (content still uploading) publishes into the CacheEntries it stored against,
			// and recreating the node would leave its shared input offsets dangling
			if (!exclusive)
			{
				exclusive = bucket.activeUseLock.TryEnter();
				if (exclusive && bucket.activeUseCount != 0)
				{
					bucket.activeUseLock.Leave();
					exclusive = false;
				}
			}
			if (!exclusive)
			{
				bool wantsExclusive = bucket.needsSave || (m_bucketCasTableMaxSize && bucket.m_casKeyTable.GetSize() >= m_bucketCasTableMaxSize);
				if (!wantsExclusive)
					bucket.fullMaintenanceWantedSince = 0; // demand satisfied elsewhere (e.g. whole-server full maintenance)
				else if (!bucket.fullMaintenanceWantedSince)
					bucket.fullMaintenanceWantedSince = GetSystemTimeAsFileTime() - m_creationTime;
				break;
			}

			#if UBA_DEBUG
			{
				// Exclusive implies zero registered clients, and a deferred store keeps its client registered until
				// published or disconnected. A deferred entry seen here means the registration invariant broke and
				// compaction below would leave the entry's offsets pointing into the pre-compaction tables
				SCOPED_FUTEX(m_connectionsLock, connectionsLock);
				for (auto& kv : m_connections)
				{
					auto findIt = kv.second.storeBuckets.find(bucket.m_id);
					if (findIt == kv.second.storeBuckets.end())
						continue;
					SCOPED_FUTEX(findIt->second.deferredCacheEntryLookupLock, deferredLock);
					UBA_ASSERTF(findIt->second.deferredCacheEntryLookup.empty(), TC("Bucket %u went exclusive while client %u has %llu deferred store(s) pending"), bucket.index, kv.first, u64(findIt->second.deferredCacheEntryLookup.size()));
				}
			}
			#endif

			if (!keysToErase.empty())
			{
				SCOPED_WRITE_LOCK(bucket.m_cacheEntryLookupLock, lookupLock);
				for (auto& key : keysToErase)
				{
					auto findIt = bucket.m_cacheEntryLookup.find(key);
					if (findIt != bucket.m_cacheEntryLookup.end() && findIt->second.entries.empty())
						bucket.m_cacheEntryLookup.erase(findIt);
				}
			}

			// Compact path table and caskey table (same algorithm as the old global maintenance)
			if (bucket.hasDeletedEntries || forceAllSteps)
			{
				bucket.hasDeletedEntries = false;

				MemoryBlock& memoryBlock = context.memoryBlock;

				BitArray usedCasKeyOffsets;
				usedCasKeyOffsets.Init(memoryBlock, bucket.m_casKeyTable.GetSize(), TC("UsedCasKeyOffsets"));

				u64 collectUsedCasKeysStart = GetTime();

				// Collect all caskeys that are used by cache entries.
				u32 casKeyTableSize = bucket.m_casKeyTable.GetSize();
				u64 corruptCasKeyOffsets = 0;
				for (auto& kv2 : bucket.m_cacheEntryLookup)
				{
					auto collectUsedCasKeyOffsets = [&](const Vector<u8>& offsets)
						{
							BinaryReader reader2(offsets);
							while (reader2.GetLeft())
							{
								u32 offset = u32(reader2.Read7BitEncoded());
								if (offset + 1 + sizeof(CasKey) > casKeyTableSize) // corrupt persisted offset; Set outside the BitArray is a wild write
								{
									++corruptCasKeyOffsets;
									continue;
								}
								usedCasKeyOffsets.Set(offset);
							}
						};

					collectUsedCasKeyOffsets(kv2.second.sharedInputCasKeyOffsets);
					for (auto& entry : kv2.second.entries)
					{
						collectUsedCasKeyOffsets(entry.extraInputCasKeyOffsets);
						collectUsedCasKeyOffsets(entry.outputCasKeyOffsets);
						collectUsedCasKeyOffsets(entry.inputCasRefs); // subset of shared/extra by construction, but collect them so a ref'ed caskey can never be dropped from the table
					}
				}
				if (corruptCasKeyOffsets)
					m_logger.Warning(TC("Bucket %u compaction found %llu corrupt caskey offsets in cache entries"), bucket.index, (unsigned long long)corruptCasKeyOffsets);
				u64 usedCasKeyOffsetsCount = usedCasKeyOffsets.CountSetBits();

				m_logger.Detail(TC("    Bucket %u Collected %s used caskeys. (%s)"), bucket.index, CountToText(usedCasKeyOffsetsCount).str, TimeToText(GetTime() - collectUsedCasKeysStart).str);

				u64 recreatePathTableStart = GetTime();

				// Traverse all caskeys in caskey table and figure out which ones we can delete
				u32 oldPathTableSize = bucket.m_pathTable.GetSize();
				BitArray usedPathOffsets;
				usedPathOffsets.Init(memoryBlock, oldPathTableSize, TC("UsedPathOffsets"));

				u64 corruptPathOffsets = 0;
				BinaryReader casKeyTableReader(bucket.m_casKeyTable.GetMemory(), 0, bucket.m_casKeyTable.GetSize());
				usedCasKeyOffsets.Traverse([&](u32 casKeyOffset)
					{
						casKeyTableReader.SetPosition(casKeyOffset);
						u32 pathOffset = u32(casKeyTableReader.Read7BitEncoded());
						if (pathOffset >= oldPathTableSize) // in-range but misaligned caskey offset decodes garbage; Set outside the BitArray is a wild write
						{
							++corruptPathOffsets;
							return;
						}
						usedPathOffsets.Set(pathOffset);
					});
				if (corruptPathOffsets)
					m_logger.Warning(TC("Bucket %u compaction found %llu misaligned caskey offsets (path offset outside table)"), bucket.index, (unsigned long long)corruptPathOffsets);

				// Build new path table based on used offsets
				HashMap2<u32, u32> oldToNewPathOffset;
				auto& pathTable = bucket.m_pathTable;
				u32 oldSize = pathTable.GetSize();
				{
					u64 pathReserveCount = pathTable.GetPathCount() + 1000; // Add extra reservation space for growth
					u64 segmentReserveCount = pathTable.GetSegmentCount() + 1000;  // Add extra reservation space for growth
					CompactPathTable newPathTable(pathTable.GetCaseInsensitive(), pathReserveCount, segmentReserveCount, pathTable.GetVersion());
					newPathTable.AddCommonStringSegments();

					oldToNewPathOffset.Init(memoryBlock, usedPathOffsets.CountSetBits(), TC("OldToNewPathOffset"));

					CompactPathTable::AddContext context2 { pathTable };
					usedPathOffsets.Traverse([&](u32 pathOffset)
					{
						u32 newPathOffset = newPathTable.AddNoLock(context2, pathOffset);
						if (pathOffset != newPathOffset)
							oldToNewPathOffset.Insert(pathOffset) = newPathOffset;
					});
					pathTable.Swap(newPathTable);
				}
				m_logger.Detail(TC("    Bucket %u Recreated path table. %s -> %s (%s)"), bucket.index, BytesToText(oldSize).str, BytesToText(pathTable.GetSize()).str, TimeToText(GetTime() - recreatePathTableStart).str);

				// Build new caskey table based on used offsets
				u64 recreateCasKeyTableStart = GetTime();
				HashMap2<u32, u32> oldToNewCasKeyOffset;
				auto& casKeyTable = bucket.m_casKeyTable;
				oldSize = casKeyTable.GetSize();
				{
					oldToNewCasKeyOffset.Init(memoryBlock, usedCasKeyOffsetsCount, TC("OldToNewCasKeyOffset"));
					CompactCasKeyTable newCasKeyTable(usedCasKeyOffsetsCount + Min(usedCasKeyOffsetsCount/2, 10'000ull)); // Add extra reservation space for growth
					BinaryReader reader2(casKeyTable.GetMemory(), 0, oldSize);
					usedCasKeyOffsets.Traverse([&](u32 casKeyOffset)
					{
						reader2.SetPosition(casKeyOffset);
						u32 oldPathOffset = u32(reader2.Read7BitEncoded());
						CasKey casKey = reader2.ReadCasKey();
						u32 newPathOffset = oldPathOffset;
						if (oldPathOffset >= oldPathTableSize) // matching misaligned offset skipped above; root offset keeps the new table memory-safe until the scrub drops the entry
							newPathOffset = 0;
						else if (auto value = oldToNewPathOffset.Find(oldPathOffset))
							newPathOffset = *value;
						u32 newCasKeyOffset = newCasKeyTable.AddNoLock(casKey, newPathOffset);
						if (casKeyOffset != newCasKeyOffset)
							oldToNewCasKeyOffset.Insert(casKeyOffset) = newCasKeyOffset;
					});
					casKeyTable.Swap(newCasKeyTable);
				}
				bucket.lastCompactedCasKeyTableSize = bucket.m_casKeyTable.GetSize();
				m_logger.Detail(TC("    Bucket %u Recreated caskey table. %s -> %s (%s)"), bucket.index, BytesToText(oldSize).str, BytesToText(bucket.m_casKeyTable.GetSize()).str, TimeToText(GetTime() - recreateCasKeyTableStart).str);

				if (oldToNewCasKeyOffset.Size() > 0)
				{
					// Update all casKeyOffsets (including inputCasRefs)
					u64 updateEntriesStart = GetTime();
					Atomic<u64> corruptDuringUpdate = 0;
					m_server.ParallelFor<100>(workerCountToUse, bucket.m_cacheEntryLookup, [&, temp = Vector<u32>(), temp2 = Vector<u8>(), temp3 = Vector<u8>(), localZeroRefKeys = Vector<CasKey>()](const WorkContext&, auto& it) mutable
						{
							it->second.UpdateEntries(m_logger, oldToNewCasKeyOffset, temp, temp2, temp3, [&](const CacheEntry& corruptEntry)
								{
									ReleaseCacheEntryRefs(bucket, corruptEntry, localZeroRefKeys, bucket.m_casKeyTable.GetSize(), &oldToNewCasKeyOffset);
									++deleteEntryCount;
									++corruptEntryCount;
									++corruptDuringUpdate;
									bucket.hasDeletedEntries = true;
								});
							QueueCasDrops(localZeroRefKeys);
						}, TCV("ParallelForEntries2"));
					u64 removed = corruptDuringUpdate.load();
					bucket.totalEntryCount -= Min(bucket.totalEntryCount, removed);
					m_logger.Detail(TC("    Bucket %u Updated cache entries with new tables (%s)"), bucket.index, TimeToText(GetTime() - updateEntriesStart).str);
				}

				bucket.needsSave = true;
			}

			foundDeletedCasKey = false; // Force-deleted keys are fully handled in the first iteration; further iterations only expire

			if (!m_bucketCasTableMaxSize || bucket.m_casKeyTable.GetSize() < m_bucketCasTableMaxSize)
				break;

			if (!bucket.oldestUsedTime || ++deleteIteration >= 4)
			{
				m_bucketIsOverflowing = true; // Give up; all entries recently used or expiry can't shrink table further
				break;
			}

			// Still overflowing; reset scratch memory and run another pass with tighter expiration
			context.memoryBlock.Deinit();
			if (!context.memoryBlock.Init(m_maintenanceReserveSize, nullptr, true))
				context.memoryBlock.Init(m_maintenanceReserveSize, nullptr, false);
		}

		bucket.offsetsScrubbed = true;

		if (exclusive && allowSave && bucket.needsSave)
		{
			if (bucket.m_cacheEntryLookup.empty())
				bucket.needsSave = false; // nothing to persist counts as saved, or the needsSave maintenance trigger requeues forever
			else
			{
				Vector<u8> temp;
				if (SaveBucket(bucket, temp))
					bucket.needsSave = false;
			}
		}

		// Make sure all queued cas drops are done before finishing
		dropCasGuard.Execute();

		m_totalEntryCount -= Min(m_totalEntryCount.load(), deleteEntryCount.load());

		bucket.lastMaintenanceTime = GetSystemTimeAsFileTime() - m_creationTime;
		if (expiredEntryCount)
			bucket.lastAgeDeleteTime = bucket.lastMaintenanceTime.load();
		if (exclusive)
		{
			bucket.lastFullMaintenanceTime = bucket.lastMaintenanceTime.load();
			bucket.fullMaintenanceWantedSince = 0;
			if (squeezedEntryCount)
			{
				bucket.lastSqueezeTime = bucket.lastMaintenanceTime.load();
				bucket.lastSqueezeCount = squeezedEntryCount.load();
			}
		}

		u64 duration = GetTime() - startTime;
		m_longestMaintenance = Max(m_longestMaintenance.load(), duration);

		if (u64 stripped = strippedInputRefCount.load())
			m_logger.Detail(TC("    Bucket %u stripped %s input cas refs pointing at force-deleted cas"), bucket.index, CountToText(stripped).str);

		if (u64 corrupt = corruptEntryCount.load())
			m_logger.Warning(TC("    Bucket %u deleted %s cache entries with offsets outside the tables (written by historical bugs; caused clients to spin fetching table data)"), bucket.index, CountToText(corrupt).str);

		u64 longestUnused = bucket.oldestUsedTime ? GetFileTimeAsTime(now - (m_creationTime + bucket.oldestUsedTime)) : 0;
		u64 oldestTime = bucketOldest ? GetFileTimeAsTime(now - (m_creationTime + bucketOldest)) : 0;

		m_logger.Info(TC("    Bucket %u maintenance done (%s). CacheEntries: %s (%s) PathTable: %s CasTable: %s LongestUnused: %s DeletedEntries: %s DeletedCas: %s"),
			bucket.index, TimeToText(duration).str, CountToText(bucket.totalEntryCount).str, BytesToText(bucket.totalEntrySize).str, BytesToText(bucket.m_pathTable.GetSize()).str,
			BytesToText(bucket.m_casKeyTable.GetSize()).str, TimeToText(longestUnused, true).str, CountToText(deleteEntryCount.load()).str, CountToText(deletedCasCount.load()).str);

		{
			SCOPED_READ_LOCK(m_storage.m_casLookupLock, lookupLock);
			u64 casCount = m_storage.m_casLookup.size();
			lookupLock.Leave();
			SCOPED_FUTEX(m_storage.m_accessLock, accessLock);
			u64 casTotalBytes = m_storage.m_casTotalBytes;
			accessLock.Leave();

			MaintenanceEntry entry;
			entry.startTime = startTime;
			entry.durationMs = TimeToMs(duration);
			entry.bucketId = bucket.m_id;
			entry.bucketIndex = bucket.index;
			entry.entriesAdded = addsSinceMaintenance;
			entry.overwrittenCount = overwrittenSinceMaintenance;
			entry.addedCasBytes = storedCasBytesSinceMaintenance;
			entry.deletedCasCount = deletedCasCount.load();
			entry.deletedEntryCount = deleteEntryCount.load();
			entry.expiredEntryCount = expiredEntryCount.load();
			entry.corruptEntryCount = corruptEntryCount.load();
			entry.casCount = casCount;
			entry.casTotalBytes = casTotalBytes;
			entry.totalEntryCount = bucket.totalEntryCount;
			entry.oldestEntryMs = TimeToMs(oldestTime);
			entry.longestUnusedMs = TimeToMs(longestUnused);
			SCOPED_FUTEX(m_maintenanceHistoryLock, historyLock);
			entry.id = ++m_maintenanceHistoryIdCounter;
			m_maintenanceHistory.insert(m_maintenanceHistory.begin(), entry);
			if (m_maintenanceHistory.size() > MaxMaintenanceHistory)
				m_maintenanceHistory.resize(MaxMaintenanceHistory);
		}

		return true;
	}

	bool CacheServer::RunMaintenance(bool force, bool allowSave, const Function<bool()>& shouldExit)
	{
		if (m_forceMaintenance)
		{
			force = true;
			m_forceMaintenance = false;
		}

		u64 now = GetTime();
		u64 nowFileTime = GetSystemTimeAsFileTime();

		// Sample network throughput peaks (service loop calls this roughly once a second)
		{
			u64 sentBytes = m_server.GetTotalSentBytes();
			u64 recvBytes = m_server.GetTotalRecvBytes();
			u64 elapsedMs = m_lastRateSampleTime ? TimeToMs(now - m_lastRateSampleTime) : 0;
			if (elapsedMs >= 500 && sentBytes >= m_lastRateSentBytes && recvBytes >= m_lastRateRecvBytes)
			{
				m_peakSendBytesPerSecond = Max(m_peakSendBytesPerSecond.load(), (sentBytes - m_lastRateSentBytes)*1000/elapsedMs);
				m_peakRecvBytesPerSecond = Max(m_peakRecvBytesPerSecond.load(), (recvBytes - m_lastRateRecvBytes)*1000/elapsedMs);
			}
			if (!elapsedMs || elapsedMs >= 500 || sentBytes < m_lastRateSentBytes) // also resync after ResetTotalStats
			{
				m_lastRateSampleTime = now;
				m_lastRateSentBytes = sentBytes;
				m_lastRateRecvBytes = recvBytes;
			}
		}

		// Runtime overflow evictions (DeleteOldestCasEntries) publish keys into m_trackedDeletes; broadcast them to buckets
		{
			UnorderedSet<CasKey> trackedDeletes;
			{
				SCOPED_FUTEX(m_storage.m_accessLock, accessLock);
				trackedDeletes.swap(m_trackedDeletes);
			}
			AppendForceDeletedCas(trackedDeletes);
		}

		// Capacity/disk eviction. Unreferenced cas can be dropped directly; referenced cas is broadcast so buckets
		// drop their entries and release the refs - the file is then deleted when the count reaches zero. Any refs
		// remaining after entries are gone are in-flight transfers; those drain and the key is retried next pass
		{
			u64 bytesToEvict = 0;
			u64 casTotalBytes = m_storage.GetStorageUsed();
			if (u64 casCapacityBytes = m_storage.GetStorageCapacity())
				if (casTotalBytes > casCapacityBytes)
					bytesToEvict = casTotalBytes - casCapacityBytes;

			if (m_lowDiskEvictionLimit)
			{
				u64 diskFreeBytes = GetDiskFreeBytes(m_rootDir.data);
				if (diskFreeBytes && diskFreeBytes < m_lowDiskEvictionLimit) // disk can run out while cas is under capacity; evict down to the limit
					bytesToEvict = Max(bytesToEvict, Min(m_lowDiskEvictionLimit - diskFreeBytes, casTotalBytes));
			}

			if (bytesToEvict && now > m_nextEvictionTime)
			{
				m_nextEvictionTime = now + MsToTime(10*1000); // wave cadence; every wave pokes every bucket so don't evict every poll

				// Files are deleted immediately (also for entry-referenced cas - the refs orphan and release as no-ops),
				// so capacity is enforced even while the referencing buckets are busy. The broadcast only drives the
				// entry cleanup at each bucket's next maintenance. Deleted entries leave the lru so no key repeats;
				// only candidates with a live transfer are skipped and retried next poll
				Vector<CasKey> candidates;
				m_storage.CollectOldestCasEntries(candidates, bytesToEvict);
				UnorderedSet<CasKey> entryReferenced;
				u64 unreferencedCount = 0;
				u64 busyCount = 0;
				for (auto& key : candidates)
				{
					if (m_storage.DropCasFileIfUnreferenced(key, TC("CapacityEviction")))
						++unreferencedCount;
					else if (m_storage.DropCasFileEvictReferenced(key, TC("CapacityEviction")))
						entryReferenced.insert(key);
					else
						++busyCount;
				}
				if (!candidates.empty())
					m_logger.Detail(TC("  Evicting %s of cas: %llu unreferenced, %llu entry-referenced (entries cleaned up by buckets), %llu skipped (live transfer)"), BytesToText(bytesToEvict).str, unreferencedCount, u64(entryReferenced.size()), busyCount);
				AppendForceDeletedCas(entryReferenced);
			}
		}

		// Garbage collect cas files no cache entry references (e.g. uploads whose entry was never published)
		if (now > m_nextStorageGcTime || force)
		{
			m_nextStorageGcTime = now + MsToTime(10*60*1000);
			StorageImpl::CasGcStats gcStats;
			u32 dropped = m_storage.DropUnreferencedCasFiles(m_zeroRefCasCandidates, gcStats);
			#if UBA_FIND_MEM_LEAK
			m_memoryLeakZeroRefCandidateCount = m_zeroRefCasCandidates.size();
			m_memoryLeakZeroRefCandidateNodeBytes = m_zeroRefCasCandidates.GetMemoryLeakNodeBytes();
			m_memoryLeakZeroRefCandidateBucketBytes = m_zeroRefCasCandidates.GetMemoryLeakBucketBytes();
			#endif
			{
				SCOPED_FUTEX(m_casGcStatsLock, statsLock);
				m_casGcStats = gcStats;
			}
			if (dropped)
				m_logger.Detail(TC("  Dropped %u unreferenced cas files"), dropped);
		}

		// Cas validation runs on request; content scan is read-only so clients can stay connected
		if (m_validateCasRequested)
		{
			m_validateCasRequested = false;
			u64 validateStart = GetTime();
			Vector<TString> badFiles;
			m_storage.CheckCasContent(&badFiles); // logs each mismatch and a summary. Normalized cas entries are skipped
			SCOPED_READ_LOCK(m_storage.m_casLookupLock, lookupLock);
			u64 totalCasCount = m_storage.m_casLookup.size();
			lookupLock.Leave();
			m_lastCasValidationDurationMs = TimeToMs(GetTime() - validateStart);
			m_lastCasValidationBad = badFiles.size();
			m_lastCasValidationTotal = totalCasCount;
			m_lastCasValidationTime = GetTime();

			SCOPED_FUTEX(m_maintenanceHistoryLock, historyLock);
			m_lastCasValidationBadFiles.clear();
			for (auto& file : badFiles)
			{
				if (m_lastCasValidationBadFiles.size() == 1000)
					break;
				m_lastCasValidationBadFiles.push_back(file);
			}
		}

		bool hasPendingBucketDeletes;
		{
			SCOPED_FUTEX(m_pendingBucketDeletesLock, deleteLock);
			hasPendingBucketDeletes = !m_pendingBucketDeletes.empty();
		}

		if (!force && !m_shouldWipe && !hasPendingBucketDeletes)
		{
			// Normal operation. Buckets going from connections to zero with changes are prioritized and queued
			// directly in OnDisconnected; the sweep spreads everything else out (broadcast consumption, expiry,
			// live passes on busy buckets) by queueing a few buckets per poll, round-robin by bucket index.
			// While a force-deleted broadcast is pending the budget is raised - those runs are mostly cheap
			// early-outs and entries pointing at deleted cas serve failed fetches until consumed
			u64 forceDeletedCasSize = 0;
			{
				SCOPED_FUTEX(m_forceDeletedCasLock, lock);
				forceDeletedCasSize = m_forceDeletedCas.size();
			}
			Vector<std::pair<u32, Bucket*>> sweepCandidates; // round-robin distance, bucket
			Vector<u64> retireIds;
			bool anyOverflowing = false;
			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			// One bucket per poll per 500 buckets: steady-state demand is ~buckets/interval runs per second and a
			// fixed budget of one saturates around 3600 buckets, growing the backlog forever
			u32 sweepBudget = Max<u32>(1, u32(m_buckets.size() / 500));
			if (forceDeletedCasSize)
				sweepBudget *= 8; // mostly cheap early-outs, and the shared list cannot trim until EVERY bucket has consumed the wave
			for (auto& kv : m_buckets)
			{
				Bucket& bucket = kv.second;
				if (m_bucketCasTableMaxSize)
					anyOverflowing |= bucket.m_casKeyTable.GetSize() >= m_bucketCasTableMaxSize;
				if (bucket.isRunningMaintenance || bucket.maintenanceQueued)
					continue;
				if (!bucket.activeUseCount && !bucket.needsSave)
				{
					// Retire dead buckets - with per-branch buckets they accumulate as branches die. Empty (expiration
					// drained the entries), clean and untouched for a full interval. The idle grace doubles as the
					// use-after-free guard for erasing outside the forced path: GetBucket stamps lastFetchedTime under
					// m_bucketsLock, so any in-flight Bucket reference is far more recent than this (message handlers
					// live at most the 10 min client timeout), and queued/running maintenance is excluded above
					u64 lastTouch = Max(Max(bucket.lastUsedTime.load(), bucket.lastFetchedTime.load()), bucket.lastSavedTime.load()); // saved-time fallback so buckets loaded and never touched (dead branches) still age out
					u64 idleSeconds = m_creationTime + lastTouch < nowFileTime ? GetFileTimeAsSeconds(nowFileTime - (m_creationTime + lastTouch)) : 0; // stamps can land between the nowFileTime capture and the lock; an unguarded subtraction would wrap and retire a just-touched bucket
					if (retireIds.size() < 10 && lastTouch && idleSeconds > Max<u64>(m_bucketMaintenanceIntervalSeconds, 1800)) // capped per poll: a backlog of dead buckets (first deploy) must not spend seconds erasing under m_bucketsLock
					{
						SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, entryLock);
						if (bucket.m_cacheEntryLookup.empty())
						{
							retireIds.push_back(kv.first);
							continue;
						}
					}
				}
				if (!BucketNeedsMaintenance(bucket, nowFileTime, forceDeletedCasSize))
					continue;
				bool canRun = bucket.activeUseCount == 0;
				if (!canRun)
				{
					// Bucket in use (clients hold their bucket registration for the whole session even when idle in it).
					// The lock-free delete pass can run anyway. A pending force-deleted broadcast is consumed right away
					// (a busy bucket lagging would hold the trim of the shared list hostage); other live-pass work
					// (expiry, adds) is paced by the interval. Compaction always waits for an idle moment
					canRun = bucket.forceDeletedCursor < forceDeletedCasSize;
					if (!canRun)
					{
						u64 lastMaintenance = bucket.lastMaintenanceTime;
						u64 secondsSinceMaintenance = lastMaintenance ? GetFileTimeAsSeconds(nowFileTime - (m_creationTime + lastMaintenance)) : ~0ull;
						canRun = secondsSinceMaintenance > m_bucketMaintenanceIntervalSeconds;
					}
				}
				if (canRun)
				{
					u32 distance = bucket.index - m_lastSweepBucketIndex - 1; // u32 wrap makes this round-robin
					sweepCandidates.push_back({distance, &bucket});
					continue;
				}
				// Growing past the soft max (m_bucketCasTableMaxSize) is fine while clients are connected - maintenance
				// shrinks the table by reducing expiration. But a busy bucket never gets the idle moment compaction needs,
				// so when a table nears its hard limit (where further growth fails) kick the clients to force one
				auto nearHardLimit = [](u64 size, u64 hardLimit) { return size >= hardLimit - hardLimit / 8; };
				if (m_bucketCasTableMaxSize && (nearHardLimit(bucket.m_casKeyTable.GetSize(), CasKeyTableMaxSize) || nearHardLimit(bucket.m_pathTable.GetSize(), PathTableMaxSize)))
				{
					Vector<u32> toDisconnect;
					{
						SCOPED_FUTEX(m_connectionsLock, connectionsLock);
						for (auto& ckv : m_connections)
							if (ckv.second.usedBuckets.find(&bucket) != ckv.second.usedBuckets.end())
								toDisconnect.push_back(ckv.first);
					}
					for (u32 clientId : toDisconnect)
						m_server.DisconnectClient(clientId, TC("Kicked by bucket maintenance"));
				}
			}
			if (!sweepCandidates.empty())
			{
				std::sort(sweepCandidates.begin(), sweepCandidates.end(), [](auto& a, auto& b) { return a.first < b.first; });
				u32 count = Min(sweepBudget, u32(sweepCandidates.size()));
				for (u32 i = 0; i != count; ++i)
				{
					m_lastSweepBucketIndex = sweepCandidates[i].second->index;
					QueueBucketMaintenance(*sweepCandidates[i].second);
				}
			}
			for (u64 id : retireIds)
			{
				auto findIt = m_buckets.find(id);
				StringBuffer<MaxPath> bucketsFile(m_rootDir);
				bucketsFile.EnsureEndsWithSlash().Append(TCV("buckets")).EnsureEndsWithSlash().AppendValue(id);
				DeleteFileW(bucketsFile.data); // under m_bucketsLock so a concurrent recreate of the same id cannot save before the stale file is gone; the per-poll cap bounds the hold time
				m_logger.Info(TC("Bucket %u (%llu) retired (empty and idle)"), findIt->second.index, id);
				m_buckets.erase(findIt);
			}
			// Trim the consumed prefix of the force-deleted list (still under m_bucketsLock; same lock order as
			// BucketNeedsMaintenance). Under continuous eviction the list never becomes fully consumed - new waves
			// keep appending - so trim whatever every bucket is already past and rebase the cursors
			{
				SCOPED_FUTEX(m_forceDeletedCasLock, lock);
				if (!m_forceDeletedCas.empty())
				{
					u64 minCursor = ~0ull;
					for (auto& kv : m_buckets)
						minCursor = Min(minCursor, kv.second.forceDeletedCursor);
					if (minCursor == ~0ull || minCursor == m_forceDeletedCas.size())
					{
						for (auto& kv : m_buckets)
							kv.second.forceDeletedCursor = 0;
						m_forceDeletedCas.clear();
					}
					else if (minCursor > 0)
					{
						m_forceDeletedCas.erase(m_forceDeletedCas.begin(), m_forceDeletedCas.begin() + minCursor);
						for (auto& kv : m_buckets)
							kv.second.forceDeletedCursor -= minCursor;
					}
				}
			}
			// Clear overflow status (web page) when no table is over the max anymore; RunBucketMaintenance sets it when
			// giving up and only maintenance can shrink tables. anyOverflowing was computed in the sweep walk above
			if (m_bucketIsOverflowing && m_bucketCasTableMaxSize && !anyOverflowing)
				m_bucketIsOverflowing = false;
			bucketsLock.Leave();

			// Periodic save of cas table and db file
			if (allowSave && now > m_nextSaveTime)
			{
				m_nextSaveTime = now + MsToTime(5*60*1000);
				m_storage.SaveCasTable(false, false);
				SaveDbNoLock();
			}

			return true;
		}

		// Forced path (explicit request, wipe, bucket deletes, shutdown): kick all clients and run everything synchronously
		{
			SCOPED_FUTEX(m_connectionsLock, lock2);
			m_isRunningMaintenance = true;
			bool firstLoop = true;
			while (true)
			{
				u64 blocking = 0;
				for (auto& kv : m_connections)
					blocking += kv.second.observer ? 0 : 1;
				if (!blocking)
					break;
				if (firstLoop)
					m_logger.Info(TC("Waiting for %llu client(s) to disconnect before starting maintenance"), blocking);
				firstLoop = false;
				Vector<u32> toDisconnect;
				for (auto& kv : m_connections)
					if (!kv.second.observer)
						toDisconnect.push_back(kv.first);
				lock2.Leave();
				for (u32 clientId : toDisconnect)
					m_server.DisconnectClient(clientId, TC("Kicked by maintenance"));
				Sleep(200);
				lock2.Enter();
			}
			lock2.Leave();
		}

		// Drain queued per-bucket maintenance work; after this nothing holds or can take Bucket references, so erasing bucket nodes below is safe
		m_server.FlushWork();

		PrintContentionSummary(m_logger);

		auto runningMaintenanceGuard = MakeGuard([&]()
			{
				SCOPED_FUTEX(m_connectionsLock, lock3);
				m_isRunningMaintenance = false;
			});

		{
			u32 peakConnectionCount = m_peakConnectionCount;
			m_peakConnectionCount = 0;

			u64 startTime = GetTime();
			auto& storageStats = m_storage.Stats();
			u64 hits = m_cacheKeyHitCount;
			u64 miss = m_cacheKeyFetchCount - hits;
			m_logger.Info(TC("Stats since boot (%s ago)"), TimeToText(startTime - m_bootTime, true).str);
			m_logger.Info(TC("  CacheServer %s hits, %s misses"), CountToText(hits).str, CountToText(miss).str);
			u64 recvCount = storageStats.sendCas.count.load();
			u64 sendCount = storageStats.recvCas.count.load();
			m_logger.Info(TC("  StorageServer cas %s (%s) sent, %s (%s) received"), CountToText(recvCount).str, BytesToText(storageStats.sendCasBytesComp).str, CountToText(sendCount).str, BytesToText(storageStats.recvCasBytesComp).str);
			m_logger.Info(TC("  Peak connection count: %4u"), peakConnectionCount);
			m_server.ResetTotalStats();
		}

		if (m_shouldWipe)
		{
			m_shouldWipe = false;
			m_logger.Info(TC("Obliterating database"));
			m_longestMaintenance = 0;
			{
				SCOPED_FUTEX(m_bucketsLock, bucketsLock); // clients are kicked but http status/buckets json readers iterate m_buckets any time
				m_buckets.clear();
			}
			m_creationTime = GetSystemTimeAsFileTime();
			m_dbfileDirty = true;

			// All cache entry refs died with the buckets; drop every cas file
			Vector<CasKey> allKeys;
			{
				SCOPED_WRITE_LOCK(m_storage.m_casLookupLock, lookupLock);
				for (auto& kv : m_storage.m_casLookup)
				{
					kv.second.cacheRefCount = 0;
					allKeys.push_back(kv.first);
				}
			}
			for (auto& key : allKeys)
				m_storage.DropCasFile(key, true, TC("Wipe"));
			SCOPED_FUTEX(m_forceDeletedCasLock, lock);
			m_forceDeletedCas.clear();
		}

		// Handle bucket deletes requested from web. Safe to erase nodes here since no client can hold a Bucket reference
		{
			SCOPED_FUTEX(m_pendingBucketDeletesLock, deleteLock);
			UnorderedSet<u64> pendingDeletes;
			pendingDeletes.swap(m_pendingBucketDeletes);
			deleteLock.Leave();

			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (u64 id : pendingDeletes)
			{
				auto findIt = m_buckets.find(id);
				if (findIt == m_buckets.end())
					continue;
				Bucket& bucket = findIt->second;
				Vector<CasKey> zeroRefKeys;
				for (auto& kv2 : bucket.m_cacheEntryLookup)
					for (auto& entry : kv2.second.entries)
						ReleaseCacheEntryRefs(bucket, entry, zeroRefKeys);
				QueueCasDrops(zeroRefKeys);
				StringBuffer<MaxPath> bucketsFile(m_rootDir);
				bucketsFile.EnsureEndsWithSlash().Append(TCV("buckets")).EnsureEndsWithSlash().AppendValue(id);
				DeleteFileW(bucketsFile.data);
				m_logger.Info(TC("  Bucket %u (%llu) deleted on request"), bucket.index, id);
				m_buckets.erase(findIt);
			}
		}

		bool forceAllSteps = m_forceAllSteps;
		m_forceAllSteps = false;

		// Take biggest buckets first
		Vector<Bucket*> sortedBuckets;
		for (auto& kv : m_buckets)
			sortedBuckets.push_back(&kv.second);
		std::sort(sortedBuckets.begin(), sortedBuckets.end(), [](Bucket* a, Bucket* b)
			{
				auto aSize = a->m_casKeyTable.GetSize();
				auto bSize = b->m_casKeyTable.GetSize();
				if (aSize != bSize)
					return aSize > bSize;
				return a->index < b->index;
			});

		u32 workerCountToUseForBuckets = Min(GetMaintenanceWorkerCount(), u32(m_buckets.size()));

		m_server.ParallelFor(workerCountToUseForBuckets, sortedBuckets, [&](const WorkContext&, auto& it)
			{
				Bucket& bucket = **it;
				if (shouldExit && shouldExit())
					return;
				RunBucketMaintenance(bucket, allowSave, forceAllSteps); // takes the bucket exclusive itself; clients are kicked so compaction/save always run
			}, TCV("ParallelForBucket1"), WorkPriority_High);

		if (allowSave)
		{
			DeleteEmptyBuckets(); // Safe here for the same reason as bucket deletes above
			m_storage.SaveCasTable(false, false);
			SaveDbNoLock();
		}

		return true;
	}

#if 0 // Old global maintenance path, replaced by per-bucket maintenance (RunBucketMaintenance). Kept for reference
	bool CacheServer::RunMaintenanceOld(bool force, bool allowSave, const Function<bool()>& shouldExit)
	{
		if (m_forceMaintenance)
		{
			force = true;
			m_forceMaintenance = false;
		}

		if (m_addsSinceMaintenance == 0 && !force && !m_bucketIsOverflowing)
			return true;

		bool isFirst = true;

		while (true)
		{
			SCOPED_FUTEX(m_connectionsLock, lock2);
			auto blockingConnectionCount = [&]()
				{
					u64 count = 0;
					for (auto& kv : m_connections)
						count += kv.second.observer ? 0 : 1;
					return count;
				};
			if (!force && blockingConnectionCount())
				return true;
			m_isRunningMaintenance = true;

			bool firstLoop = true;
			while (u64 blocking = blockingConnectionCount())
			{
				if (firstLoop)
					m_logger.Info(TC("Waiting for %llu client(s) to disconnect before starting maintenance"), blocking);
				firstLoop = false;
				Vector<u32> toDisconnect;
				for (auto& kv : m_connections)
					if (!kv.second.observer)
						toDisconnect.push_back(kv.first);
				lock2.Leave();
				for (u32 clientId : toDisconnect)
					m_server.DisconnectClient(clientId, TC("Kicked by maintenance"));
				Sleep(200);
				lock2.Enter();
			}

			lock2.Leave();

			PrintContentionSummary(m_logger);

			auto runningMaintenanceGuard = MakeGuard([&]()
				{
					SCOPED_FUTEX(m_connectionsLock, lock3);
					m_isRunningMaintenance = false;
				});

			if (isFirst)
			{
				isFirst = false;

				u32 peakConnectionCount = m_peakConnectionCount;
				m_peakConnectionCount = 0;

				u64 startTime = GetTime();
				auto& storageStats = m_storage.Stats();
				u64 hits = m_cacheKeyHitCount;
				u64 miss = m_cacheKeyFetchCount - hits;
				m_logger.Info(TC("Stats since boot (%s ago)"), TimeToText(startTime - m_bootTime, true).str);
				m_logger.Info(TC("  CacheServer %s hits, %s misses"), CountToText(hits).str, CountToText(miss).str);
				u64 recvCount = storageStats.sendCas.count.load();
				u64 sendCount = storageStats.recvCas.count.load();
				m_logger.Info(TC("  StorageServer cas %s (%s) sent, %s (%s) received"), CountToText(recvCount).str, BytesToText(storageStats.sendCasBytesComp).str, CountToText(sendCount).str, BytesToText(storageStats.recvCasBytesComp).str);
			
				if (m_lastMaintenance)
					m_logger.Info(TC("Stats since last maintenance (%s ago)"), TimeToText(startTime - m_lastMaintenance, true).str);
				m_logger.Info(TC("  Peak connection count: %4u"), peakConnectionCount);
				auto& sentTimer = m_server.GetTotalSentTimer();
				m_logger.Info(TC("  Socket sent %u (%s)"), sentTimer.count.load(), BytesToText(m_server.GetTotalSentBytes()).str);

				//KernelStats& kernelStats = KernelStats::GetGlobal();
				//kernelStats.Print(m_logger, false);
				//kernelStats = {};
				m_server.ResetTotalStats();
			}


			if(!RunMaintenanceInternal(shouldExit, allowSave))
				return false;
			if (!m_bucketIsOverflowing)
				break;
			if (force)
				runningMaintenanceGuard.Cancel();
		}

		return true;
	}

	bool CacheServer::RunMaintenanceInternal(const Function<bool()>& shouldExit, bool allowSave)
	{
		//m_forceAllSteps = true;
		bool forceAllSteps = m_forceAllSteps;
		m_forceAllSteps = false;

		Trace trace(m_logger.m_writer);
		if (forceAllSteps)
		{
			u64 traceReserveSize = 128ull*1024*1024;
			trace.StartWrite(nullptr, traceReserveSize);
			trace.SessionAdded(0, 0, TCV("CacheServer"), {});
			trace.ProcessAdded(0, 0, TCV("Maintenance"), {});

			m_server.SetWorkTracker(&trace);
		}
		auto endTrace = MakeGuard([&]()
			{
				if (!forceAllSteps)
					return;
				m_server.SetWorkTracker(nullptr);
				trace.ProcessExited(0, 0);
				StringBuffer<> traceFile(m_rootDir);
				traceFile.Append(TCV("UbaCacheServer.uba"));
				trace.StopWrite(traceFile.data);
			});

		u32 addsSinceMaintenance = m_addsSinceMaintenance;
		bool entriesAdded = addsSinceMaintenance != 0;
		m_addsSinceMaintenance = 0;

		u64 startTime = GetTime();

		if (m_shouldWipe)
		{
			m_shouldWipe = false;
			m_logger.Info(TC("Obliterating database"));
			m_longestMaintenance = 0;
			m_buckets.clear();
			forceAllSteps = true;
			m_creationTime = GetSystemTimeAsFileTime();
		}
		else
		{
			m_logger.Info(TC("Maintenance starting after %u added cache entries"), addsSinceMaintenance);
		}

		{
			SCOPED_FUTEX(m_pendingBucketDeletesLock, deleteLock);
			UnorderedSet<u64> pendingDeletes;
			pendingDeletes.swap(m_pendingBucketDeletes);
			deleteLock.Leave();

			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (u64 id : pendingDeletes)
			{
				auto findIt = m_buckets.find(id);
				if (findIt == m_buckets.end())
					continue;
				StringBuffer<MaxPath> bucketsFile(m_rootDir);
				bucketsFile.EnsureEndsWithSlash().Append(TCV("buckets")).EnsureEndsWithSlash().AppendValue(id);
				DeleteFileW(bucketsFile.data);
				m_logger.Info(TC("  Bucket %u (%llu) deleted on request"), findIt->second.index, id);
				m_buckets.erase(findIt);
			}
		}

		if (m_validateCasRequested)
		{
			m_validateCasRequested = false;
			u64 validateStart = GetTime();
			Vector<TString> badFiles;
			m_storage.CheckCasContent(&badFiles); // logs each mismatch and a summary. Normalized cas entries are skipped
			SCOPED_READ_LOCK(m_storage.m_casLookupLock, lookupLock);
			u64 totalCasCount = m_storage.m_casLookup.size();
			lookupLock.Leave();
			m_lastCasValidationDurationMs = TimeToMs(GetTime() - validateStart);
			m_lastCasValidationBad = badFiles.size();
			m_lastCasValidationTotal = totalCasCount;
			m_lastCasValidationTime = GetTime();

			SCOPED_FUTEX(m_maintenanceHistoryLock, historyLock);
			m_lastCasValidationBadFiles.clear();
			for (auto& file : badFiles)
			{
				if (m_lastCasValidationBadFiles.size() == 1000)
					break;
				m_lastCasValidationBadFiles.push_back(file);
			}
		}

		m_lastMaintenance = startTime;
		
		UnorderedSet<CasKey> deletedCasFiles;
		deletedCasFiles.swap(m_trackedDeletes);
		m_storage.HandleOverflow(&deletedCasFiles);
		u64 deletedCasCount = deletedCasFiles.size();

		u64 totalCasSize = 0;

		struct CasFileInfo { CasFileInfo(u32 s = 0) : size(s) {} u32 size; Atomic<bool> isUsed = false; }; // These are compressed cas, should never be over 4gb

		MemoryBlock existingCasMemoryBlock(TC("ExistingCasMemoryBlock"));
		HashMap<CasKey, CasFileInfo> existingCas;


		m_storage.WaitForActiveWork();

		u64 totalCasCount;
		{
			UBA_TRACK_WORK_SCOPE("CollectCas");
			u64 collectCasStartTime = GetTime();

			u32 removedNonExisting = 0;

			// TODO: Make this cleaner... (inside UbaStorage instead)
			SCOPED_WRITE_LOCK(m_storage.m_casLookupLock, lookupLock);
			
			totalCasCount = m_storage.m_casLookup.size();

			// Existing cas entries can be more than 2 million entries.. which uses a lot of memory
			u64 existingCasMemoryReserveSize = existingCas.GetMemoryNeeded(totalCasCount);
			if (!existingCasMemoryBlock.Init(existingCasMemoryReserveSize, nullptr, true))
				existingCasMemoryBlock.Init(existingCasMemoryReserveSize);

			existingCas.Init(existingCasMemoryBlock, totalCasCount, TC("ExistingCas"));

			for (auto i=m_storage.m_casLookup.begin(), e=m_storage.m_casLookup.end(); i!=e;)
			{
				if (i->second.verified && !i->second.exists)
				{
					m_storage.DetachEntry(i->second);
					++removedNonExisting;
					i = m_storage.m_casLookup.erase(i);
					e = m_storage.m_casLookup.end();
					continue;
				}
				totalCasSize += i->second.size;
				UBA_ASSERT(i->second.size < ~0u);
				existingCas.Insert(i->first).size = u32(i->second.size);
				++i;
			}
			lookupLock.Leave();

			if (removedNonExisting)
				m_logger.Detail(TC("  Removed %s cas entries (marked as not existing)"), CountToText(removedNonExisting).str);

			m_logger.Detail(TC("  Found %s (%s) cas files and %s deleted by overflow (%s)"), CountToText(existingCas.Size()).str, BytesToText(totalCasSize).str, CountToText(deletedCasFiles.size()).str, TimeToText(GetTime() - collectCasStartTime).str);
		}

		if (shouldExit && shouldExit())
			return true;

		// Take biggest buckets first
		Vector<Bucket*> sortedBuckets;
		for (auto& kv : m_buckets)
			sortedBuckets.push_back(&kv.second);
		std::sort(sortedBuckets.begin(), sortedBuckets.end(), [](Bucket* a, Bucket* b)
			{
				auto aSize = a->m_casKeyTable.GetSize();
				auto bSize = b->m_casKeyTable.GetSize();
				if (aSize != bSize)
					return aSize > bSize;
				return a->index < b->index;
			});


		Futex globalStatsLock;
		u64 now = GetSystemTimeAsFileTime();
		u64 oldest = 0;
		u64 oldestUsedTime = 0;

		u32 workerCountToUse = GetMaintenanceWorkerCount();
		u32 workerCountToUseForBuckets = Min(workerCountToUse, u32(m_buckets.size()));

		Atomic<u64> totalEntryCount = 0;
		Atomic<u64> deleteEntryCount = 0;
		Atomic<u64> expiredEntryCount = 0;
		Atomic<u64> overflowedEntryCount = 0;
		Atomic<u64> missingOutputEntryCount = 0;
		Atomic<u64> missingInputEntryCount = 0;

		Atomic<u64> activeDropCount = 0;
		auto dropCasGuard = MakeGuard([&]() { while (activeDropCount != 0) Sleep(1); });

		auto EnsureBucketContextInitialized = [&](Bucket& bucket)
			{
				auto& context = *bucket.m_maintenanceContext;
				if (!context.isInitialized)
				{
					UBA_TRACK_WORK_SCOPE("InitContext");
					if (!context.memoryBlock.Init(m_maintenanceReserveSize, nullptr, true)) // Try to use large blocks
						context.memoryBlock.Init(m_maintenanceReserveSize, nullptr, false);
					context.deletedOffsets.Init(context.memoryBlock, bucket.m_casKeyTable.GetSize(), TC("DeletedOffsets"));
					context.isInitialized = true;
				}
			};

		u32 deleteIteration = 0;
		u64 deleteCacheEntriesStartTime = GetTime();
		do
		{
			oldest = 0;
			oldestUsedTime = 0;
			totalEntryCount = 0;

			// Traverse all buckets in parallel
			m_server.ParallelFor(workerCountToUseForBuckets, sortedBuckets, [&](const WorkContext&, auto& it)
			{
				UBA_TRACK_WORK_SCOPE("TraverseBucket");

				Bucket& bucket = **it;
				auto context = bucket.m_maintenanceContext;
				if (!context)
					context = bucket.m_maintenanceContext = new Bucket::MaintenanceContext(TC("MaintenanceContext"));

				// Traverse all deleted cas files and create a bit table which has the bit of caskeytable offset set to true if deleted
				// This is created to make fast lookup further down
				bool foundDeletedCasKey = false;
				for (auto& cas : deletedCasFiles)
					bucket.m_casKeyTable.TraverseOffsets(cas, [&](u32 casKeyOffset) // There can be multiple offsets since caskey can be the same but path different
						{
							EnsureBucketContextInitialized(bucket);
							foundDeletedCasKey = true;
							context->deletedOffsets.Set(casKeyOffset);
						});

				auto& deletedOffsets = context->deletedOffsets;

				Futex bucketLock;
				Vector<CasKey> keysToErase;


				// Check if we need to change expiration time. This is only done first iteration (to prevent very long maintenance times)

				u64 bucketExpirationTimeSeconds = m_expirationTimeSeconds;

				u64 lastUseTimeLimit = 0; // This is the time relative to server startup time

				if (deleteIteration == 0 && m_bucketCasTableMaxSize && bucket.oldestUsedTime)
				{
					// If bucket is larger than max we will take longestUnused and reduce by one hour
					u64 bucketCasTableSize = bucket.m_casKeyTable.GetSize();
					if (bucketCasTableSize >= m_bucketCasTableMaxSize)
					{
						u64 longestUnusedSeconds = GetFileTimeAsSeconds(now - m_creationTime - bucket.oldestUsedTime);

						bucketExpirationTimeSeconds = Min(longestUnusedSeconds, bucketExpirationTimeSeconds);
						if (bucketExpirationTimeSeconds > 60*60)
							bucketExpirationTimeSeconds -= 60*60;
						m_logger.Detail(TC("    Set temporary expiration time for bucket %u to %s to reduce cas table size"), bucket.index, TimeToText(MsToTime(bucketExpirationTimeSeconds*1000), true).str);
					}
				}

				if (bucketExpirationTimeSeconds)
				{
					u64 secondsSinceCreation = GetFileTimeAsSeconds(now - m_creationTime);
					if (secondsSinceCreation > bucketExpirationTimeSeconds)
						lastUseTimeLimit = GetSecondsAsFileTime(secondsSinceCreation - bucketExpirationTimeSeconds);
				}

				u64 bucketOldest = 0;
				bucket.oldestUsedTime = 0;
				bucket.totalEntryCount = 0;
				bucket.totalEntrySize = 0;

				// Loop through all cache entries in parallel
				m_server.ParallelFor<100>(workerCountToUse, bucket.m_cacheEntryLookup, [&, touchedCas = Vector<Atomic<bool>*>()](const WorkContext&, auto& li) mutable
				{
					UBA_TRACK_WORK_SCOPE("TraverseEntry");
					CacheEntries& entries = li->second;

					bool checkInputsForDeletes = false;

					// Check the inputsThatAreOutputs if any of those are deleted, if they are, then we need to checkInputsForDeletes
					// This is an optimization since most build steps only have 1-2 inputs that are outputs
					if (foundDeletedCasKey && m_checkInputsForDeletedCas && !entries.inputsThatAreOutputs.empty())
					{
						checkInputsForDeletes = *entries.inputsThatAreOutputs.begin() == ~0u;
						if (!checkInputsForDeletes)
						{
							for (auto i=entries.inputsThatAreOutputs.begin(), e=entries.inputsThatAreOutputs.end(); i!=e;)
							{
								if (!deletedOffsets.IsSet(*i))
								{
									++i;
									continue;
								}
								i = entries.inputsThatAreOutputs.erase(i);
								e = entries.inputsThatAreOutputs.end();
								checkInputsForDeletes = true;
							}
						}
					}

					// There is currently no idea keeping more than 256kb worth of entries per lookup key (because that is what fetch max returns).. so let's wipe out
					// all the entries that overflow that number
					u64 entriesSize = entries.GetSharedSize();
					u64 capacityLeft = SendMaxSize - 32 - entriesSize;

					// Check if any offset has been deleted in shared offsets..
					bool offsetDeletedInShared = false;
					auto& sharedOffsets = entries.sharedInputCasKeyOffsets;
					if (checkInputsForDeletes)
					{
						BinaryReader reader2(sharedOffsets);
						while (reader2.GetLeft())
						{
							if (!deletedOffsets.IsSet(u32(reader2.Read7BitEncoded())))
								continue;
							offsetDeletedInShared = true;
							break;
						}
					}

					u64 entriesOldestUsed = 0;
					u64 entriesNewestUsed = 0;
					u64 entriesOldest = 0;

					for (auto i=entries.entries.begin(), e=entries.entries.end(); i!=e;)
					{
						auto& entry = *i;
						bool deleteEntry = false;
						u64 neededSize = entries.GetEntrySize(entry, CacheNetworkVersion, false);

						// Check if this entry is outside capacity of network message
						if (neededSize > capacityLeft)
						{
							deleteEntry = true;
							capacityLeft = 0;
							++overflowedEntryCount;
						}

						// Check if entry has expired
						if (!deleteEntry && entry.creationTime < lastUseTimeLimit && entry.lastUsedTime < lastUseTimeLimit)
						{
							deleteEntry = true;
							++expiredEntryCount;
						}

						// This is an attempt at removing entries that has inputs that depends on other entries outputs.
						// and that there is no point keeping them if the other entry is removed
						// Example would be that there is no idea keeping entries that uses a pch if the entry producing the pch is gone
						if (checkInputsForDeletes)
						{
							if (!deleteEntry && offsetDeletedInShared)
							{
								BinaryReader rangeReader(entry.sharedInputCasKeyOffsetRanges);
								while (!deleteEntry && rangeReader.GetLeft())
								{
									u64 begin = rangeReader.Read7BitEncoded();
									u64 end = rangeReader.Read7BitEncoded();
									BinaryReader inputReader(sharedOffsets.data() + begin, 0, end - begin);
									while (inputReader.GetLeft())
									{
										if (!deletedOffsets.IsSet(u32(inputReader.Read7BitEncoded())))
											continue;
										deleteEntry = true;
										++missingInputEntryCount;
										break;
									}
								}
							}

							if (!deleteEntry)
							{
								auto& extraInputs = entry.extraInputCasKeyOffsets;
								BinaryReader extraReader(extraInputs);
								while (extraReader.GetLeft())
								{
									if (!deletedOffsets.IsSet(u32(extraReader.Read7BitEncoded())))
										continue;
									deleteEntry = true;
									++missingInputEntryCount;
									break;
								}
							}
						}

						// We must always traverse this to collect output cas keys.. since if this entry is not deleted we will set cas keys as used
						if (!deleteEntry)
						{
							// Traverse outputs and check if cas files exists for each output, if not, delete entry.
							touchedCas.clear();

							auto& outputs = entry.outputCasKeyOffsets;
							BinaryReader outputsReader(outputs);
							while (outputsReader.GetLeft())
							{
								u64 offset = outputsReader.Read7BitEncoded();
								CasKey casKey;
								bucket.m_casKeyTable.GetKey(casKey, offset);
								UBA_ASSERT(IsCompressed(casKey));

								if (IsExecutable(casKey))
									casKey = AsExecutable(casKey, false);

								if (auto value = existingCas.Find(casKey))
								{
									touchedCas.push_back(&value->isUsed);
									continue;
								}
								deleteEntry = true;
								++missingOutputEntryCount;
								break;
							}
						}

						// Remove entry from entries list and skip increasing ref count of cas files
						if (deleteEntry)
						{
							if (i->id == entries.primaryId)
								entries.primaryId = ~0u;
							bucket.hasDeletedEntries = true;
							++deleteEntryCount;
							i = entries.entries.erase(i);
							e = entries.entries.end();
							continue;
						}

						entriesSize += neededSize;
						capacityLeft -= neededSize;

						u64 lastUsedTime = entry.lastUsedTime;
						if (!lastUsedTime)
							lastUsedTime = entry.creationTime;
						if (!entriesOldestUsed || lastUsedTime < entriesOldestUsed)
							entriesOldestUsed = lastUsedTime;
						if (lastUsedTime > entriesNewestUsed)
							entriesNewestUsed = lastUsedTime;
						if (!entriesOldest || entry.creationTime < entriesOldest)
							entriesOldest = entry.creationTime;

						for (auto v : touchedCas)
							*v = true;

						++i;
					}


					{
						SCOPED_FUTEX(bucketLock, lock2);
						if (!bucket.oldestUsedTime || entriesOldestUsed < bucket.oldestUsedTime)
							bucket.oldestUsedTime = entriesOldestUsed;
						if (entriesNewestUsed > bucket.lastUsedTime) // lastUsedTime is not persisted; self-heal from entry times so web page shows real last use after restart
							bucket.lastUsedTime = entriesNewestUsed;
						if (!bucketOldest || entriesOldest < bucketOldest)
							bucketOldest = entriesOldest;

						if (entries.entries.empty())
							keysToErase.push_back(li->first);
						else
						{
							bucket.totalEntrySize += entriesSize;
							bucket.totalEntryCount += entries.entries.size();
						}
					}
				}, TCV("ParallelForEntries1"));

				{
					SCOPED_FUTEX(globalStatsLock, l);
					if (!oldestUsedTime || bucketOldest < oldestUsedTime)
						oldestUsedTime = bucket.oldestUsedTime;
					if (!oldest || bucketOldest < oldest)
						oldest = bucketOldest;
				}

				for (auto& key : keysToErase)
					bucket.m_cacheEntryLookup.erase(key);

				totalEntryCount += bucket.totalEntryCount;
			}, TCV("ParallelForBucket1"), WorkPriority_High);

			// Reset deleted cas files and update it again..
			deletedCasFiles.clear();

			for (auto i=existingCas.ValuesBegin(), e=existingCas.ValuesEnd(); i!=e; ++i)
			{
				if (i->isUsed)
				{
					i->isUsed = false;
					continue;
				}
				const CasKey* key = existingCas.GetKey(i);
				if (!key)
					continue;
				deletedCasFiles.insert(*key);
				++deletedCasCount;
				totalCasSize -= i->size;
				existingCas.Erase(*key);
			}

			// Add drop cas as work so it can run in the background
			if (allowSave)
			{
				Vector<CasKey> casKeysBatch;
				auto createBatchWork = [&]()
					{
						activeDropCount += casKeysBatch.size();
						m_server.AddWork([&, ckb = casKeysBatch](const WorkContext&)
							{
								for (auto& key : ckb)
									m_storage.DropCasFile(key, true, TC(""));
								activeDropCount -= ckb.size();
							}, 1, TC("DropCasKeysBatch"));
						casKeysBatch.resize(0);
					};
				for (auto& casKey : deletedCasFiles)
				{
					casKeysBatch.push_back(casKey);
					if (casKeysBatch.size() > 100)
						createBatchWork();
				}
				if (!casKeysBatch.empty())
					createBatchWork();
			}
			++deleteIteration;
		}
		while (!deletedCasFiles.empty()); // if cas files are deleted we need to do another loop and check cache entry inputs to see if files were inputs

		existingCasMemoryBlock.Deinit();

		if (overflowedEntryCount)
			m_logger.Detail(TC("  Found %s overflowed cache entries"), CountToText(overflowedEntryCount.load()).str);
		if (expiredEntryCount)
			m_logger.Detail(TC("  Found %s expired cache entries"), CountToText(expiredEntryCount.load()).str);
		if (missingOutputEntryCount)
			m_logger.Detail(TC("  Found %s cache entries with missing output cas"), CountToText(missingOutputEntryCount.load()).str);
		if (missingInputEntryCount)
			m_logger.Detail(TC("  Found %s cache entries with missing input cas"), CountToText(missingInputEntryCount.load()).str);

		m_logger.Detail(TC("  Deleted %s cas files and %s cache entries over %u buckets (%u iterations in %s)"), CountToText(deletedCasCount).str, CountToText(deleteEntryCount.load()).str, u32(m_buckets.size()), deleteIteration, TimeToText(GetTime() - deleteCacheEntriesStartTime).str);

		m_bucketIsOverflowing = false;

		if (shouldExit && shouldExit())
			return true;


		bool shouldSave = allowSave && (entriesAdded || deletedCasCount || deleteEntryCount || forceAllSteps);

		Event saveCasEvent(EventResetType_Manual);
		Event saveDbEvent(EventResetType_Manual);
		if (shouldSave)
		{
			m_server.AddWork([&](const WorkContext&) { m_storage.SaveCasTable(false, false); saveCasEvent.Set(); }, 1, TC("SaveCas"));
			m_server.AddWork([&](const WorkContext&) { SaveDbNoLock(); saveDbEvent.Set(); }, 1, TC("SaveDb"));
		}

		u64 maxCommittedMemory = 0;

		m_server.ParallelFor(workerCountToUseForBuckets, sortedBuckets, [&](const WorkContext& wc, auto& it)
		{
			u64 bucketStartTime = GetTime();

			Bucket& bucket = **it;

			auto saveGuard = MakeGuard([&]()
				{
					if (shouldSave && bucket.needsSave && !bucket.m_cacheEntryLookup.empty())
					{
						u64 saveStart = GetTime();(void)saveStart;
						Vector<u8> temp;
						if (SaveBucket(bucket, temp))
							bucket.needsSave = false;
						UBA_CACHE_SERVER_ADD_HINT("SaveBucket", saveStart);
					}
				});

			auto deleteContext = MakeGuard([&]() { delete bucket.m_maintenanceContext; bucket.m_maintenanceContext = nullptr; });

			if (!bucket.hasDeletedEntries && !forceAllSteps)
			{
				//m_logger.Detail(TC("    Bucket %u skipped updating. (%s entries)"), bucket.index, CountToText(bucket.totalEntryCount.load()).str);
				return;
			}
			bucket.hasDeletedEntries = false;

			EnsureBucketContextInitialized(bucket);
			MemoryBlock& memoryBlock = bucket.m_maintenanceContext->memoryBlock;

			BitArray usedCasKeyOffsets;
			usedCasKeyOffsets.Init(memoryBlock, bucket.m_casKeyTable.GetSize(), TC("UsedCasKeyOffsets"));

			u64 collectUsedCasKeysStart = GetTime();

			// Collect all caskeys that are used by cache entries.
			for (auto& kv2 : bucket.m_cacheEntryLookup)
			{
				auto collectUsedCasKeyOffsets = [&](const Vector<u8>& offsets)
					{
						BinaryReader reader2(offsets);
						while (reader2.GetLeft())
						{
							u32 offset = u32(reader2.Read7BitEncoded());
							usedCasKeyOffsets.Set(offset);
						}
					};

				collectUsedCasKeyOffsets(kv2.second.sharedInputCasKeyOffsets);
				for (auto& entry : kv2.second.entries)
				{
					collectUsedCasKeyOffsets(entry.extraInputCasKeyOffsets);
					collectUsedCasKeyOffsets(entry.outputCasKeyOffsets);
				}
			}
			u64 usedCasKeyOffsetsCount = usedCasKeyOffsets.CountSetBits();

			UBA_CACHE_SERVER_ADD_HINT("CollectUsedCasKeys", collectUsedCasKeysStart);
			m_logger.Detail(TC("    Bucket %u Collected %s used caskeys. (%s)"), bucket.index, CountToText(usedCasKeyOffsetsCount).str, TimeToText(GetTime() - collectUsedCasKeysStart).str);

			u64 recreatePathTableStart = GetTime();

			// Traverse all caskeys in caskey table and figure out which ones we can delete
			BitArray usedPathOffsets;
			usedPathOffsets.Init(memoryBlock, bucket.m_pathTable.GetSize(), TC("UsedPathOffsets"));

			BinaryReader casKeyTableReader(bucket.m_casKeyTable.GetMemory(), 0, bucket.m_casKeyTable.GetSize());
			usedCasKeyOffsets.Traverse([&](u32 casKeyOffset)
				{
					casKeyTableReader.SetPosition(casKeyOffset);
					u32 pathOffset = u32(casKeyTableReader.Read7BitEncoded());
					usedPathOffsets.Set(pathOffset);
				});

			// Build new path table based on used offsets
			HashMap2<u32, u32> oldToNewPathOffset;
			auto& pathTable = bucket.m_pathTable;
			u32 oldSize = pathTable.GetSize();
			{
				u64 pathReserveCount = pathTable.GetPathCount() + 1000; // Add extra reservation space for growth
				u64 segmentReserveCount = pathTable.GetSegmentCount() + 1000;  // Add extra reservation space for growth
				CompactPathTable newPathTable(pathTable.GetCaseInsensitive(), pathReserveCount, segmentReserveCount, pathTable.GetVersion());
				newPathTable.AddCommonStringSegments();

				oldToNewPathOffset.Init(memoryBlock, usedPathOffsets.CountSetBits(), TC("OldToNewPathOffset"));

				CompactPathTable::AddContext context { pathTable };
				StringBuffer<> temp;
				usedPathOffsets.Traverse([&](u32 pathOffset)
				{
					u32 newPathOffset = newPathTable.AddNoLock(context, pathOffset);

					#if 0
					StringBuffer<> test;
					newPathTable.GetString(test, newPathOffset);
					UBA_ASSERT(test.Equals(temp.data));
					#endif

					if (pathOffset != newPathOffset)
						oldToNewPathOffset.Insert(pathOffset) = newPathOffset;
				});
				pathTable.Swap(newPathTable);
			}
			UBA_CACHE_SERVER_ADD_HINT("RecreatePathTable", recreatePathTableStart);
			m_logger.Detail(TC("    Bucket %u Recreated path table. %s -> %s (%s)"), bucket.index, BytesToText(oldSize).str, BytesToText(pathTable.GetSize()).str, TimeToText(GetTime() - recreatePathTableStart).str);

			// Build new caskey table based on used offsets
			u64 recreateCasKeyTableStart = GetTime();
			HashMap2<u32, u32> oldToNewCasKeyOffset;
			auto& casKeyTable = bucket.m_casKeyTable;
			oldSize = casKeyTable.GetSize();
			{
				oldToNewCasKeyOffset.Init(memoryBlock, usedCasKeyOffsetsCount, TC("OldToNewCasKeyOffset"));
				CompactCasKeyTable newCasKeyTable(usedCasKeyOffsetsCount + Min(usedCasKeyOffsetsCount/2, 10'000ull)); // Add extra reservation space for growth
				BinaryReader reader2(casKeyTable.GetMemory(), 0, oldSize);
				usedCasKeyOffsets.Traverse([&](u32 casKeyOffset)
				{
					reader2.SetPosition(casKeyOffset);
					u32 oldPathOffset = u32(reader2.Read7BitEncoded());
					CasKey casKey = reader2.ReadCasKey();
					u32 newPathOffset = oldPathOffset;
					if (auto value = oldToNewPathOffset.Find(oldPathOffset))
						newPathOffset = *value;
					u32 newCasKeyOffset = newCasKeyTable.AddNoLock(casKey, newPathOffset);
					if (casKeyOffset != newCasKeyOffset)
						oldToNewCasKeyOffset.Insert(casKeyOffset) = newCasKeyOffset;
				});
				casKeyTable.Swap(newCasKeyTable);
			}
			UBA_CACHE_SERVER_ADD_HINT("RecreateCasKeyTable", recreateCasKeyTableStart);
			m_logger.Detail(TC("    Bucket %u Recreated caskey table. %s -> %s (%s)"), bucket.index, BytesToText(oldSize).str, BytesToText(bucket.m_casKeyTable.GetSize()).str, TimeToText(GetTime() - recreateCasKeyTableStart).str);

			if (casKeyTable.GetSize() >= m_bucketCasTableMaxSize) // Still overflowing?
				m_bucketIsOverflowing = true;

			if (oldToNewCasKeyOffset.Size() > 0)
			{
				// Update all casKeyOffsets
				u64 updateEntriesStart = GetTime();

				m_server.ParallelFor<100>(workerCountToUse, bucket.m_cacheEntryLookup, [&, temp = Vector<u32>(), temp2 = Vector<u8>(), temp3 = Vector<u8>()](const WorkContext&, auto& it) mutable
					{
						it->second.UpdateEntries(m_logger, oldToNewCasKeyOffset, temp, temp2, temp3);
					}, TCV("ParallelForEntries2"));

				#if 0
				u8* mem = bucket.m_pathTable.GetMemory();
				u64 memLeft = bucket.m_pathTable.GetSize();
				while (memLeft)
				{
					u8 buffer[256*1024];
					auto compressor = OodleLZ_Compressor_Kraken;
					auto compressionLevel = OodleLZ_CompressionLevel_SuperFast;
					u64 toCompress = Min(memLeft, u64(256*1024 - 128));
					OodleLZ_Compress(compressor, mem, (OO_SINTa)toCompress, buffer, compressionLevel);
					memLeft -= toCompress;
				}
				#endif

				UBA_CACHE_SERVER_ADD_HINT("UpdateCacheEntries", updateEntriesStart);
				m_logger.Detail(TC("    Bucket %u Updated cache entries with new tables (%s)"), bucket.index, TimeToText(GetTime() - updateEntriesStart).str);
			}

			{
				SCOPED_FUTEX(globalStatsLock, l);
				maxCommittedMemory = Max(maxCommittedMemory, memoryBlock.writtenSize);
			}
			bucket.needsSave = true;
			bucket.lastMaintenanceTime = GetSystemTimeAsFileTime() - m_creationTime;
			bucket.lastFullMaintenanceTime = bucket.lastMaintenanceTime.load(); // this path runs with clients kicked = full maintenance; without the stamp a bucket serviced here but then camped by clients shows 'never (waiting X)'
			bucket.fullMaintenanceWantedSince = 0;

			u64 longestUnusedSeconds = 0;
			if (bucket.oldestUsedTime)
				longestUnusedSeconds = GetFileTimeAsSeconds(now - m_creationTime - bucket.oldestUsedTime);
			m_logger.Info(TC("    Bucket %u Done (%s). CacheEntries: %s (%s) PathTable: %s CasTable: %s LongestUnused: %s"), bucket.index, TimeToText(GetTime() - bucketStartTime).str, CountToText(bucket.totalEntryCount).str, BytesToText(bucket.totalEntrySize).str, BytesToText(bucket.m_pathTable.GetSize()).str, BytesToText(bucket.m_casKeyTable.GetSize()).str, TimeToText(MsToTime(longestUnusedSeconds*1000), true).str);
		}, TCV("ParallelForBucket2"), WorkPriority_High);

		// Need to make sure all cas entries are dropped before saving cas table
		u64 dropStartTime = GetTime();
		dropCasGuard.Execute();
		u64 dropCasDuration = GetTime() - dropStartTime;
		if (TimeToMs(dropCasDuration) > 10)
			m_logger.Detail(TC("  Done deleting cas files (%s)"), TimeToText(dropCasDuration).str);

		if (shouldSave)
		{
			DeleteEmptyBuckets();
			saveCasEvent.IsSet();
			saveDbEvent.IsSet();
		}

		m_totalEntryCount = totalEntryCount.load();
		u64 oldestTime = oldest ? GetFileTimeAsTime(now - (m_creationTime + oldest)) : 0;
		u64 longestUnused = oldestUsedTime ? GetFileTimeAsTime(now - (m_creationTime + oldestUsedTime)) : 0;
		u64 duration = GetTime() - startTime;
		m_logger.Info(TC("Maintenance done! (%s) CasFiles: %s (%s) Buckets: %llu Entries: %s Oldest: %s LongestUnused: %s MaxMaintenanceMem: %s/%s"), TimeToText(duration).str, CountToText(existingCas.Size()).str, BytesToText(totalCasSize).str, m_buckets.size(), CountToText(totalEntryCount.load()).str, TimeToText(oldestTime, true).str, TimeToText(longestUnused, true).str, BytesToText(maxCommittedMemory).str, BytesToText(m_maintenanceReserveSize).str);
		
		m_longestMaintenance = Max(m_longestMaintenance, duration);

		{
			MaintenanceEntry entry;
			entry.startTime = startTime;
			entry.durationMs = TimeToMs(duration);
			entry.entriesAdded = addsSinceMaintenance;
			entry.deletedCasCount = deletedCasCount;
			entry.deletedEntryCount = deleteEntryCount.load();
			entry.expiredEntryCount = expiredEntryCount.load();
			entry.casCount = existingCas.Size();
			entry.casTotalBytes = totalCasSize;
			entry.bucketCount = m_buckets.size();
			entry.totalEntryCount = totalEntryCount.load();
			entry.oldestEntryMs = TimeToMs(oldestTime);
			entry.longestUnusedMs = TimeToMs(longestUnused);
			SCOPED_FUTEX(m_maintenanceHistoryLock, historyLock);
			entry.id = ++m_maintenanceHistoryIdCounter;
			m_maintenanceHistory.insert(m_maintenanceHistory.begin(), entry);
			if (m_maintenanceHistory.size() > MaxMaintenanceHistory)
				m_maintenanceHistory.resize(MaxMaintenanceHistory);
		}

		return true;
	}
#endif // Old global maintenance path

	bool CacheServer::ShouldShutdown()
	{
		if (!m_shutdownRequested)
			return false;
		SCOPED_FUTEX(m_connectionsLock, lock2);
		if (!m_connections.empty())
			return false;
		return true;
	}

	void CacheServer::OnDisconnected(u32 clientId)
	{
		StringBuffer<> log;
		log.Appendf(TC("Client %u disconnected"), clientId);

		SCOPED_FUTEX(m_connectionsLock, lock);
		auto it = m_connections.find(clientId);
		if (it == m_connections.end())
		{
			m_logger.Log(LogEntryType_Info, log);
			return;
		}
		auto c = std::move(it->second);
		m_connections.erase(it);

		u64 nowFileTime = GetSystemTimeAsFileTime();
		u64 forceDeletedCasSize = 0;
		{
			SCOPED_FUTEX(m_forceDeletedCasLock, forceDeletedLock);
			forceDeletedCasSize = m_forceDeletedCas.size();
		}
		for (Bucket* bucket : c.usedBuckets)
		{
			bucket->lastFetchedTime = nowFileTime - m_creationTime; // stamped BEFORE the decrement: a registration held idle for hours has a stale stamp, and the retire sweep may otherwise erase the bucket between the decrement and the reads below
			u32 count = --bucket->activeUseCount;
			if (count)
				continue;
			if (BucketNeedsMaintenance(*bucket, nowFileTime, forceDeletedCasSize))
				QueueBucketMaintenance(*bucket, true); // high priority - hot buckets rarely reach zero clients so don't let the idle window slip away behind other work
		}
		u64 activeCount = m_connections.size();
		log.Appendf(TC(" after %s (%llu active)."), TimeToText(GetTime() - c.connectTime).str, activeCount);
		if (!c.usedBuckets.empty())
			log.Appendf(TC(" Fetched %llu (%llu hits) entries from bucket "), c.fetchEntryCount, c.fetchEntryHitCount).Join(c.usedBuckets, [&](Bucket* bucket) { log.AppendValue(bucket->index); }).Append('.');
		if (!c.storeBuckets.empty())
			log.Appendf(TC(" Stored %llu entries to bucket "), c.storeEntryCount).Join(c.storeBuckets, [&](auto& kv) { log.AppendValue(kv.second.index); });

		if (!c.observer)
		{
			NetworkServer::ClientStats clientStats;
			m_server.GetClientStats(clientStats, clientId);
			ClientHistory history;
			history.id = clientId;
			history.clientVersion = c.clientVersion;
			history.readonly = c.readonly;
			history.connectDurationMs = TimeToMs(GetTime() - c.connectTime);
			history.disconnectTime = GetTime();
			history.storeEntryCount = c.storeEntryCount;
			history.fetchEntryCount = c.fetchEntryCount;
			history.fetchEntryHitCount = c.fetchEntryHitCount;
			history.sendBytes = clientStats.send;
			history.recvBytes = clientStats.recv;
			history.sendQueuePeakBytes = clientStats.sendQueuePeakBytes;
			history.peakConnections = clientStats.peakConnectionCount;
			history.hint = c.hint;
			history.reason = clientStats.disconnectReason;
			history.tcpInfo = c.lastTcpInfo; // last sample seen while connected
			m_clientHistory.insert(m_clientHistory.begin(), history);
			if (m_clientHistory.size() > MaxClientHistory)
				m_clientHistory.resize(MaxClientHistory);
		}

		lock.Leave();

		m_logger.Log(LogEntryType_Info, log);
	}

	CacheServer::ConnectionBucket& CacheServer::GetConnectionBucket(const ConnectionInfo& connectionInfo, BinaryReader& reader, u32* outClientVersion)
	{
		u64 id = reader.Read7BitEncoded();
		u32 bucketVersion = u32(id >> 35u);
		SCOPED_FUTEX(m_connectionsLock, lock);
		auto& connection = m_connections[connectionInfo.GetId()];
		if (outClientVersion)
		{
			++connection.storeEntryCount; // We know this is the store entry call
			*outClientVersion = connection.clientVersion;
		}
		return connection.storeBuckets.try_emplace(id, id, bucketVersion).first->second;
	}

	CacheServer::Bucket& CacheServer::GetBucket(BinaryReader& reader, const tchar* reason)
	{
		u64 id = reader.Read7BitEncoded();
		return GetBucket(id, reason);
		
	}

	CacheServer::Bucket& CacheServer::GetBucket(u64 id, const tchar* reason, bool addCommon, bool stampUse)
	{
		u32 bucketVersion = u32(id >> 35u);
		SCOPED_FUTEX(m_bucketsLock, bucketsLock);
		auto insres = m_buckets.try_emplace(id, id, bucketVersion);
		auto& bucket = insres.first->second;
		if (stampUse) // false only while loading; a boot stamp would make every bucket look freshly used
			bucket.lastFetchedTime = GetSystemTimeAsFileTime() - m_creationTime; // under m_bucketsLock; keeps the reference safe from the retire sweep for a full idle grace
		if (!insres.second)
			return bucket;
		if (addCommon)
			bucket.m_pathTable.AddCommonStringSegments();
		bucket.index = m_nextBucketIndex++; // not map size; retired buckets leave holes and reused indices would alias logs, web rows and the sweep round-robin
		m_logger.Info(TC("Bucket %u created with id %llu and version %u (%s)"), bucket.index, id, bucketVersion, reason);
		return bucket;
	}

	void CacheServer::RegisterBucketUse(Bucket& bucket, u32 clientId, u32 haveSize)
	{
		(void)haveSize; // Note: haveSize > 0 does NOT mean this client already registered; incremental table fetches later in a session also carry it, so always register
		bucket.lastClientId = clientId;
		bucket.lastFetchedTime = GetSystemTimeAsFileTime() - m_creationTime;
		SCOPED_FUTEX(m_connectionsLock, lock);
		auto& conn = m_connections[clientId];
		if (conn.usedBuckets.insert(&bucket).second)
		{
			++bucket.activeUseCount; // Registered before leaving connections lock so a disconnect always decrements symmetrically
			if (!conn.hint.empty())
			{
				SCOPED_FUTEX(bucket.lastClientHintLock, hintLock);
				bucket.lastClientHint = conn.hint;
			}
		}
		lock.Leave();

		// Stall here (without holding the connections lock!) until any running maintenance on this bucket finishes.
		// Registration only prevents maintenance from STARTING (rechecked under the write lock); maintenance that
		// already held the lock exclusively when this connection first touched the bucket must be waited out by
		// EVERY message, not just the registering one - the tables are being rewritten and swapped while it runs.
		// Note this parks the message handler with no response; a stall past the client message timeout (10 min)
		// makes the client time out and drop its cache connection for good, so log stalls to make that visible
		#if UBA_STALL_DIAGNOSTICS
		u64 stallStart = GetTime();
		#endif
		{
			UBA_SET_CURRENT_THREAD_WORK("WaitBucketMaintenance");
			bucket.activeUseLock.EnterRead();
		}
		auto readLockGuard = MakeGuard([&]() { bucket.activeUseLock.LeaveRead(); });
		#if UBA_STALL_DIAGNOSTICS
		u64 stallTime = GetTime() - stallStart;
		if (TimeToMs(stallTime) > 1000)
			m_logger.Info(TC("Client %u message stalled %s behind maintenance on bucket %u"), clientId, TimeToText(stallTime).str, bucket.index);
		#endif
	}

	u32 CacheServer::GetMaintenanceWorkerCount()
	{
		u32 workerCount = Min(m_server.GetWorkerCount(), GetLogicalProcessorCount()); // maintenance is cpu bound; the server worker count is sized for rpc and can be far larger than the core count
		return workerCount > 0 ? workerCount - 1 : 0;
	}

	u32 CacheServer::GetBucketWorkerCount()
	{
		return Min(GetMaintenanceWorkerCount(), u32(m_buckets.size()));
	}

	bool IsReadOnly(const ConnectionInfo& connectionInfo)
	{
		return connectionInfo.GetCryptoUserData() != 0;
	}

	UBA_NOINLINE bool CacheServer::HandleMessage(const ConnectionInfo& connectionInfo, u8 messageType, BinaryReader& reader, BinaryWriter& writer)
	{
		if (messageType != CacheMessageType_Connect && messageType != CacheMessageType_HttpRequest && m_isRunningMaintenance)
			return m_logger.Debug(TC("Can't handle network message %s while running maintenance mode"), ToString(CacheMessageType(messageType)).data).ToFalse();

		switch (messageType)
		{
		case CacheMessageType_Connect:
		{
			u32 clientVersion = reader.ReadU32();
			if (clientVersion < 3 || clientVersion > CacheNetworkVersion)
			{
				++m_versionMismatchCount;
				m_server.SetClientDisconnectReason(connectionInfo.GetId(), TC("Network version mismatch"));
				return m_logger.Error(TC("Different network versions. Client: %u, Server: %u. Disconnecting"), clientVersion, CacheNetworkVersion);
			}

			TString hint;
			if (reader.GetLeft())
				hint = reader.ReadString();
			if (hint.size() > 256) // stored per connection and in client history; wire-controlled, keep bounded
				hint.resize(256);
			bool observer = reader.GetLeft() && reader.ReadBool();

			u64 startTime = GetTime();
			SCOPED_FUTEX(m_connectionsLock, lock);
			if (m_isRunningMaintenance)
			{
				writer.WriteBool(false);
				writer.WriteString(TCV("Running maintenance..."));
				return true;
			}
			writer.WriteBool(true); // Success
			writer.WriteBool(true); // Supports StorageMessageType_FetchSegments
			auto insres = m_connections.try_emplace(connectionInfo.GetId());
			auto& connection = insres.first->second;
			connection.clientVersion = clientVersion;
			connection.connectTime = GetTime();
			connection.hint = hint;
			connection.readonly = IsReadOnly(connectionInfo);
			connection.observer = observer;
			m_peakConnectionCount = Max(m_peakConnectionCount, u32(m_connections.size()));
			m_peakConnectionCountSinceBoot = Max(m_peakConnectionCountSinceBoot.load(), u32(m_connections.size()));
			lock.Leave();

			if (!hint.empty())
				m_server.SetClientName(connectionInfo.GetId(), hint.c_str()); // stamped into network-level warnings (timeouts etc) so they stay attributable after the client leaves the web history

			u64 endTime = GetTime();
			if (TimeToMs(endTime - startTime) > 60*1000)
				m_logger.Warning(TC("Took %s to connect client"), TimeToText(endTime - startTime).str);

			if (insres.second)
			{
				StringBuffer<> logStr;
				logStr.Appendf(TC("Client %u connected"), connectionInfo.GetId());
				if (clientVersion != CacheNetworkVersion)
					logStr.Appendf(TC(" (v%u)"), clientVersion);
				if (IsReadOnly(connectionInfo))
					logStr.Appendf(TC(" (readonly)"));
				if (!hint.empty())
					logStr.Appendf(TC(" %s"), hint.c_str());
				m_logger.Log(LogEntryType_Info, logStr);
			}

			return true;
		}
		case CacheMessageType_StorePathTable:
		{
			if (IsReadOnly(connectionInfo))
				return false;
			GetConnectionBucket(connectionInfo, reader).pathTable.ReadMem(reader, false);
			return true;
		}
		case CacheMessageType_StoreCasTable:
		{
			if (IsReadOnly(connectionInfo))
				return false;
			GetConnectionBucket(connectionInfo, reader).casKeyTable.ReadMem(reader, false);
			return true;
		}
		case CacheMessageType_StoreEntry:
		{
			if (IsReadOnly(connectionInfo))
				return false;
			u32 clientVersion;
			auto& bucket = GetConnectionBucket(connectionInfo, reader, &clientVersion);
			return HandleStoreEntry(bucket, reader, writer, clientVersion, connectionInfo.GetId());
		}
		case CacheMessageType_StoreEntryDone:
			return HandleStoreEntryDone(connectionInfo, reader);

		case CacheMessageType_FetchPathTable:
			return HandleFetchPathTable(reader, writer, connectionInfo.GetId());

		case CacheMessageType_FetchPathTable2:
			return HandleFetchPathTable2(reader, writer, connectionInfo.GetId());

		case CacheMessageType_FetchCasTable:
			return HandleFetchCasTable(reader, writer, connectionInfo.GetId());

		case CacheMessageType_FetchCasTable2:
			return HandleFetchCasTable2(reader, writer, connectionInfo.GetId());

		case CacheMessageType_FetchEntries:
			return HandleFetchEntries(reader, writer, connectionInfo.GetId());

		case CacheMessageType_ExecuteCommand:
			return HandleExecuteCommand(reader, writer);

		case CacheMessageType_ReportUsedEntry:
			return HandleReportUsedEntry(reader, writer, connectionInfo.GetId());

		case CacheMessageType_AddBucketMetadata:
			if (IsReadOnly(connectionInfo))
				return false;
			return HandleAddBucketMetadata(reader, writer, connectionInfo.GetId());

		case CacheMessageType_FetchBucketMetadata:
			return HandleFetchBucketMetadata(reader, writer, connectionInfo.GetId());

		case CacheMessageType_AddMetadata:
			if (IsReadOnly(connectionInfo))
				return false;
			return HandleAddMetadata(reader, writer);

		case CacheMessageType_FetchMetadata:
			return HandleFetchMetadata(reader, writer);

		case CacheMessageType_RequestShutdown:
		{
			TString reason = reader.ReadString();
			m_logger.Info(TC("Shutdown requested. Reason: %s"), reason.empty() ? TC("Unknown") : reason.c_str());
			m_shutdownRequested = true;
			writer.WriteBool(true);
			return true;
		}

		case CacheMessageType_HttpRequest:
			return HandleHttpRequest(reader, writer);

		default:
			return false;
		}
	}

	bool CacheServer::HandleHttpRequest(BinaryReader& reader, BinaryWriter& writer)
	{
		char path[512];
		u64 pathLen = reader.Read7BitEncoded();
		if (pathLen >= sizeof(path))
			return false;
		reader.ReadBytes(path, pathLen);
		path[pathLen] = 0;

		char query[8*1024 + 1]; // can carry hundreds of comma-separated bucket ids
		u64 queryLen = reader.Read7BitEncoded();
		if (queryLen >= sizeof(query))
			return false;
		reader.ReadBytes(query, queryLen);
		query[queryLen] = 0;

		HttpServer::Response response;
		if (m_webRequestHandler)
			m_webRequestHandler(path, query, response);
		else
		{
			response.statusCode = 404;
			response.SetBody("No web handler registered");
		}

		u64 contentTypeLen = strlen(response.contentType);
		if (writer.GetCapacityLeft() < 16 + contentTypeLen + 16 + response.body.size())
		{
			response.statusCode = 500;
			response.body.clear();
		}
		writer.WriteU32(response.statusCode);
		writer.Write7BitEncoded(contentTypeLen);
		writer.WriteBytes(response.contentType, contentTypeLen);
		writer.Write7BitEncoded(response.body.size());
		if (!response.body.empty())
			writer.WriteBytes(response.body.data(), response.body.size());
		return true;
	}

	void CacheServer::SetWebRequestHandler(const HttpServer::RequestHandler& handler)
	{
		m_webRequestHandler = handler;
	}

	void CacheServer::SetVersionInfo(const tchar* version)
	{
		m_versionInfo = version;
	}

	void CacheServer::DisconnectClient(u32 clientId)
	{
		m_logger.Info(TC("Disconnect of client %u requested from web"), clientId);
		m_server.DisconnectClient(clientId, TC("Disconnected from web page"));
	}

	void CacheServer::RemoveClientHistory(u32 clientId)
	{
		SCOPED_FUTEX(m_connectionsLock, lock);
		for (auto it = m_clientHistory.begin(); it != m_clientHistory.end(); ++it)
		{
			if (it->id != clientId)
				continue;
			m_clientHistory.erase(it);
			return;
		}
	}

	void CacheServer::RequestBucketDelete(u64 bucketId)
	{
		SCOPED_FUTEX(m_pendingBucketDeletesLock, lock);
		if (m_pendingBucketDeletes.size() >= 1024) // server can run for months; queue must not grow unbounded if maintenance is disabled
		{
			lock.Leave();
			m_logger.Warning(TC("Delete of bucket %llu ignored. Too many pending bucket deletes (is maintenance disabled?)"), bucketId);
			return;
		}
		m_pendingBucketDeletes.insert(bucketId);
		lock.Leave();
		m_logger.Info(TC("Delete of bucket %llu requested from web. Will be deleted by next maintenance"), bucketId);
		m_forceMaintenance = true;
	}

	void CacheServer::RequestMaintenance()
	{
		m_logger.Info(TC("Maintenance requested from web. Queueing all buckets (each runs when it has zero active clients)"));
		SCOPED_FUTEX(m_bucketsLock, lock);
		for (auto& kv : m_buckets)
			kv.second.forceMaintenance = true;
	}

	void CacheServer::RequestBucketMaintenance(u64 bucketId)
	{
		SCOPED_FUTEX(m_bucketsLock, lock);
		auto findIt = m_buckets.find(bucketId);
		if (findIt == m_buckets.end())
			return;
		m_logger.Info(TC("Maintenance of bucket %u (%llu) requested from web"), findIt->second.index, bucketId);
		findIt->second.forceMaintenance = true;
	}

	void CacheServer::RequestCasValidation()
	{
		m_logger.Info(TC("Cas validation requested from web. Will run on next poll"));
		m_validateCasRequested = true;
	}

	void CacheServer::RequestBadCasDelete()
	{
		Vector<TString> badFiles;
		SCOPED_FUTEX(m_maintenanceHistoryLock, lock);
		badFiles.swap(m_lastCasValidationBadFiles);
		lock.Leave();
		UnorderedSet<CasKey> badKeys;
		for (auto& file : badFiles)
		{
			DeleteFileW(file.c_str());
			const tchar* name = file.c_str();
			if (const tchar* lastSep = TStrrchr(name, PathSeparator))
				name = lastSep + 1;
			CasKey key = CasKeyFromString(name);
			if (key == CasKeyZero)
				continue;
			m_storage.DropCasFile(key, true, TC("BadCasFile"));
			badKeys.insert(key);
		}
		AppendForceDeletedCas(badKeys); // buckets drop entries referencing the deleted cas at their next maintenance
		m_logger.Info(TC("Deleted %llu bad cas files requested from web"), u64(badFiles.size()));
		m_lastCasValidationBad = 0;
	}

	#if UBA_FIND_MEM_LEAK
	u64 CacheServer::RequestMemoryLeakCollection()
	{
		u64 generation = m_server.RequestMemoryLeakCollection();
		m_logger.Info(TC("Requested mimalloc collection generation %llu on every created network worker"), generation);
		return generation;
	}

	void CacheServer::AppendMemoryLeakRuntimeJson(Vector<char>& out, bool includeMimallocBins)
	{
		NetworkServer::MemoryLeakStats stats;
		m_server.GetMemoryLeakStats(stats);
		u64 now = GetTime();
		u64 age = stats.collectStartTime ? now - stats.collectStartTime : 0;
		bool complete = stats.collectRequestedWorkers == stats.collectCompletedWorkers;
		AppendJson(out, "{\"workers\":{\"created\":%u,\"active\":%u,\"available\":%u,\"writeBufferBytes\":%llu,\"messageBufferCapacityBytes\":%llu}", stats.workerCount, stats.activeWorkerCount, stats.availableWorkerCount,
			(unsigned long long)stats.workerWriteBufferBytes, (unsigned long long)stats.workerMessageBufferCapacityBytes);
		AppendJson(out, ",\"workerCollect\":{\"generation\":%llu,\"requested\":%u,\"completed\":%u,\"inProgress\":%s,\"ageMs\":%llu,\"durationMs\":%llu}",
			(unsigned long long)stats.collectGeneration, stats.collectRequestedWorkers, stats.collectCompletedWorkers, complete ? "false" : "true", (unsigned long long)TimeToMs(age), (unsigned long long)TimeToMs(stats.collectDuration));
		auto& handoff = stats.backend;
		AppendJson(out, ",\"threadedSend\":{\"currentAllocatedBytes\":%llu,\"peakAllocatedBytes\":%llu,\"currentBlocks\":%llu,\"peakBlocks\":%llu",
			(unsigned long long)handoff.handoffCurrentBytes, (unsigned long long)handoff.handoffPeakBytes, (unsigned long long)handoff.handoffCurrentBlocks, (unsigned long long)handoff.handoffPeakBlocks);
		AppendJson(out, ",\"totalAllocatedBytes\":%llu,\"totalAllocatedBlocks\":%llu,\"sendThreadFreedBytes\":%llu,\"sendThreadFreedBlocks\":%llu,\"producerFreedBytes\":%llu,\"producerFreedBlocks\":%llu,\"queuedBytes\":%llu,\"peakQueuedBytes\":%llu}",
			(unsigned long long)handoff.handoffTotalAllocatedBytes, (unsigned long long)handoff.handoffTotalAllocatedBlocks, (unsigned long long)handoff.handoffSendThreadFreedBytes, (unsigned long long)handoff.handoffSendThreadFreedBlocks,
			(unsigned long long)handoff.handoffProducerFreedBytes, (unsigned long long)handoff.handoffProducerFreedBlocks, (unsigned long long)handoff.handoffQueuedBytes, (unsigned long long)handoff.handoffPeakQueuedBytes);
		BufferCache::MemoryLeakStats bufferCache;
		m_storage.m_bufferSlots.GetMemoryLeakStats(bufferCache);
		AppendJson(out, ",\"storageBufferCache\":{\"bufferSizeBytes\":%u,\"allocatedSlots\":%llu,\"idleSlots\":%llu,\"inUseSlots\":%llu,\"peakInUseSlots\":%llu,\"allocatedBytes\":%llu}",
			m_storage.m_bufferSlots.m_bufferSize, (unsigned long long)bufferCache.allocatedSlots, (unsigned long long)bufferCache.idleSlots, (unsigned long long)bufferCache.inUseSlots,
			(unsigned long long)bufferCache.peakInUseSlots, (unsigned long long)bufferCache.allocatedBytes);
		AppendJson(out, ",\"zeroRefCandidates\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu},\"cgroup\":",
			(unsigned long long)m_memoryLeakZeroRefCandidateCount.load(std::memory_order_relaxed), (unsigned long long)m_memoryLeakZeroRefCandidateNodeBytes.load(std::memory_order_relaxed), (unsigned long long)m_memoryLeakZeroRefCandidateBucketBytes.load(std::memory_order_relaxed));
		AppendCgroupMemoryLeakJson(out);
		AppendJson(out, ",\"mimalloc\":");
		AppendMimallocMemoryLeakJson(out, includeMimallocBins);
		AppendJson(out, "}");
	}
	#endif

	void CacheServer::WriteStatusJson(Vector<char>& out, bool includeStallDiagnostics)
	{
		bool isRunningMaintenance = m_isRunningMaintenance;
		u64 now = GetTime();

		AppendJson(out, "{\"available\":true,\"statusVersion\":1,\"maintenance\":%s,\"bucketsInMaintenance\":%u", isRunningMaintenance ? "true" : "false", m_bucketsInMaintenance.load());

		char hostname[256] = { 0 };
		StringBuffer<256> computerName;
		if (GetComputerNameW(computerName))
			if (!computerName.Parse(hostname, sizeof(hostname)))
				hostname[0] = 0;
		AppendJson(out, ",\"hostname\":\"");
		AppendJsonEscaped(out, hostname);
		AppendJson(out, "\",\"networkVersion\":%u", CacheNetworkVersion);
		if (!m_versionInfo.empty())
		{
			char versionUtf8[128] = { 0 };
			StringBuffer<128> versionBuf;
			versionBuf.Append(m_versionInfo.c_str(), m_versionInfo.size());
			if (!versionBuf.Parse(versionUtf8, sizeof(versionUtf8)))
				versionUtf8[0] = 0;
			AppendJson(out, ",\"version\":\"");
			AppendJsonEscaped(out, versionUtf8);
			AppendJson(out, "\"");
		}
		AppendJson(out, ",\"serverTimeMs\":%llu,\"uptimeMs\":%llu", (unsigned long long)TimeToMs(now), (unsigned long long)TimeToMs(now - m_bootTime));
		AppendJson(out, ",\"fetchCount\":%llu,\"hitCount\":%llu,\"entryCount\":%llu", (unsigned long long)m_cacheKeyFetchCount.load(), (unsigned long long)m_cacheKeyHitCount.load(), (unsigned long long)m_totalEntryCount.load());
		AppendJson(out, ",\"bucketOverflow\":%s,\"shutdownRequested\":%s", m_bucketIsOverflowing ? "true" : "false", m_shutdownRequested ? "true" : "false");
		AppendJson(out, ",\"msSinceLastMaintenance\":%llu,\"longestMaintenanceMs\":%llu,\"expirationTimeSeconds\":%llu",
			(unsigned long long)(m_lastMaintenance ? TimeToMs(now - m_lastMaintenance) : 0), (unsigned long long)TimeToMs(m_longestMaintenance), (unsigned long long)m_expirationTimeSeconds);
		AppendJson(out, ",\"peakConnectionCount\":%u,\"totalSentBytes\":%llu,\"totalRecvBytes\":%llu", m_peakConnectionCountSinceBoot.load(), (unsigned long long)m_server.GetTotalSentBytes(), (unsigned long long)m_server.GetTotalRecvBytes());
		AppendJson(out, ",\"peakSendBytesPerS\":%llu,\"peakRecvBytesPerS\":%llu", (unsigned long long)m_peakSendBytesPerSecond.load(), (unsigned long long)m_peakRecvBytesPerSecond.load());
		{
			SCOPED_FUTEX(m_forceDeletedCasLock, fdLock);
			AppendJson(out, ",\"forceDeletedTotal\":%llu,\"forceDeletedPending\":%llu", (unsigned long long)m_forceDeletedCasTotal.load(), (unsigned long long)m_forceDeletedCas.size());
		}
		AppendJson(out, ",\"tcpConnectionCount\":%u,\"tcpPeakConnectionCount\":%u,\"clientCount\":%u,\"rpcCount\":%llu,\"workerStalls\":%llu,\"workerStallDepth\":%u,\"workerStallDepthPeak\":%u,\"activeStoreRefs\":%llu", m_server.GetConnectionCount(), m_server.GetPeakConnectionCount(), m_server.GetActiveClientCount(), (unsigned long long)m_server.GetMessageCount(), (unsigned long long)m_server.GetWorkerStallCount(), m_server.GetWorkerStallDepth(), m_server.GetWorkerStallDepthPeak(), (unsigned long long)m_storage.GetActiveStoreRefCount());

		if (includeStallDiagnostics)
		{
			#if UBA_STALL_DIAGNOSTICS
			m_server.EnableStallDiagnostics(10 * 1000); // each poll extends the window, so sampling stops shortly after the page stops asking
			AppendJson(out, ",\"stallSamples\":%llu,\"stallWork\":[", (unsigned long long)m_server.GetStallSampleCount());
			bool firstStallWork = true;
			m_server.TraverseStallWork([&](const tchar* name, u64 count)
				{
					char nameUtf8[128];
					StringBuffer<128> nameBuf(name);
					if (!nameBuf.Parse(nameUtf8, sizeof(nameUtf8)))
						nameUtf8[0] = 0;
					AppendJson(out, "%s{\"n\":\"", firstStallWork ? "" : ",");
					AppendJsonEscaped(out, nameUtf8);
					AppendJson(out, "\",\"c\":%llu}", (unsigned long long)count);
					firstStallWork = false;
				});
			AppendJson(out, "]");
			#endif
		}

		if (u64 validationTime = m_lastCasValidationTime)
			AppendJson(out, ",\"casValidation\":{\"agoMs\":%llu,\"durationMs\":%llu,\"bad\":%llu,\"total\":%llu}",
				(unsigned long long)TimeToMs(now - validationTime), (unsigned long long)m_lastCasValidationDurationMs.load(), (unsigned long long)m_lastCasValidationBad.load(), (unsigned long long)m_lastCasValidationTotal.load());

		AppendJson(out, ",\"errors\":{\"messages\":%llu,\"timeouts\":%llu,\"corruptStores\":%llu,\"versionMismatches\":%llu,\"fetchFails\":%llu,\"cryptoMismatches\":%llu}",
			(unsigned long long)m_server.GetMessageErrorCount(), (unsigned long long)m_server.GetTimeoutCount(), (unsigned long long)m_corruptStoreRejects.load(), (unsigned long long)m_versionMismatchCount.load(), (unsigned long long)m_storage.m_fetchFailCount.load(), (unsigned long long)m_server.GetCryptoMismatchCount());
		AppendJson(out, ",\"memoryBytes\":%llu,\"diskFreeBytes\":%llu", (unsigned long long)GetProcessMemoryUsage(m_logger), (unsigned long long)GetDiskFreeBytes(m_rootDir.data));

		u64 mapCount = 0, mapCountMax = 0;
		if (GetMemoryMapCounts(mapCount, mapCountMax))
			AppendJson(out, ",\"memoryMapCount\":%llu,\"memoryMapMax\":%llu", (unsigned long long)mapCount, (unsigned long long)mapCountMax);

		#if UBA_FIND_MEM_LEAK
		AppendJson(out, ",\"memoryLeak\":");
		AppendMemoryLeakRuntimeJson(out, false);
		#endif

		u64 cpuTotal = 0, cpuIdle = 0, cpuIoWait = ~0ull;
		if (GetCpuTime(cpuTotal, cpuIdle, &cpuIoWait))
		{
			AppendJson(out, ",\"cpuTotal\":%llu,\"cpuIdle\":%llu,\"cpuCount\":%u", (unsigned long long)cpuTotal, (unsigned long long)cpuIdle, GetLogicalProcessorCount());
			if (cpuIoWait != ~0ull)
				AppendJson(out, ",\"cpuIoWait\":%llu", (unsigned long long)cpuIoWait);
		}

		NicThrottleCounter throttleCounters[32];
		if (u32 throttleCount = GetNicThrottleCounters(throttleCounters, 32))
		{
			AppendJson(out, ",\"nicThrottles\":[");
			for (u32 i = 0; i != throttleCount; ++i)
			{
				auto& c = throttleCounters[i];
				AppendJson(out, "%s{\"if\":\"%s\",\"name\":\"%s\",\"value\":%llu}", i ? "," : "", c.interfaceName, c.name, (unsigned long long)c.value);
			}
			AppendJson(out, "]");
		}

		if (!isRunningMaintenance) // maintenance holds storage/bucket locks for long times; skip details
		{
			SCOPED_READ_LOCK(m_storage.m_casLookupLock, lookupLock);
			u64 casCount = m_storage.m_casLookup.size();
			lookupLock.Leave();

			SCOPED_FUTEX(m_storage.m_accessLock, accessLock);
			u64 casTotalBytes = m_storage.m_casTotalBytes;
			u64 trackedDeleteCount = m_storage.m_trackedDeletes->size();
			accessLock.Leave();

			SCOPED_FUTEX_READ(m_bucketsLock, bucketsLock);
			u64 bucketCount = m_buckets.size();
			u32 maxPathTable = 0;
			u32 maxKeyTable = 0;
			for (auto& kv : m_buckets)
			{
				maxPathTable = Max(maxPathTable, kv.second.m_pathTable.GetSize());
				maxKeyTable = Max(maxKeyTable, kv.second.m_casKeyTable.GetSize());
			}
			bucketsLock.Leave();

			AppendJson(out, ",\"details\":{\"casTotalBytes\":%llu,\"casCapacityBytes\":%llu,\"casCount\":%llu,\"trackedDeleteCount\":%llu", (unsigned long long)casTotalBytes, (unsigned long long)m_storage.GetStorageCapacity(), (unsigned long long)casCount, (unsigned long long)trackedDeleteCount);
			AppendJson(out, ",\"bucketCount\":%llu,\"maxPathTableSize\":%u,\"maxKeyTableSize\":%u", (unsigned long long)bucketCount, maxPathTable, maxKeyTable);

			StorageImpl::CasGcStats gc;
			{
				SCOPED_FUTEX(m_casGcStatsLock, statsLock);
				gc = m_casGcStats;
			}
			if (u64 snapshotTime = gc.snapshotTime)
			{
				AppendJson(out, ",\"casGc\":{\"ageMs\":%llu,\"durationMs\":%llu,\"preSweepNodes\":%llu,\"verifiedExists\":%llu,\"verifiedMissing\":%llu,\"unverifiedExists\":%llu,\"tombstones\":%llu",
					(unsigned long long)TimeToMs(GetTime() - snapshotTime), (unsigned long long)TimeToMs(gc.duration), (unsigned long long)gc.totalNodes, (unsigned long long)gc.verifiedExistsNodes, (unsigned long long)gc.verifiedMissingNodes, (unsigned long long)gc.unverifiedExistsNodes, (unsigned long long)gc.tombstoneNodes);
				AppendJson(out, ",\"beingWritten\":%llu,\"transferRefNodes\":%llu,\"transferRefs\":%llu,\"cacheRefNodes\":%llu,\"cacheRefs\":%llu,\"memoryHandleNodes\":%llu,\"candidates\":%llu,\"emptyRemoved\":%llu}",
					(unsigned long long)gc.beingWrittenNodes, (unsigned long long)gc.transferRefNodes, (unsigned long long)gc.transferRefs, (unsigned long long)gc.cacheRefNodes, (unsigned long long)gc.cacheRefs, (unsigned long long)gc.memoryHandleNodes, (unsigned long long)gc.candidateNodes, (unsigned long long)gc.emptyNodesRemoved);
			}
			AppendJson(out, "}");
		}

		AppendJson(out, "}");
	}

	#if UBA_FIND_MEM_LEAK
	void CacheServer::WriteMemoryLeakJson(Vector<char>& out)
	{
		struct VectorStats
		{
			u64 containerCount = 0;
			u64 nonEmptyCount = 0;
			u64 logicalBytes = 0;
			u64 capacityBytes = 0;
		};
		struct CacheStats
		{
			u64 bucketCount = 0;
			u64 lookupCount = 0;
			u64 lookupNodeBytes = 0;
			u64 lookupBucketBytes = 0;
			u64 entryCount = 0;
			u64 entryNodeBytes = 0;
			VectorStats sharedInputOffsets;
			VectorStats sharedLogLines;
			VectorStats sharedInputRanges;
			VectorStats extraInputOffsets;
			VectorStats outputOffsets;
			VectorStats inputRefs;
			VectorStats logLines;
			CompactTableMemoryLeakStats pathTables;
			CompactTableMemoryLeakStats casKeyTables;
		};

		auto addVector = [](VectorStats& stats, const Vector<u8>& value)
			{
				++stats.containerCount;
				stats.nonEmptyCount += value.empty() ? 0 : 1;
				stats.logicalBytes += value.size();
				stats.capacityBytes += value.capacity();
			};
		auto addTable = [](CompactTableMemoryLeakStats& total, const CompactTableMemoryLeakStats& value)
			{
				total.dataLogicalBytes += value.dataLogicalBytes;
				total.dataCommittedBytes += value.dataCommittedBytes;
				total.dataReservedBytes += value.dataReservedBytes;
				total.lookupCount += value.lookupCount;
				total.lookupCapacity += value.lookupCapacity;
				total.lookupAllocatedBytes += value.lookupAllocatedBytes;
				total.lookupCommittedBytes += value.lookupCommittedBytes;
				total.lookupReservedBytes += value.lookupReservedBytes;
				total.secondaryLookupCount += value.secondaryLookupCount;
				total.secondaryLookupCapacity += value.secondaryLookupCapacity;
				total.secondaryLookupAllocatedBytes += value.secondaryLookupAllocatedBytes;
				total.secondaryLookupCommittedBytes += value.secondaryLookupCommittedBytes;
				total.secondaryLookupReservedBytes += value.secondaryLookupReservedBytes;
				total.auxiliaryContainerCount += value.auxiliaryContainerCount;
				total.auxiliaryEntryCount += value.auxiliaryEntryCount;
				total.auxiliaryAllocatedBytes += value.auxiliaryAllocatedBytes;
			};

		u64 processMemoryBefore = GetProcessMemoryUsage(m_logger);
		u64 scanStart = GetTime();
		CacheStats cache;
		{
			SCOPED_FUTEX_READ(m_bucketsLock, bucketsLock);
			cache.bucketCount = m_buckets.size();
			for (auto& bucketIt : m_buckets)
			{
				Bucket& bucket = bucketIt.second;
				bucket.activeUseLock.EnterRead(); // prevents table/entry swaps while the diagnostic walks this bucket
				auto useGuard = MakeGuard([&]() { bucket.activeUseLock.LeaveRead(); });
				{
					SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lookupLock);
					cache.lookupCount += bucket.m_cacheEntryLookup.size();
					cache.lookupNodeBytes += bucket.m_cacheEntryLookup.GetMemoryLeakNodeBytes();
					cache.lookupBucketBytes += bucket.m_cacheEntryLookup.GetMemoryLeakBucketBytes();
					for (auto& lookupIt : bucket.m_cacheEntryLookup)
					{
						CacheEntries& entries = lookupIt.second;
						SCOPED_READ_LOCK(entries.lock, entriesLock);
						addVector(cache.sharedInputOffsets, entries.sharedInputCasKeyOffsets);
						addVector(cache.sharedLogLines, entries.sharedLogLines);
						cache.entryCount += entries.entries.size();
						cache.entryNodeBytes += entries.entries.GetMemoryLeakNodeBytes();
						for (const CacheEntry& entry : entries.entries)
						{
							addVector(cache.sharedInputRanges, entry.sharedInputCasKeyOffsetRanges);
							addVector(cache.extraInputOffsets, entry.extraInputCasKeyOffsets);
							addVector(cache.outputOffsets, entry.outputCasKeyOffsets);
							addVector(cache.inputRefs, entry.inputCasRefs);
							addVector(cache.logLines, entry.logLines);
						}
					}
				}
				CompactTableMemoryLeakStats table;
				bucket.m_pathTable.GetMemoryLeakStats(table);
				addTable(cache.pathTables, table);
				bucket.m_casKeyTable.GetMemoryLeakStats(table);
				addTable(cache.casKeyTables, table);
			}
		}

		u64 casCount = 0, casNodeBytes = 0, casBucketBytes = 0;
		{
			SCOPED_READ_LOCK(m_storage.m_casLookupLock, lock);
			casCount = m_storage.m_casLookup.size();
			casNodeBytes = m_storage.m_casLookup.GetMemoryLeakNodeBytes();
			casBucketBytes = m_storage.m_casLookup.GetMemoryLeakBucketBytes();
		}
		u64 fileCount = 0, fileNodeBytes = 0, fileBucketBytes = 0;
		{
			SCOPED_READ_LOCK(m_storage.m_fileTableLookupLock, lock);
			fileCount = m_storage.m_fileTableLookup.size();
			fileNodeBytes = m_storage.m_fileTableLookup.GetMemoryLeakNodeBytes();
			fileBucketBytes = m_storage.m_fileTableLookup.GetMemoryLeakBucketBytes();
		}
		u64 trackedDeleteCount = 0, trackedDeleteNodeBytes = 0, trackedDeleteBucketBytes = 0;
		{
			SCOPED_FUTEX(m_storage.m_accessLock, lock);
			trackedDeleteCount = m_storage.m_trackedDeletes->size();
			trackedDeleteNodeBytes = m_storage.m_trackedDeletes->GetMemoryLeakNodeBytes();
			trackedDeleteBucketBytes = m_storage.m_trackedDeletes->GetMemoryLeakBucketBytes();
		}
		u64 forceDeletedCount = 0, forceDeletedCapacityBytes = 0;
		{
			SCOPED_FUTEX(m_forceDeletedCasLock, lock);
			forceDeletedCount = m_forceDeletedCas.size();
			forceDeletedCapacityBytes = m_forceDeletedCas.capacity() * sizeof(CasKey);
		}
		BufferCache::MemoryLeakStats bufferCache;
		m_storage.m_bufferSlots.GetMemoryLeakStats(bufferCache);
		StorageServer::MemoryLeakStats storageServer;
		m_storage.GetMemoryLeakStats(storageServer);
		NetworkServer::MemoryLeakStats network;
		m_server.GetMemoryLeakStats(network);
		u64 zeroRefCandidateCount = m_memoryLeakZeroRefCandidateCount.load(std::memory_order_relaxed);
		u64 zeroRefCandidateNodeBytes = m_memoryLeakZeroRefCandidateNodeBytes.load(std::memory_order_relaxed);
		u64 zeroRefCandidateBucketBytes = m_memoryLeakZeroRefCandidateBucketBytes.load(std::memory_order_relaxed);

		u64 vectorCapacityBytes = cache.sharedInputOffsets.capacityBytes + cache.sharedLogLines.capacityBytes + cache.sharedInputRanges.capacityBytes + cache.extraInputOffsets.capacityBytes + cache.outputOffsets.capacityBytes + cache.inputRefs.capacityBytes + cache.logLines.capacityBytes;
		auto tableAllocatedBytes = [](const CompactTableMemoryLeakStats& table)
			{
				return table.dataLogicalBytes + table.lookupAllocatedBytes + table.secondaryLookupAllocatedBytes + table.auxiliaryAllocatedBytes;
			};
		auto containerAllocatedBytes = [](const StorageServer::MemoryLeakStats::Container& container)
			{
				return container.nodeBytes + container.bucketBytes;
			};
		u64 knownLiveBytes = cache.lookupNodeBytes + cache.lookupBucketBytes + cache.entryNodeBytes + vectorCapacityBytes + tableAllocatedBytes(cache.pathTables) + tableAllocatedBytes(cache.casKeyTables)
			+ casNodeBytes + casBucketBytes + fileNodeBytes + fileBucketBytes + trackedDeleteNodeBytes + trackedDeleteBucketBytes + forceDeletedCapacityBytes
			+ zeroRefCandidateNodeBytes + zeroRefCandidateBucketBytes + bufferCache.allocatedBytes + bufferCache.pointerCapacityBytes + network.workerWriteBufferBytes + network.workerMessageBufferCapacityBytes + network.backend.handoffCurrentBytes
			+ containerAllocatedBytes(storageServer.waitEntries) + containerAllocatedBytes(storageServer.activeStores) + containerAllocatedBytes(storageServer.activeFetches)
			+ containerAllocatedBytes(storageServer.activeRefClients) + containerAllocatedBytes(storageServer.proxies) + containerAllocatedBytes(storageServer.connectionInfo)
			+ storageServer.activeRefListNodeBytes + storageServer.availableIdCapacityBytes + storageServer.proxyFailedClientNodeBytes + storageServer.proxyFailedClientBucketBytes
			+ storageServer.proxyStringCapacityBytes + storageServer.connectionInfoStringCapacityBytes;
		u64 scanDuration = GetTime() - scanStart;
		u64 processMemoryAfter = GetProcessMemoryUsage(m_logger);

		AppendJson(out, "{\"processMemoryBeforeBytes\":%llu,\"processMemoryAfterBytes\":%llu,\"scanDurationMs\":%llu,\"knownLiveAllocatedBytes\":%llu",
			(unsigned long long)processMemoryBefore, (unsigned long long)processMemoryAfter, (unsigned long long)TimeToMs(scanDuration), (unsigned long long)knownLiveBytes);
		AppendJson(out, ",\"cache\":{\"bucketCount\":%llu,\"lookup\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu},\"entryList\":{\"count\":%llu,\"nodeBytes\":%llu}",
			(unsigned long long)cache.bucketCount, (unsigned long long)cache.lookupCount, (unsigned long long)cache.lookupNodeBytes, (unsigned long long)cache.lookupBucketBytes, (unsigned long long)cache.entryCount, (unsigned long long)cache.entryNodeBytes);
		AppendJson(out, ",\"vectors\":{");
		auto appendVector = [&](const char* name, const VectorStats& stats, bool first)
			{
				AppendJson(out, "%s\"%s\":{\"containers\":%llu,\"nonEmpty\":%llu,\"logicalBytes\":%llu,\"capacityBytes\":%llu}", first ? "" : ",", name,
					(unsigned long long)stats.containerCount, (unsigned long long)stats.nonEmptyCount, (unsigned long long)stats.logicalBytes, (unsigned long long)stats.capacityBytes);
			};
		appendVector("sharedInputOffsets", cache.sharedInputOffsets, true);
		appendVector("sharedLogLines", cache.sharedLogLines, false);
		appendVector("sharedInputRanges", cache.sharedInputRanges, false);
		appendVector("extraInputOffsets", cache.extraInputOffsets, false);
		appendVector("outputOffsets", cache.outputOffsets, false);
		appendVector("inputRefs", cache.inputRefs, false);
		appendVector("logLines", cache.logLines, false);
		AppendJson(out, "}");
		auto appendTable = [&](const char* name, const CompactTableMemoryLeakStats& table)
			{
				AppendJson(out, ",\"%s\":{\"dataLogicalBytes\":%llu,\"dataCommittedBytes\":%llu,\"dataReservedBytes\":%llu", name, (unsigned long long)table.dataLogicalBytes, (unsigned long long)table.dataCommittedBytes, (unsigned long long)table.dataReservedBytes);
				AppendJson(out, ",\"lookupCount\":%llu,\"lookupCapacity\":%llu,\"lookupAllocatedBytes\":%llu,\"lookupCommittedBytes\":%llu,\"lookupReservedBytes\":%llu",
					(unsigned long long)table.lookupCount, (unsigned long long)table.lookupCapacity, (unsigned long long)table.lookupAllocatedBytes, (unsigned long long)table.lookupCommittedBytes, (unsigned long long)table.lookupReservedBytes);
				AppendJson(out, ",\"secondaryLookupCount\":%llu,\"secondaryLookupCapacity\":%llu,\"secondaryLookupAllocatedBytes\":%llu,\"secondaryLookupCommittedBytes\":%llu,\"secondaryLookupReservedBytes\":%llu",
					(unsigned long long)table.secondaryLookupCount, (unsigned long long)table.secondaryLookupCapacity, (unsigned long long)table.secondaryLookupAllocatedBytes, (unsigned long long)table.secondaryLookupCommittedBytes, (unsigned long long)table.secondaryLookupReservedBytes);
				AppendJson(out, ",\"auxiliaryContainers\":%llu,\"auxiliaryEntries\":%llu,\"auxiliaryAllocatedBytes\":%llu}",
					(unsigned long long)table.auxiliaryContainerCount, (unsigned long long)table.auxiliaryEntryCount, (unsigned long long)table.auxiliaryAllocatedBytes);
			};
		appendTable("pathTables", cache.pathTables);
		appendTable("casKeyTables", cache.casKeyTables);
		AppendJson(out, "}");
		AppendJson(out, ",\"storage\":{\"cas\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu},\"files\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu},\"trackedDeletes\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu}",
			(unsigned long long)casCount, (unsigned long long)casNodeBytes, (unsigned long long)casBucketBytes, (unsigned long long)fileCount, (unsigned long long)fileNodeBytes, (unsigned long long)fileBucketBytes,
			(unsigned long long)trackedDeleteCount, (unsigned long long)trackedDeleteNodeBytes, (unsigned long long)trackedDeleteBucketBytes);
		AppendJson(out, ",\"bufferCache\":{\"bufferSizeBytes\":%u,\"allocatedSlots\":%llu,\"idleSlots\":%llu,\"inUseSlots\":%llu,\"peakInUseSlots\":%llu,\"allocatedBytes\":%llu,\"pointerCapacityBytes\":%llu}",
			m_storage.m_bufferSlots.m_bufferSize, (unsigned long long)bufferCache.allocatedSlots, (unsigned long long)bufferCache.idleSlots, (unsigned long long)bufferCache.inUseSlots,
			(unsigned long long)bufferCache.peakInUseSlots, (unsigned long long)bufferCache.allocatedBytes, (unsigned long long)bufferCache.pointerCapacityBytes);
		auto appendStorageContainer = [&](const char* name, const StorageServer::MemoryLeakStats::Container& container, bool first)
			{
				AppendJson(out, "%s\"%s\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu}", first ? "" : ",", name,
					(unsigned long long)container.count, (unsigned long long)container.nodeBytes, (unsigned long long)container.bucketBytes);
			};
		AppendJson(out, ",\"server\":{");
		appendStorageContainer("waitEntries", storageServer.waitEntries, true);
		appendStorageContainer("activeStores", storageServer.activeStores, false);
		appendStorageContainer("activeFetches", storageServer.activeFetches, false);
		appendStorageContainer("activeRefClients", storageServer.activeRefClients, false);
		appendStorageContainer("proxies", storageServer.proxies, false);
		appendStorageContainer("connectionInfo", storageServer.connectionInfo, false);
		AppendJson(out, ",\"activeRefLists\":{\"entries\":%llu,\"nodeBytes\":%llu},\"availableIds\":{\"count\":%llu,\"capacityBytes\":%llu}",
			(unsigned long long)storageServer.activeRefListEntries, (unsigned long long)storageServer.activeRefListNodeBytes,
			(unsigned long long)storageServer.availableIdCount, (unsigned long long)storageServer.availableIdCapacityBytes);
		AppendJson(out, ",\"proxyAux\":{\"failedClients\":%llu,\"failedClientNodeBytes\":%llu,\"failedClientBucketBytes\":%llu,\"stringCapacityBytes\":%llu},\"connectionInfoStringCapacityBytes\":%llu}}",
			(unsigned long long)storageServer.proxyFailedClientCount, (unsigned long long)storageServer.proxyFailedClientNodeBytes,
			(unsigned long long)storageServer.proxyFailedClientBucketBytes, (unsigned long long)storageServer.proxyStringCapacityBytes,
			(unsigned long long)storageServer.connectionInfoStringCapacityBytes);
		AppendJson(out, ",\"forceDeleted\":{\"count\":%llu,\"capacityBytes\":%llu},\"zeroRefCandidates\":{\"count\":%llu,\"nodeBytes\":%llu,\"bucketBytes\":%llu},\"runtime\":",
			(unsigned long long)forceDeletedCount, (unsigned long long)forceDeletedCapacityBytes, (unsigned long long)zeroRefCandidateCount, (unsigned long long)zeroRefCandidateNodeBytes, (unsigned long long)zeroRefCandidateBucketBytes);
		AppendMemoryLeakRuntimeJson(out, true);
		AppendJson(out, "}");
	}
	#endif

	void CacheServer::WriteClientsJson(Vector<char>& out, u32 maxHistory)
	{
		if (m_isRunningMaintenance)
		{
			AppendJson(out, "{\"maintenance\":true,\"clients\":[]}");
			return;
		}

		u64 now = GetTime();
		AppendJson(out, "{\"maintenance\":false,\"clients\":[");

		SCOPED_FUTEX(m_connectionsLock, connectionsLock);
		bool isFirst = true;
		for (auto& kv : m_connections)
		{
			auto& connection = kv.second;
			NetworkServer::ClientStats clientStats;
			m_server.GetClientStats(clientStats, kv.first, true);

			char hintUtf8[512];
			StringBuffer<256> hintBuf;
			hintBuf.Append(connection.hint.c_str(), connection.hint.size());
			if (!hintBuf.Parse(hintUtf8, sizeof(hintUtf8)))
				hintUtf8[0] = 0;

			AppendJson(out, "%s{\"id\":%u,\"active\":true,\"version\":%u,\"connectedMs\":%llu", isFirst ? "" : ",", kv.first, connection.clientVersion, (unsigned long long)TimeToMs(now - connection.connectTime));
			AppendJson(out, ",\"storeCount\":%llu,\"fetchCount\":%llu,\"hitCount\":%llu,\"readonly\":%s",
				(unsigned long long)connection.storeEntryCount, (unsigned long long)connection.fetchEntryCount, (unsigned long long)connection.fetchEntryHitCount, connection.readonly ? "true" : "false");
			char reasonUtf8[128] = { 0 };
			if (!clientStats.disconnectReason.empty())
			{
				StringBuffer<128> reasonBuf(clientStats.disconnectReason.c_str());
				if (!reasonBuf.Parse(reasonUtf8, sizeof(reasonUtf8)))
					reasonUtf8[0] = 0;
			}

			auto& ti = clientStats.tcpInfo;
			if (ti.valid)
			{
				connection.lastTcpInfo = ti; // remember for when this client disconnects
				AppendJson(out, ",\"rttUs\":%u,\"mss\":%u,\"cwndBytes\":%llu,\"sndWndBytes\":%llu,\"busyUs\":%llu,\"rwndLimitedUs\":%llu,\"sndbufLimitedUs\":%llu,\"retrans\":%llu,\"timestamps\":%s",
					ti.rttUs, ti.mss, (unsigned long long)ti.cwndBytes, (unsigned long long)ti.sndWndBytes, (unsigned long long)ti.busyTimeUs, (unsigned long long)ti.rwndLimitedUs, (unsigned long long)ti.sndbufLimitedUs, (unsigned long long)ti.totalRetrans, ti.timestampsEnabled ? "true" : "false");
			}

			AppendJson(out, ",\"sendQueuePeakBytes\":%llu", (unsigned long long)clientStats.sendQueuePeakBytes);
			AppendJson(out, ",\"sentBytes\":%llu,\"recvBytes\":%llu,\"tcpConnections\":%u,\"message\":\"%s\",\"hint\":\"", (unsigned long long)clientStats.send, (unsigned long long)clientStats.recv, clientStats.connectionCount, reasonUtf8);
			AppendJsonEscaped(out, hintUtf8);
			AppendJson(out, "\"}");
			isFirst = false;
		}

		u32 historyCount = 0;
		for (auto& history : m_clientHistory)
		{
			if (historyCount++ == maxHistory)
				break;

			char hintUtf8[512];
			StringBuffer<256> hintBuf;
			hintBuf.Append(history.hint.c_str(), history.hint.size());
			if (!hintBuf.Parse(hintUtf8, sizeof(hintUtf8)))
				hintUtf8[0] = 0;

			AppendJson(out, "%s{\"id\":%u,\"active\":false,\"version\":%u,\"connectedMs\":%llu,\"disconnectedMs\":%llu", isFirst ? "" : ",", history.id, history.clientVersion, (unsigned long long)history.connectDurationMs, (unsigned long long)TimeToMs(now - history.disconnectTime));
			AppendJson(out, ",\"storeCount\":%llu,\"fetchCount\":%llu,\"hitCount\":%llu,\"readonly\":%s",
				(unsigned long long)history.storeEntryCount, (unsigned long long)history.fetchEntryCount, (unsigned long long)history.fetchEntryHitCount, history.readonly ? "true" : "false");
			char reasonUtf8[128] = { 0 };
			if (!history.reason.empty())
			{
				StringBuffer<128> reasonBuf(history.reason.c_str());
				if (!reasonBuf.Parse(reasonUtf8, sizeof(reasonUtf8)))
					reasonUtf8[0] = 0;
			}

			auto& hti = history.tcpInfo;
			if (hti.valid)
				AppendJson(out, ",\"rttUs\":%u,\"mss\":%u,\"cwndBytes\":%llu,\"sndWndBytes\":%llu,\"busyUs\":%llu,\"rwndLimitedUs\":%llu,\"sndbufLimitedUs\":%llu,\"retrans\":%llu,\"timestamps\":%s",
					hti.rttUs, hti.mss, (unsigned long long)hti.cwndBytes, (unsigned long long)hti.sndWndBytes, (unsigned long long)hti.busyTimeUs, (unsigned long long)hti.rwndLimitedUs, (unsigned long long)hti.sndbufLimitedUs, (unsigned long long)hti.totalRetrans, hti.timestampsEnabled ? "true" : "false");

			AppendJson(out, ",\"sendQueuePeakBytes\":%llu", (unsigned long long)history.sendQueuePeakBytes);
			AppendJson(out, ",\"sentBytes\":%llu,\"recvBytes\":%llu,\"tcpConnections\":%u,\"message\":\"%s\",\"hint\":\"", (unsigned long long)history.sendBytes, (unsigned long long)history.recvBytes, history.peakConnections, reasonUtf8);
			AppendJsonEscaped(out, hintUtf8);
			AppendJson(out, "\"}");
			isFirst = false;
		}
		u64 totalHistory = m_clientHistory.size();
		connectionsLock.Leave();

		AppendJson(out, "],\"totalHistory\":%llu}", (unsigned long long)totalHistory);
	}

	void CacheServer::WriteBucketsJson(Vector<char>& out, u32 maxCount, const char* sortKey, bool descending, bool problemsOnly)
	{
		struct BucketSnap
		{
			u64 id;
			u32 index;
			u32 version = 0;
			u64 keys = 0;
			u64 entries = 0;
			u64 entrySize = 0;
			u64 pathCount = 0;
			u64 pathSize = 0;
			u64 keyCount = 0;
			u64 keySize = 0;
			u64 lastUsedAgoMs = 0;
			u64 lastFullMaintenanceAgoMs = 0;
			u64 fullWantedForMs = 0;
			u64 retentionMs = 0;
			u64 squeezeAgoMs = 0;
			u64 squeezeCount = 0;
			u64 lastExpirationSeconds = 0;
			u64 storedCasBytes = 0;
			u64 largestEntryCasBytes = 0;
			u32 metadataCount = 0;
			u32 used = 0;
			u32 lastClientId = 0;
			TString lastClientHint;
			bool inMaintenance = false;
			bool overCap = false;
			bool everExpired = false;
			bool usedIsSave = false;
		};
		Vector<BucketSnap> bucketSnaps;
		u64 nowFileTime = GetSystemTimeAsFileTime();

		auto agoMs = [&](u64 relativeFileTime) -> u64
			{
				if (relativeFileTime && m_creationTime + relativeFileTime < nowFileTime)
					return TimeToMs(GetFileTimeAsTime(nowFileTime - (m_creationTime + relativeFileTime)));
				return 0;
			};

		SCOPED_FUTEX_READ(m_bucketsLock, bucketsLock);
		bucketSnaps.reserve(m_buckets.size());
		for (auto& kv : m_buckets)
		{
			Bucket& bucket = kv.second;
			BucketSnap& snap = bucketSnaps.emplace_back();
			snap.id = kv.first;
			snap.index = bucket.index;
			snap.used = bucket.activeUseCount;
			snap.lastClientId = bucket.lastClientId;
			{
				SCOPED_FUTEX(bucket.lastClientHintLock, hintLock);
				snap.lastClientHint = bucket.lastClientHint;
			}
			{
				SCOPED_FUTEX(bucket.metadataLock, metadataLock);
				snap.metadataCount = u32(bucket.metadata.size());
			}
			snap.lastFullMaintenanceAgoMs = agoMs(bucket.lastFullMaintenanceTime);
			snap.fullWantedForMs = agoMs(bucket.fullMaintenanceWantedSince);
			snap.squeezeAgoMs = agoMs(bucket.lastSqueezeTime);
			snap.squeezeCount = bucket.lastSqueezeCount;
			snap.everExpired = bucket.lastAgeDeleteTime != 0;
			snap.lastExpirationSeconds = bucket.lastExpirationSeconds;
			snap.storedCasBytes = bucket.storedCasBytes;
			snap.largestEntryCasBytes = bucket.largestEntryCasBytes;
			if (bucket.isRunningMaintenance) // tables may be mid-swap; only stable fields for this row
			{
				snap.inMaintenance = true;
				continue;
			}
			snap.version = bucket.m_pathTable.GetVersion();
			snap.entries = bucket.totalEntryCount;
			snap.entrySize = bucket.totalEntrySize;
			snap.pathCount = bucket.m_pathTable.GetPathCount();
			snap.pathSize = bucket.m_pathTable.GetSize();
			snap.keyCount = bucket.m_casKeyTable.GetKeyCount();
			snap.keySize = bucket.m_casKeyTable.GetSize();
			snap.retentionMs = agoMs(bucket.oldestUsedTime); // longest-unused entry age = measured retention; zeroed mid-scan so only read below the maintenance bail-out
			snap.overCap = m_bucketCasTableMaxSize && snap.keySize >= m_bucketCasTableMaxSize;
			u64 lastUsed = Max(bucket.lastUsedTime.load(), bucket.lastFetchedTime.load()); // file time relative db creation; fetches count as use
			if (!lastUsed)
			{
				lastUsed = bucket.lastSavedTime; // loaded but untouched this session; fall back to last save, then db age
				snap.usedIsSave = lastUsed != 0; // shown as 'saved X ago' - explains why Last client is empty (client id is not persisted)
			}
			if (lastUsed && m_creationTime + lastUsed < nowFileTime)
				snap.lastUsedAgoMs = TimeToMs(GetFileTimeAsTime(nowFileTime - (m_creationTime + lastUsed)));
			else
				snap.lastUsedAgoMs = m_creationTime < nowFileTime ? TimeToMs(GetFileTimeAsTime(nowFileTime - m_creationTime)) : 1;
			{
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, entryLock);
				snap.keys = bucket.m_cacheEntryLookup.size();
			}
			if (bucket.isRunningMaintenance) // maintenance started while we read; numbers may be torn, show the stable row instead
				snap.inMaintenance = true;
		}
		bucketsLock.Leave();

		u64 aggKeys = 0, aggEntries = 0, aggEntrySize = 0, aggOverCap = 0, aggSqueezed = 0, aggStarved = 0;
		for (auto& snap : bucketSnaps)
		{
			aggKeys += snap.keys; aggEntries += snap.entries; aggEntrySize += snap.entrySize;
			aggOverCap += snap.overCap ? 1 : 0;
			aggSqueezed += (snap.squeezeCount && snap.squeezeAgoMs < 24*60*60*1000ull) ? 1 : 0;
			aggStarved += snap.fullWantedForMs ? 1 : 0;
		}
		u64 total = bucketSnaps.size();
		if (problemsOnly)
			bucketSnaps.erase(std::remove_if(bucketSnaps.begin(), bucketSnaps.end(), [&](const BucketSnap& s)
				{
					bool squeezed = s.squeezeCount && s.squeezeAgoMs < 24*60*60*1000ull;
					bool expirationReduced = s.lastExpirationSeconds && m_expirationTimeSeconds && s.lastExpirationSeconds < m_expirationTimeSeconds;
					return !(s.overCap || squeezed || s.fullWantedForMs || expirationReduced);
				}), bucketSnaps.end());
		u64 filtered = bucketSnaps.size();

		using SnapGetter = u64 (*)(const BucketSnap&);
		struct KeyMap { const char* name; SnapGetter get; };
		static constexpr KeyMap keyMap[] = {
			{ "index", [](const BucketSnap& s) -> u64 { return s.index; } },
			{ "id", [](const BucketSnap& s) -> u64 { return s.id; } },
			{ "version", [](const BucketSnap& s) -> u64 { return s.version; } },
			{ "keys", [](const BucketSnap& s) -> u64 { return s.keys; } },
			{ "entries", [](const BucketSnap& s) -> u64 { return s.entries; } },
			{ "entrySize", [](const BucketSnap& s) -> u64 { return s.entrySize; } },
			{ "pathCount", [](const BucketSnap& s) -> u64 { return s.pathCount; } },
			{ "pathSize", [](const BucketSnap& s) -> u64 { return s.pathSize; } },
			{ "keyCount", [](const BucketSnap& s) -> u64 { return s.keyCount; } },
			{ "keySize", [](const BucketSnap& s) -> u64 { return s.keySize; } },
			{ "lastUsedMs", [](const BucketSnap& s) -> u64 { return s.lastUsedAgoMs; } },
			{ "lastFullMaintenanceMs", [](const BucketSnap& s) -> u64 { return s.lastFullMaintenanceAgoMs; } },
			{ "retentionMs", [](const BucketSnap& s) -> u64 { return s.retentionMs; } },
			{ "expirationS", [](const BucketSnap& s) -> u64 { return s.lastExpirationSeconds; } },
			{ "used", [](const BucketSnap& s) -> u64 { return s.used; } },
			{ "metadataCount", [](const BucketSnap& s) -> u64 { return s.metadataCount; } },
			{ "lastClient", [](const BucketSnap& s) -> u64 { return s.lastClientId; } },
			{ "storedBytes", [](const BucketSnap& s) -> u64 { return s.storedCasBytes; } },
			{ "largestEntryBytes", [](const BucketSnap& s) -> u64 { return s.largestEntryCasBytes; } },
		};
		SnapGetter getter = keyMap[10].get; // lastUsedMs; also the fallback for unknown keys
		if (sortKey)
			for (auto& km : keyMap)
				if (strcmp(sortKey, km.name) == 0)
				{
					getter = km.get;
					break;
				}
		std::sort(bucketSnaps.begin(), bucketSnaps.end(), [&](const BucketSnap& a, const BucketSnap& b)
			{
				u64 va = getter(a), vb = getter(b);
				if (va != vb) return descending ? va > vb : va < vb;
				return a.index < b.index; // deterministic tiebreak so equal rows don't swap between polls
			});
		if (maxCount && bucketSnaps.size() > maxCount)
			bucketSnaps.resize(maxCount);

		AppendJson(out, "{\"maintenance\":false,\"total\":%llu,\"filtered\":%llu,\"agg\":{\"keys\":%llu,\"entries\":%llu,\"entrySize\":%llu,\"overCap\":%llu,\"squeezed\":%llu,\"starved\":%llu},\"buckets\":[",
			(unsigned long long)total, (unsigned long long)filtered, (unsigned long long)aggKeys, (unsigned long long)aggEntries, (unsigned long long)aggEntrySize, (unsigned long long)aggOverCap, (unsigned long long)aggSqueezed, (unsigned long long)aggStarved);
		bool isFirst = true;
		for (auto& snap : bucketSnaps)
		{
			AppendJson(out, "%s{\"id\":\"%llu\",\"index\":%u,\"version\":%u,\"keys\":%llu,\"entries\":%llu,\"entrySize\":%llu", isFirst ? "" : ",", (unsigned long long)snap.id, snap.index, snap.version, (unsigned long long)snap.keys, (unsigned long long)snap.entries, (unsigned long long)snap.entrySize);
			AppendJson(out, ",\"pathCount\":%llu,\"pathSize\":%llu,\"keyCount\":%llu,\"keySize\":%llu,\"lastUsedMs\":%llu,\"used\":%u,\"metadataCount\":%u",
				(unsigned long long)snap.pathCount, (unsigned long long)snap.pathSize, (unsigned long long)snap.keyCount, (unsigned long long)snap.keySize, (unsigned long long)snap.lastUsedAgoMs, snap.used, snap.metadataCount);
			AppendJson(out, ",\"lastFullMaintenanceMs\":%llu,\"fullWantedForMs\":%llu,\"retentionMs\":%llu,\"squeezeMs\":%llu,\"squeezeCount\":%llu,\"expirationS\":%llu,\"lastClient\":%u,\"storedBytes\":%llu,\"largestEntryBytes\":%llu,\"inMaintenance\":%s,\"overCap\":%s,\"everExpired\":%s,\"usedIsSave\":%s", (unsigned long long)snap.lastFullMaintenanceAgoMs, (unsigned long long)snap.fullWantedForMs, (unsigned long long)snap.retentionMs, (unsigned long long)snap.squeezeAgoMs, (unsigned long long)snap.squeezeCount, (unsigned long long)snap.lastExpirationSeconds, snap.lastClientId, (unsigned long long)snap.storedCasBytes, (unsigned long long)snap.largestEntryCasBytes, snap.inMaintenance ? "true" : "false", snap.overCap ? "true" : "false", snap.everExpired ? "true" : "false", snap.usedIsSave ? "true" : "false");
			char hintUtf8[1024];
			StringBuffer<512> hintBuf;
			hintBuf.Append(snap.lastClientHint.c_str(), Min<u64>(snap.lastClientHint.size(), 511));
			if (!hintBuf.Parse(hintUtf8, sizeof(hintUtf8)))
				hintUtf8[0] = 0;
			AppendJson(out, ",\"lastClientName\":\"");
			AppendJsonEscaped(out, hintUtf8);
			AppendJson(out, "\"}");
			isFirst = false;
		}
		AppendJson(out, "]}");
	}

	void CacheServer::WriteMaintenanceJson(Vector<char>& out, u32 maxCount)
	{
		u64 now = GetTime();
		AppendJson(out, "{\"maintenance\":[");

		SCOPED_FUTEX(m_maintenanceHistoryLock, lock);
		u32 count = 0;
		for (auto& entry : m_maintenanceHistory)
		{
			if (count == maxCount)
				break;
			AppendJson(out, "%s{\"id\":%llu,\"agoMs\":%llu,\"durationMs\":%llu,\"entriesAdded\":%u,\"overwritten\":%u,\"addedBytes\":%llu", count ? "," : "", (unsigned long long)entry.id, (unsigned long long)TimeToMs(now - entry.startTime), (unsigned long long)entry.durationMs, entry.entriesAdded, entry.overwrittenCount, (unsigned long long)entry.addedCasBytes);
			if (entry.bucketIndex != ~0u)
				AppendJson(out, ",\"bucket\":%u,\"bucketId\":\"%llu\"", entry.bucketIndex, (unsigned long long)entry.bucketId);
			AppendJson(out, ",\"deletedCas\":%llu,\"deletedEntries\":%llu,\"expired\":%llu,\"corrupt\":%llu,\"casCount\":%llu,\"casTotalBytes\":%llu,\"entries\":%llu,\"oldestMs\":%llu,\"unusedMs\":%llu}",
				(unsigned long long)entry.deletedCasCount, (unsigned long long)entry.deletedEntryCount, (unsigned long long)entry.expiredEntryCount, (unsigned long long)entry.corruptEntryCount, (unsigned long long)entry.casCount, (unsigned long long)entry.casTotalBytes, (unsigned long long)entry.totalEntryCount, (unsigned long long)entry.oldestEntryMs, (unsigned long long)entry.longestUnusedMs);
			++count;
		}
		u64 total = m_maintenanceHistory.size();
		lock.Leave();

		AppendJson(out, "],\"total\":%llu}", (unsigned long long)total);
	}

	bool CacheServer::HandleStoreEntry(ConnectionBucket& connectionBucket, BinaryReader& reader, BinaryWriter& writer, u32 clientVersion, u32 clientId)
	{
		CasKey cmdKey = reader.ReadCasKey();

		u64 inputCount = ~0u;
		if (clientVersion >= 5)
			inputCount = reader.Read7BitEncoded();


		u64 outputCount = reader.Read7BitEncoded();
		u64 index = 0;

		Set<u32> inputs;
		u64 bytesForInput = 0;

		u64 outputStartOffset = reader.GetPosition();
		u64 id = connectionBucket.id;
		Bucket& bucket = GetBucket(id, TC("StoreEntry"));
		connectionBucket.index = bucket.index;
		RegisterBucketUse(bucket, clientId, 0); // Stores mutate the bucket tables so they must gate on bucket maintenance too

		auto corrupt = [&]() -> Logger& { ++m_corruptStoreRejects; m_server.SetClientDisconnectReason(clientId, TC("Sent corrupt data")); return m_logger; };

		auto CreateCasKeyOffset = [&](u32& outCasKeyOffset, CasKey& outCasKey, u32 casKeyOffset, Set<u32>& entries, const tchar* direction)
			{
				u32 casKeyTableSize = connectionBucket.casKeyTable.GetSize();
				BinaryReader casKeyReader(connectionBucket.casKeyTable.GetMemory(), casKeyOffset, casKeyTableSize);

				u64 pathOffset;
				if (!casKeyReader.TryRead7BitEncoded(pathOffset))
					return corrupt().Error(TC("Client %u has provided %s offset that is outside caskey table size. Corrupt data? (Offset: %u TableSize: %u ClientVersion: %u PathtableVersion: %u)"), clientId, direction, casKeyOffset, casKeyTableSize, clientVersion, connectionBucket.pathTable.GetVersion());

				if (casKeyReader.GetLeft() < sizeof(CasKey))
					return corrupt().Error(TC("Client %u has provided %s offset that is outside caskey table size. Corrupt data? (Offset: %u TableSize: %u ClientVersion: %u PathtableVersion: %u)"), clientId, direction, casKeyOffset, casKeyTableSize, clientVersion, connectionBucket.pathTable.GetVersion());
				CasKey casKey = casKeyReader.ReadCasKey();
				if (casKey == CasKeyZero)
					return corrupt().Error(TC("Client %u has provided %s cas key that is zero. Corrupt data? (Offset: %u TableSize: %u ClientVersion: %u PathtableVersion: %u)"), clientId, direction, casKeyOffset, casKeyTableSize, clientVersion, connectionBucket.pathTable.GetVersion());

				StringBuffer<> path;
				if (!connectionBucket.pathTable.TryGetString(m_logger, path, pathOffset))
					return corrupt().Error(TC("Client %u has provided corrupt %s key or path table (CasKey: %s Offset: %u TableSize: %u PathOffset: %u PathTableSize: %u ClientVersion: %u PathtableVersion: %u)"), clientId, direction, CasKeyString(casKey).str, casKeyOffset, casKeyTableSize, pathOffset, connectionBucket.pathTable.GetSize(), clientVersion, connectionBucket.pathTable.GetVersion());
			
				if (path.count <= 2)
					return corrupt().Error(TC("Client %u has provided corrupt %s path %s. Corrupt data? (Offset: %u TableSize: %u ClientVersion: %u PathtableVersion: %u)"), clientId, direction, path.data, casKeyOffset, casKeyTableSize, clientVersion, connectionBucket.pathTable.GetVersion());

				for (u32 ci = 0, ce = path.count; ci != ce; ++ci)
					if (path.data[ci] < 0x20)
						return corrupt().Error(TC("Client %u provided corrupt %s path with control char 0x%02x at index %u - rejecting entry (path table desynced). Bucket: %llu CasKey: %s CasKeyOffset: %u PathOffset: %u PathTableSize: %u ClientVersion: %u PathtableVersion: %u"), clientId, direction, u32(path.data[ci]), ci, bucket.m_id, CasKeyString(casKey).str, casKeyOffset, pathOffset, connectionBucket.pathTable.GetSize(), clientVersion, connectionBucket.pathTable.GetVersion());

				pathOffset = bucket.m_pathTable.Add(path.data, path.count);
				if (pathOffset == ~0u)
				{
					m_forceMaintenance = true;
					return m_logger.Warning(TC("Path table in bucket %llu too big to store more keys. Forcing maintenance run (Bump max size of split up in more buckets if this happens frequently)"), bucket.m_id);
				}

				#if 0
				StringBuffer<> test;
				bucket.m_pathTable.GetString(test, pathOffset);
				UBA_ASSERT(test.Equals(path.data));
				#endif

				u32 requiredCasTableSize;
				outCasKeyOffset = bucket.m_casKeyTable.Add(casKey, pathOffset, requiredCasTableSize);
				if (outCasKeyOffset == ~0u)
				{
					m_forceMaintenance = true;
					return m_logger.Warning(TC("CasKey table in bucket %llu too big to store more keys. Forcing maintenance run (Bump max size of split up in more buckets if this happens frequently)"), bucket.m_id);
				}

				auto insres = entries.insert(outCasKeyOffset);
				if (!insres.second)
					return m_logger.Warning(TC("Client %u %s file %s exists more than once in cache entry (PathOffset %u, CasKey: %s CasKeyOffset: %u ClientVersion: %u PathtableVersion: %u)"), clientId, direction, path.data, pathOffset, CasKeyString(casKey).str, outCasKeyOffset, clientVersion, connectionBucket.pathTable.GetVersion());

				outCasKey = casKey;
				return true;
			};


		while (reader.GetLeft())
		{
			bool isInput = index++ >= outputCount;
			if (isInput && !inputCount--) // For client versions under 5 we will hit reader.GetLeft() == false first.
				break;

			u32 offset = u32(reader.Read7BitEncoded());
			if (!isInput)
				continue;

			u32 casKeyOffset = 0;
			CasKey casKey;
			if (!CreateCasKeyOffset(casKeyOffset, casKey, offset, inputs, TC("input")))
				return false;
			bytesForInput += Get7BitEncodedCount(casKeyOffset);

			//m_logger.Info(TC("%s - %s"), path.data, CasKeyString(casKey).str);
		}

		// For client versions 5 and over we have log entries after the inputs
		Vector<u8> logLines;
		if (u64 logLinesSize = reader.GetLeft())
		{
			logLines.resize(logLinesSize);
			reader.ReadBytes(logLines.data(), logLinesSize);
		}

		Vector<u8> inputCasKeyOffsets;
		{
			inputCasKeyOffsets.resize(bytesForInput);
			BinaryWriter w2(inputCasKeyOffsets.data(), 0, inputCasKeyOffsets.size());
			for (u32 input : inputs)
				w2.Write7BitEncoded(input);
		}

		SCOPED_WRITE_LOCK(bucket.m_cacheEntryLookupLock, lock);
		auto insres = bucket.m_cacheEntryLookup.try_emplace(cmdKey);
		auto& cacheEntries = insres.first->second;
		lock.Leave();

		SCOPED_WRITE_LOCK(cacheEntries.lock, lock2);
		

		// Create entry based on existing entry
		CacheEntry newEntry;
		cacheEntries.BuildInputs(newEntry, inputs);

		// Check if there already is an entry with exactly the same inputs
		List<CacheEntry>::iterator matchingEntry = cacheEntries.entries.end();
		for (auto i=cacheEntries.entries.begin(), e=cacheEntries.entries.end(); i!=e; ++i)
		{
			if (i->sharedInputCasKeyOffsetRanges != newEntry.sharedInputCasKeyOffsetRanges || i->extraInputCasKeyOffsets != newEntry.extraInputCasKeyOffsets)
				continue;
			matchingEntry = i;
			break;
		}

		UnorderedSet<CasKey> requestedOutputs;

		// Already exists
		if (matchingEntry != cacheEntries.entries.end())
		{
			bool shouldOverwrite = false;
			Map<TString, CasKey> existing;

			// Collect all outputs from entry with matching inputs
			BinaryReader r2(matchingEntry->outputCasKeyOffsets);
			while (r2.GetLeft())
			{
				u32 existingOffset = u32(r2.Read7BitEncoded());
				CasKey casKey;
				StringBuffer<> path;
				bucket.m_casKeyTable.GetPathAndKey(path, casKey, bucket.m_pathTable, existingOffset);
				if (IsCaseInsensitive(id))
					path.MakeLower();
				existing.try_emplace(path.data, casKey);
			}

			// Traverse outputs and log out the mismatching output, then remove the old entry
			reader.SetPosition(outputStartOffset);
			u64 left = outputCount;
			struct Pair { CasKey key; u32 offset; };
			Vector<Pair> outputKeys;
			while (left--)
			{
				u32 outputOffset = u32(reader.Read7BitEncoded());
				CasKey casKey;
				StringBuffer<> path;
				connectionBucket.casKeyTable.GetPathAndKey(path, casKey, connectionBucket.pathTable, outputOffset);
				if (IsCaseInsensitive(id))
					path.MakeLower();

				auto findIt = existing.find(path.data);
				auto eraseMatching = [&]()
					{
						Vector<CasKey> zeroRefKeys;
						ReleaseCacheEntryRefs(bucket, *matchingEntry, zeroRefKeys, bucket.m_casKeyTable.GetSize());
						QueueCasDrops(zeroRefKeys);
						cacheEntries.entries.erase(matchingEntry);
						m_totalEntryCount -= Min(m_totalEntryCount.load(), u64(1));
						shouldOverwrite = true;
						++bucket.overwrittenSinceMaintenance; // store-time deletes are otherwise invisible in the maintenance history
						bucket.hasDeletedEntries = true; // old entry's table offsets are unused now; compaction reclaims them
					};
				if (findIt == existing.end())
				{
					m_logger.Warning(TC("Client %u sent cache entry that already exists but does not match output. Output file %s did not exist in existing cache entry. OutputCount Old: %u New: %u"), clientId, path.data, u32(existing.size()), outputCount);
					eraseMatching();
					break;
				}
				if (findIt->second != casKey)
				{
					//m_logger.Warning(TC("Existing cache entry matches input but does not match output (%s has different caskey)"), path.data);
					eraseMatching();
					break;
				}
				outputKeys.push_back(Pair{casKey, outputOffset});
			}

			if (!shouldOverwrite)
			{
				// Verify so output cas entries exist. Otherwise we want client to resend them
				for (Pair& pair : outputKeys)
				{
					if (!requestedOutputs.insert(pair.key).second)
						continue;
					if (m_storage.EnsureCasFile(pair.key, nullptr))
						continue;
					writer.Write7BitEncoded(pair.offset);
				}
				return true;
			}
		}

		Set<u32> outputs;
		u64 bytesForOutput = 0;

		// Check if all content for output caskeys exist on the server.. We don't want to publish the entry before server has all cas keys
		bool hasAllContent = true;
		reader.SetPosition(outputStartOffset);
		u64 left = outputCount;
		while (left--)
		{
			u32 outputOffset = u32(reader.Read7BitEncoded());

			u32 casKeyOffset = 0;
			CasKey casKey;
			if (!CreateCasKeyOffset(casKeyOffset, casKey, outputOffset, outputs, TC("output")))
				return false;

			bytesForOutput += Get7BitEncodedCount(casKeyOffset);

			if (!requestedOutputs.insert(casKey).second)
				continue;
			if (m_storage.EnsureCasFile(casKey, nullptr))
				continue;
			writer.Write7BitEncoded(outputOffset);
			hasAllContent = false;
		}

		// Write outputs into buffer for entry
		newEntry.outputCasKeyOffsets.resize(bytesForOutput);
		BinaryWriter w2(newEntry.outputCasKeyOffsets.data(), 0, newEntry.outputCasKeyOffsets.size());
		for (u32 output : outputs)
			w2.Write7BitEncoded(output);


		newEntry.creationTime = GetSystemTimeAsFileTime() - m_creationTime;
		newEntry.id = cacheEntries.idCounter++;

		if (logLines.empty())
		{
			newEntry.logLinesType = LogLinesType_Empty;
		}
		else if (cacheEntries.sharedLogLines.empty() && logLines.size() < 150) // If log line is very long it is most likely a warning that will be fixed
		{
			cacheEntries.sharedLogLines = std::move(logLines);
			newEntry.logLinesType = LogLinesType_Shared;
		}
		else
		{
			if (cacheEntries.sharedLogLines == logLines)
			{
				newEntry.logLinesType = LogLinesType_Shared;
			}
			else
			{
				newEntry.logLinesType = LogLinesType_Owned;
				newEntry.logLines = std::move(logLines);
			}
		}

		// If cache server has all content we can put the new cache entry directly in the lookup.. otherwise we'll have to wait until client has uploaded content
		if (hasAllContent)
		{
			// Take cas refs (outputs + inputs present in casdb) before publishing. Can only fail on a race with eviction; entry is then dropped
			if (AddCacheEntryRefs(bucket, cacheEntries, newEntry, clientId))
			{
				cacheEntries.entries.emplace_front(std::move(newEntry));
				++m_totalEntryCount;
				++bucket.addsSinceMaintenance;
			}
		}
		else
		{
			SCOPED_FUTEX(connectionBucket.deferredCacheEntryLookupLock, lock3);
			auto& deferredEntry = connectionBucket.deferredCacheEntryLookup[cmdKey];
			if (deferredEntry.id != 0)
				return m_logger.Warning(TC("Client %u adding deferred entry that already exists"), clientId);
			deferredEntry = std::move(newEntry);
		}

		//m_logger.Info(TC("Added new cache entry (%u inputs and %u outputs)"), u32(inputs.size()), outputCount);
		bucket.needsSave = true;

		return true;
	}

	bool CacheServer::HandleStoreEntryDone(const ConnectionInfo& connectionInfo, BinaryReader& reader)
	{
		auto& connectionBucket = GetConnectionBucket(connectionInfo, reader);
		CasKey cmdKey = reader.ReadCasKey();

		bool success = true;
		if (reader.GetLeft())
			success = reader.ReadBool();

		SCOPED_FUTEX(connectionBucket.deferredCacheEntryLookupLock, lock2);
		auto findIt = connectionBucket.deferredCacheEntryLookup.find(cmdKey);
		if (findIt == connectionBucket.deferredCacheEntryLookup.end())
			return true;
		CacheEntry entry(std::move(findIt->second));
		connectionBucket.deferredCacheEntryLookup.erase(findIt);
		lock2.Leave();
		if (!success)
			return true;

		u64 id = connectionBucket.id;
		Bucket& bucket = GetBucket(id, TC("StoreEntryDone"));
		RegisterBucketUse(bucket, connectionInfo.GetId(), 0);

		// StoreEntryDone can overtake in-flight StoreSegment messages since they can travel on different
		// connections. Wait for all output cas stores to finish before publishing the entry, otherwise a
		// disconnect can cancel a store and leave a published entry whose outputs can never be fetched.
		// Waiting also delays the response, keeping the client alive until the server has all content.
		BinaryReader outputsReader(entry.outputCasKeyOffsets);
		while (outputsReader.GetLeft())
		{
			u64 offset = outputsReader.Read7BitEncoded();
			CasKey casKey;
			bucket.m_casKeyTable.GetKey(casKey, offset);
			UBA_ASSERT(IsCompressed(casKey));
			if (IsExecutable(casKey))
				casKey = AsExecutable(casKey, false);
			if (m_storage.WaitForCasFile(casKey, TC("StoreEntryDone"), connectionInfo.GetId()))
				continue;
			m_logger.Info(TC("Client %u cache entry dropped because output cas %s never finished storing"), connectionInfo.GetId(), CasKeyString(casKey).str);
			return true;
		}

		SCOPED_WRITE_LOCK(bucket.m_cacheEntryLookupLock, lock3);
		auto insres = bucket.m_cacheEntryLookup.try_emplace(cmdKey);
		auto& cacheEntries = insres.first->second;
		lock3.Leave();
			
		SCOPED_WRITE_LOCK(cacheEntries.lock, lock4);

		// Check again because another connection might have added the same entry while cas files were transferred
		for (auto i=cacheEntries.entries.begin(), e=cacheEntries.entries.end(); i!=e; ++i)
			if (i->sharedInputCasKeyOffsetRanges == entry.sharedInputCasKeyOffsetRanges && i->extraInputCasKeyOffsets == entry.extraInputCasKeyOffsets)
				return true;

		if (!AddCacheEntryRefs(bucket, cacheEntries, entry, connectionInfo.GetId()))
			return true; // Output cas vanished before publish; entry dropped

		cacheEntries.entries.emplace_front(std::move(entry));
		++m_totalEntryCount;
		++bucket.addsSinceMaintenance;
		return true;
	}

	// haveSize > size cannot come from a well-behaved client (tables never shrink while a client is connected).
	// haveSize == size means the client caught up yet still asks for more: it holds a cache entry referencing
	// offsets this table never had (e.g. decoded from a corrupt local table copy). Both make old clients retry
	// forever on an empty response, so disconnect the client. Note DisconnectClient and not just returning false:
	// a failed message only raises the connection's disconnect flag, which silently swallows all further messages
	// while the socket stays open - the client is never notified and hangs the full 10 min message timeout on its
	// next sync message while still showing as connected on the web ui
	bool CacheServer::CheckFetchTableRequest(Bucket& bucket, u32 clientId, u32 haveSize, u32 size, const tchar* tableName)
	{
		if (haveSize < size)
			return true;
		if (haveSize == size && !size)
			return true; // fresh bucket; nothing to send but nothing corrupt either
		bucket.forceMaintenance = true; // if the corrupt reference came from a server-side entry, maintenance scrubs it before more clients trip on it
		bucket.offsetsScrubbed = false; // a live corrupt hit means the once-per-boot scrub missed something (or the write path isn't as clean as believed) - pay full price again next pass instead of trusting the cache
		StringBuffer<288> hint; // client name in the warning; the web client history is bounded so the id alone stops resolving once the client falls out of it
		{
			SCOPED_FUTEX(m_connectionsLock, hintLock);
			auto findIt = m_connections.find(clientId);
			if (findIt != m_connections.end() && !findIt->second.hint.empty())
				hint.Append(TCV(" (")).Append(findIt->second.hint.c_str()).Append(TCV(")"));
		}
		StringBuffer<256> reason;
		reason.Appendf(TC("Fetched %s table offsets outside server table (%u/%u) in bucket %u"), tableName, haveSize, size, bucket.index);
		if (m_server.DisconnectClient(clientId, reason.data)) // in-flight fetches on the client's other connections land here too; warn once
			m_logger.Warning(TC("Client %u%s requested %s table data past end (%u/%u) in bucket %u. Corrupt cache entry reference; disconnecting client and queueing bucket maintenance"), clientId, hint.data, tableName, haveSize, size, bucket.index);
		return false;
	}

	bool CacheServer::HandleFetchPathTable(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("FetchPathTable"));
		u32 haveSize = reader.ReadU32();
		RegisterBucketUse(bucket, clientId, haveSize);
		u32 size = bucket.m_pathTable.GetSize();
		if (!CheckFetchTableRequest(bucket, clientId, haveSize, size, TC("path")))
			return false;
		writer.WriteU32(size);
		u32 toSend = Min(u32(writer.GetCapacityLeft()), size - haveSize);
		writer.WriteBytes(bucket.m_pathTable.GetMemory() + haveSize, toSend);
		return true;
	}

	bool CacheServer::HandleFetchPathTable2(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("FetchPathTable2"));
		u32 haveSize = reader.ReadU32();
		RegisterBucketUse(bucket, clientId, haveSize);
		u32 size = bucket.m_pathTable.GetSize();
		if (!CheckFetchTableRequest(bucket, clientId, haveSize, size, TC("path")))
			return false;
		u32 toSend = Min(u32(writer.GetCapacityLeft()), size - haveSize);
		writer.WriteBytes(bucket.m_pathTable.GetMemory() + haveSize, toSend);
		return true;
	}

	bool CacheServer::HandleFetchCasTable(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("FetchCasTable"));
		u32 haveSize = reader.ReadU32();
		RegisterBucketUse(bucket, clientId, haveSize);
		u32 size = bucket.m_casKeyTable.GetSize();
		writer.WriteU32(size);
		if (!CheckFetchTableRequest(bucket, clientId, haveSize, size, TC("caskey")))
			return false;
		u32 toSend = Min(u32(writer.GetCapacityLeft()), size - haveSize);
		writer.WriteBytes(bucket.m_casKeyTable.GetMemory() + haveSize, toSend);
		return true;
	}

	bool CacheServer::HandleFetchCasTable2(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("FetchCasTable2"));
		u32 haveSize = reader.ReadU32();
		RegisterBucketUse(bucket, clientId, haveSize);
		u32 size = bucket.m_casKeyTable.GetSize();
		if (!CheckFetchTableRequest(bucket, clientId, haveSize, size, TC("caskey")))
			return false;
		u32 toSend = Min(u32(writer.GetCapacityLeft()), size - haveSize);
		writer.WriteBytes(bucket.m_casKeyTable.GetMemory() + haveSize, toSend);
		return true;
	}

	bool CacheServer::HandleFetchEntries(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("FetchEntries"));
		CasKey cmdKey = reader.ReadCasKey();
		RegisterBucketUse(bucket, clientId, 0);

		u32 clientVersion;
		{
			SCOPED_FUTEX(m_connectionsLock, lock);
			auto& conn = m_connections[clientId];
			++conn.fetchEntryCount;
			clientVersion = conn.clientVersion;
		}

		++m_cacheKeyFetchCount;

		SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock);
		auto findIt = bucket.m_cacheEntryLookup.find(cmdKey);
		if (findIt == bucket.m_cacheEntryLookup.end())
		{
			writer.WriteU16(0);
			return true;
		}
		auto& cacheEntries = findIt->second;
		lock.Leave();

		SCOPED_READ_LOCK(cacheEntries.lock, lock2);
		return cacheEntries.Write(writer, clientVersion, false);
	}

	bool CacheServer::HandleReportUsedEntry(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("ReportUsedEntry"));
		CasKey cmdKey = reader.ReadCasKey();
		u64 entryId = reader.Read7BitEncoded();
		RegisterBucketUse(bucket, clientId, 0);

		u32 clientVersion;
		{
			SCOPED_FUTEX(m_connectionsLock, lock);
			auto& conn = m_connections[clientId];
			++conn.fetchEntryHitCount;
			clientVersion = conn.clientVersion;
		}

		++m_cacheKeyHitCount;

		SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock);
		auto findIt = bucket.m_cacheEntryLookup.find(cmdKey);
		if (findIt == bucket.m_cacheEntryLookup.end())
			return true;
		auto& cacheEntries = findIt->second;
		lock.Leave();

		Vector<CasKey> casKeysUsed;
		SCOPED_WRITE_LOCK(cacheEntries.lock, lock2);
		for (auto& entry : cacheEntries.entries)
		{
			if (entryId != entry.id)
				continue;
			u64 fileTime = GetSystemTimeAsFileTime() - m_creationTime;
			entry.lastUsedTime = fileTime;
			bucket.lastUsedTime = fileTime;
			bucket.needsSave = true; // Persist recency at the next save opportunity or restart-expiry flushes entries that are in active read use. Does not trigger maintenance by itself

			auto& outputs = entry.outputCasKeyOffsets;
			BinaryReader outputsReader(outputs);
			while (outputsReader.GetLeft())
			{
				u64 offset = outputsReader.Read7BitEncoded();
				CasKey casKey;
				bucket.m_casKeyTable.GetKey(casKey, offset);
				if (IsExecutable(casKey))
					casKey = AsExecutable(casKey, false);
				casKeysUsed.push_back(casKey);
			}

			if (clientVersion >= 5 && entry.logLinesType == LogLinesType_Owned)
				if (entry.logLines.size() <= writer.GetCapacityLeft())
					writer.WriteBytes(entry.logLines.data(), entry.logLines.size());
			break;
		}
		lock2.Leave();

		// Set caskeys to accessed even though they might not have been downloaded
		for (CasKey& casKey : casKeysUsed)
			m_storage.CasEntryAccessed(casKey);

		return true;
	}

	bool CacheServer::HandleAddBucketMetadata(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("AddBucketMetadata"));
		TString newMetadata = reader.ReadString();
		RegisterBucketUse(bucket, clientId, 0);

		if (!newMetadata.empty())
		{
			SCOPED_FUTEX(bucket.metadataLock, lock);
			bool exists = false;
			for (auto& str : bucket.metadata)
				if (str == newMetadata)
				{
					exists = true;
					break;
				}
			if (!exists)
			{
				bucket.metadata.push_back(std::move(newMetadata));
				while (m_bucketMaxMetadataCount && bucket.metadata.size() > m_bucketMaxMetadataCount)
					bucket.metadata.erase(bucket.metadata.begin()); // oldest first
				bucket.needsSave = true;
			}
		}

		writer.WriteBool(true);
		return true;
	}

	bool CacheServer::HandleFetchBucketMetadata(BinaryReader& reader, BinaryWriter& writer, u32 clientId)
	{
		Bucket& bucket = GetBucket(reader, TC("FetchBucketMetadata"));
		RegisterBucketUse(bucket, clientId, 0);

		SCOPED_FUTEX(bucket.metadataLock, lock);
		writer.Write7BitEncoded(bucket.metadata.size());
		for (auto& str : bucket.metadata)
			writer.WriteString(str);
		return true;
	}

	bool CacheServer::GetBucketMetadata(u64 bucketId, Vector<TString>& out)
	{
		SCOPED_FUTEX_READ(m_bucketsLock, bucketsLock);
		auto it = m_buckets.find(bucketId);
		if (it == m_buckets.end())
			return false;
		Bucket& bucket = it->second;
		bucketsLock.Leave();

		SCOPED_FUTEX(bucket.metadataLock, metadataLock);
		out = bucket.metadata;
		return true;
	}

	bool CacheServer::ClearBucketMetadata(u64 bucketId)
	{
		SCOPED_FUTEX_READ(m_bucketsLock, bucketsLock);
		auto it = m_buckets.find(bucketId);
		if (it == m_buckets.end())
			return false;
		Bucket& bucket = it->second;
		bucketsLock.Leave();

		SCOPED_FUTEX(bucket.metadataLock, metadataLock);
		if (bucket.metadata.empty())
			return true;
		bucket.metadata.clear();
		bucket.needsSave = true;
		return true;
	}

	bool CacheServer::HandleAddMetadata(BinaryReader& reader, BinaryWriter& writer)
	{
		TString key = reader.ReadString();
		TString value = reader.ReadString();

		if (!key.empty())
		{
			SCOPED_FUTEX(m_metadataLock, lock);
			MetadataEntry& entry = m_metadata[std::move(key)];
			entry.value = std::move(value);
			entry.lastAccessId = ++m_metadataAccessId;
			TrimMetadataNoLock();
			m_dbfileDirty = true;
		}

		writer.WriteBool(true);
		return true;
	}

	bool CacheServer::HandleFetchMetadata(BinaryReader& reader, BinaryWriter& writer)
	{
		TString key = reader.ReadString();

		SCOPED_FUTEX(m_metadataLock, lock);
		auto it = m_metadata.find(key);
		if (it == m_metadata.end())
		{
			writer.WriteBool(false);
			return true;
		}
		it->second.lastAccessId = ++m_metadataAccessId;
		m_dbfileDirty = true;
		writer.WriteBool(true);
		writer.WriteString(it->second.value);
		return true;
	}

	void CacheServer::WriteMetadataJson(Vector<char>& out)
	{
		AppendJson(out, "{\"metadata\":[");
		bool isFirst = true;

		SCOPED_FUTEX(m_metadataLock, lock);
		for (auto& kv : m_metadata)
		{
			char keyUtf8[1024];
			StringBuffer<512> keyBuf;
			keyBuf.Append(kv.first.c_str(), Min<u64>(kv.first.size(), 511));
			if (!keyBuf.Parse(keyUtf8, sizeof(keyUtf8)))
				keyUtf8[0] = 0;

			char valueUtf8[4096];
			StringBuffer<2048> valueBuf;
			valueBuf.Append(kv.second.value.c_str(), Min<u64>(kv.second.value.size(), 2047));
			if (!valueBuf.Parse(valueUtf8, sizeof(valueUtf8)))
				valueUtf8[0] = 0;

			AppendJson(out, "%s{\"key\":\"", isFirst ? "" : ",");
			AppendJsonEscaped(out, keyUtf8);
			AppendJson(out, "\",\"value\":\"");
			AppendJsonEscaped(out, valueUtf8);
			AppendJson(out, "\"}");
			isFirst = false;
		}
		AppendJson(out, "]}");
	}

	bool CacheServer::DeleteMetadata(const tchar* key)
	{
		SCOPED_FUTEX(m_metadataLock, lock);
		auto it = m_metadata.find(key);
		if (it == m_metadata.end())
			return false;
		m_metadata.erase(it);
		m_dbfileDirty = true;
		return true;
	}

	bool CacheServer::HandleExecuteCommand(BinaryReader& reader, BinaryWriter& writer)
	{
		StringBuffer<> command;
		reader.ReadString(command);

		StringBuffer<> additionalInfo;
		reader.ReadString(additionalInfo);

		StringBuffer<> tempFile(m_storage.GetTempPath());
		Guid guid;
		CreateGuid(guid);
		tempFile.Append(GuidToString(guid).str);

		FileAccessor file(m_logger, tempFile.data);
		if (!file.CreateWrite())
			return false;

		bool writeSuccess = true;
		auto Write = [&](const void* data, u64 size) { writeSuccess &= file.Write(data, size); };

		u8 bom[] = {0xEF,0xBB,0xBF}; 
		Write(bom, sizeof(bom));

		auto writeLine = [&](const StringView& text)
			{
				u8 buffer[1024];
				BinaryWriter w(buffer, 0, sizeof(buffer));
				w.WriteUtf8String(text.data, text.count);
				w.WriteUtf8String(TC("\n"), 1);
				Write(buffer, w.GetPosition());
			};

		StringBuffer<> line;

		auto writePathFromOffset = [&](Bucket& bucket, u32 offset, u32 index)
			{
				CasKey casKey;
				StringBuffer<> path;
				bucket.m_casKeyTable.GetPathAndKey(path, casKey, bucket.m_pathTable, offset);
				writeLine(line.Clear().Appendf(TC("    %5u %s - %s (%u)"), index, path.data, CasKeyString(casKey).str, offset));
			};

		auto writePathsFromOffsets = [&](Bucket& bucket, const Vector<u8>& offsets)
			{
				u32 index = 0;
				BinaryReader reader2(offsets);
				while (reader2.GetLeft())
					writePathFromOffset(bucket, u32(reader2.Read7BitEncoded()), index++);
			};


		auto writeEntry = [&](Bucket& bucket, CacheEntries& entries)
			{
				#if 0
				HashMap2<u32, u32> oldToNewCasKeyOffset;
				MemoryBlock memory(64*1024);
				oldToNewCasKeyOffset.Init(memory, 1);
				Vector<u32> temp;
				Vector<u8> temp2;
				Vector<u8> temp3;
				entries.UpdateEntries(m_logger, oldToNewCasKeyOffset, temp, temp2, temp3);
				#endif

				SCOPED_READ_LOCK(entries.lock, lock3);
				writeLine(line.Clear().Append(TCV("   SharedInputs:")));
				writePathsFromOffsets(bucket, entries.sharedInputCasKeyOffsets);
				u32 index = 0;
				for (auto& entry : entries.entries)
				{
					writeLine(line.Clear().Appendf(TC("  #%u (%s)"), index, TimeToText(GetFileTimeAsTime(GetSystemTimeAsFileTime() - (m_creationTime + entry.creationTime)), true).str));
					writeLine(line.Clear().Append(TCV("   InputRanges:")));
					BinaryReader sharedReader(entries.sharedInputCasKeyOffsets);
					BinaryReader rangeReader(entry.sharedInputCasKeyOffsetRanges);
					u32 sharedIndex = 0;
					while (rangeReader.GetLeft())
					{
						u64 begin = rangeReader.Read7BitEncoded();
						u64 end = rangeReader.Read7BitEncoded();

						while (begin != sharedReader.GetPosition())
						{
							sharedReader.Read7BitEncoded();
							++sharedIndex;
						}
						u32 startIndex = sharedIndex;
						while (end != sharedReader.GetPosition())
						{
							sharedReader.Read7BitEncoded();
							++sharedIndex;
						}

						writeLine(line.Clear().Appendf(TC("          %llu - %llu   (%llu - %llu)"), startIndex, sharedIndex-1, begin, end));
					}

					writeLine(line.Clear().Append(TCV("   ExtraInputs:")));
					writePathsFromOffsets(bucket, entry.extraInputCasKeyOffsets);
					writeLine(line.Clear().Append(TCV("   Outputs:")));
					writePathsFromOffsets(bucket, entry.outputCasKeyOffsets);
					++index;
				}
			};

		if (command.Equals(TCV("content")))
		{
			writeLine(TCV("UbaCache server summary"));

			StringBufferBase& filterString = additionalInfo;

			u64 now = GetSystemTimeAsFileTime();

			Vector<u8> temp;

			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				Bucket& bucket = kv.second;
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock2);

				for (auto& kv2 : bucket.m_cacheEntryLookup)
				{
					CacheEntries& entries = kv2.second;
					SCOPED_READ_LOCK(entries.lock, lock3);

					Set<u32> visibleIndices;
					if (filterString.count)
					{
						u32 index = 0;
						auto findString = [&](const Vector<u8>& offsets)
							{
								BinaryReader reader2(offsets);
								while (reader2.GetLeft())
								{
									u64 offset = reader2.Read7BitEncoded();
									CasKey casKey;
									StringBuffer<> path;
									bucket.m_casKeyTable.GetPathAndKey(path, casKey, bucket.m_pathTable, offset);
									if (path.Contains(filterString.data))
										return true;
									if (Contains(CasKeyString(casKey).str, filterString.data))
										return true;
								}
								return false;
							};

						for (auto& entry : entries.entries)
						{
							entries.Flatten(temp, entry);
							if (findString(temp) || findString(entry.outputCasKeyOffsets))
								visibleIndices.insert(index);
							++index;
						}
						if (visibleIndices.empty())
							continue;
					}

					writeLine(line.Clear().Appendf(TC("Key: %s"), CasKeyString(kv2.first).str));

					u32 index = 0;
					for (auto& entry : entries.entries)
					{
						if (!visibleIndices.empty() && visibleIndices.find(index) == visibleIndices.end())
						{
							++index;
							continue;
						}

						u64 age = GetFileTimeAsTime(now - (m_creationTime + entry.creationTime));
						writeLine(line.Clear().Appendf(TC("  #%u (%s ago)"), index, TimeToText(age, true).str));

						writeLine(line.Clear().Append(TCV("   Inputs:")));
						entries.Flatten(temp, entry);
						writePathsFromOffsets(bucket, temp);
						writeLine(line.Clear().Append(TCV("   Outputs:")));
						writePathsFromOffsets(bucket, entry.outputCasKeyOffsets);
						if (!entry.inputCasRefs.empty())
						{
							writeLine(line.Clear().Append(TCV("   InputCasRefs:")));
							writePathsFromOffsets(bucket, entry.inputCasRefs);
						}
						++index;
					}
				}
			}
		}
		else if (command.Equals(TCV("status")))
		{
			writeLine(TCV("UbaCacheServer status"));
			writeLine(line.Clear().Appendf(TC("  CreationTime: %s ago"), TimeToText(GetFileTimeAsTime(GetSystemTimeAsFileTime() - m_creationTime), true).str));
			writeLine(line.Clear().Appendf(TC("  UpTime: %s"), TimeToText(GetTime() - m_bootTime, true).str));
			writeLine(line.Clear().Appendf(TC("  Longest maintenance: %s"), TimeToText(m_longestMaintenance).str));
			writeLine(line.Clear().Appendf(TC("  Buckets:")));
			u32 index = 0;

			{
				SCOPED_FUTEX(m_bucketsLock, bucketsLock);
				for (auto& kv : m_buckets)
				{
					kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
					auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
					Bucket& bucket = kv.second;
					SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock2);
					u64 mostEntries = 0;
					CasKey mostEntriesKey;
					u64 lastUsed = 0;
					u64 totalEntryCount = 0;
					u64 expiredEntryCount = 0;
					u64 totalKeySharedBytes = 0;
					u64 totalCountHasOutputAsInput = 0;
					u64 totalEntryBytes = 0;

					u64 lastUseTimeLimit = 0;
					if (m_expirationTimeSeconds)
					{
						u64 secondsSinceCreation = GetFileTimeAsSeconds(GetSystemTimeAsFileTime() - m_creationTime);
						if (secondsSinceCreation > m_expirationTimeSeconds)
							lastUseTimeLimit = GetSecondsAsFileTime(secondsSinceCreation - m_expirationTimeSeconds);
					}

					for (auto& kv2 : bucket.m_cacheEntryLookup)
					{
						CacheEntries& entries = kv2.second;
						SCOPED_READ_LOCK(entries.lock, lock3);
						totalKeySharedBytes += entries.GetSharedSize();
						totalEntryBytes += entries.GetTotalSize(CacheNetworkVersion, true);
						if (mostEntries < entries.entries.size())
						{
							mostEntries = u64(entries.entries.size());
							mostEntriesKey = kv2.first;
						}
						for (auto& entry : entries.entries)
						{
							lastUsed = Max(lastUsed, entry.lastUsedTime);

							if (entry.creationTime < lastUseTimeLimit && entry.lastUsedTime < lastUseTimeLimit)
								++expiredEntryCount;
						}
						totalEntryCount += entries.entries.size();
						for (auto& entry : entries.entries)
							if (!entry.inputCasRefs.empty())
							{
								++totalCountHasOutputAsInput;
								break;
							}
					}
					lock2.Leave();
					u64 lastUsedTime = 0;
					if (lastUsed)
						lastUsedTime = GetFileTimeAsTime(GetSystemTimeAsFileTime() - (m_creationTime + lastUsed));

					writeLine(line.Clear().Appendf(TC("    #%u - %llu (v%u)"), index++, kv.first, bucket.m_pathTable.GetVersion()));
					writeLine(line.Clear().Appendf(TC("      PathTable: %llu (%s)"), bucket.m_pathTable.GetPathCount(), BytesToText(bucket.m_pathTable.GetSize()).str));
					writeLine(line.Clear().Appendf(TC("      CasKeyTable: %llu (%s)"), bucket.m_casKeyTable.GetKeyCount(), BytesToText(bucket.m_casKeyTable.GetSize()).str));
					writeLine(line.Clear().Appendf(TC("      Keys: %llu (%s)"), bucket.m_cacheEntryLookup.size(), BytesToText(totalEntryBytes).str));
					writeLine(line.Clear().Appendf(TC("      KeysWithInputsFromOutputs: %llu"), totalCountHasOutputAsInput));
					writeLine(line.Clear().Appendf(TC("      KeyMostEntries: %llu (%s)"), mostEntries, CasKeyString(mostEntriesKey).str));
					writeLine(line.Clear().Appendf(TC("      TotalEntries: %llu"), totalEntryCount));
					writeLine(line.Clear().Appendf(TC("      TotalKeySharedEntry: %s"), BytesToText(totalKeySharedBytes).str));
					writeLine(line.Clear().Appendf(TC("      LastEntryUsed: %s ago"), TimeToText(lastUsedTime, true).str));
					writeLine(line.Clear().Appendf(TC("      ExpiredEntries: %llu"), expiredEntryCount));
				}
			}
			u64 totalCasSize = 0;
			u64 totalCasCount = 0;
			m_storage.TraverseAllCasFiles([&](const CasKey& casKey, u64 size) { ++totalCasCount; totalCasSize += size; });
			writeLine(line.Clear().Appendf(TC("  CasDb:")));
			writeLine(line.Clear().Appendf(TC("    Count: %llu"), totalCasCount));
			writeLine(line.Clear().Appendf(TC("    Size: %s"), BytesToText(totalCasSize).str));
		}
		else if (command.Equals(TCV("validate")))
		{
			writeLine(line.Clear().Appendf(TC("  Buckets:")));
			{
				u32 index = 0;
				SCOPED_FUTEX(m_bucketsLock, bucketsLock);
				for (auto& kv : m_buckets)
				{
					kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
					auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
					bool printInvalid = true;
					bool printLargestDiff = false;
					u32 largestDiff = 0;
					CasKey largestDiffKey;
					u64 mostEntries = 0;
					u64 keysWithInvalidSharedInputs = 0;
					u64 invalidExtraInputs = 0;
					u64 totalExtraInputs = 0;
					u64 entriesWithBadExtra = 0;
					u64 entriesWithDuplicatedExtra = 0;
					Bucket& bucket = kv.second;
					SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock2);
					for (auto& kv2 : bucket.m_cacheEntryLookup)
					{
						CacheEntries& entries = kv2.second;
						SCOPED_READ_LOCK(entries.lock, lock3);

						Set<u32> sharedOffsets;
						UnorderedMap<u32, u32> positionToIndex;
						BinaryReader sharedInputsReader(entries.sharedInputCasKeyOffsets);
						bool hasInvalidSharedInputs = false;
						u32 sharedIndex = 0;
						while (sharedInputsReader.GetLeft())
						{
							positionToIndex[u32(sharedInputsReader.GetPosition())] = sharedIndex++;
							u32 offset = u32(sharedInputsReader.Read7BitEncoded());
							sharedOffsets.insert(offset);
							CasKey casKey;
							StringBuffer<> path;
							bucket.m_casKeyTable.GetPathAndKey(path, casKey, bucket.m_pathTable, offset);
							if (path.count <= 2)
								hasInvalidSharedInputs = true;
						}
						positionToIndex[u32(sharedInputsReader.GetPosition())] = sharedIndex++;
						if (hasInvalidSharedInputs)
							++keysWithInvalidSharedInputs;

						u32 minCount = ~0u;
						u32 maxCount = 0;

						if (mostEntries < entries.entries.size())
							mostEntries = entries.entries.size();

						bool hasInvalidExtraInputs = false;
						bool hasDuplicatedExtraInputs = false;
						bool hasEntriesWithBadExtra = false;
						u32 entryIndex = 0;
						for (auto& entry : entries.entries)
						{
							++totalExtraInputs;

							u32 inputsCount = 0;

							BinaryReader rangesReader(entry.sharedInputCasKeyOffsetRanges);
							while (rangesReader.GetLeft())
							{
								u32 begin = u32(rangesReader.Read7BitEncoded());
								u32 end = u32(rangesReader.Read7BitEncoded());
								auto f1 = positionToIndex.find(begin);
								auto f2 = positionToIndex.find(end);
								UBA_ASSERT(f1 != positionToIndex.end());
								UBA_ASSERT(f2 != positionToIndex.end());
								u32 count = f2->second - f1->second;
								UBA_ASSERT(count);
								inputsCount += count;
							}

							Set<u32> extras;
							BinaryReader extraInputsReader(entry.extraInputCasKeyOffsets);
							while (extraInputsReader.GetLeft())
							{
								u32 offset = u32(extraInputsReader.Read7BitEncoded());
								++inputsCount;

								if (!hasDuplicatedExtraInputs && !extras.insert(offset).second)
									hasDuplicatedExtraInputs = true;

								if (!hasEntriesWithBadExtra && sharedOffsets.find(offset) != sharedOffsets.end())
								{
									#if 0
									u64 fileSize = entries.GetTotalSize(CacheNetworkVersion, true);
									FileAccessor fa(m_logger, TC("e:\\temp\\CacheEntry.bin"));
									fa.CreateMemoryWrite(false, DefaultAttributes(), fileSize);
									BinaryWriter fileWriter(fa.GetData(), 0, fileSize);
									entries.Write(fileWriter, CacheNetworkVersion, true);
									fa.Close();

									HashMap2<u32, u32> oldToNewCasKeyOffset;
									MemoryBlock memory(64*1024);
									oldToNewCasKeyOffset.Init(memory, 1);
									Vector<u32> temp;
									Vector<u8> temp2;
									Vector<u8> temp3;
									entries.UpdateEntries(m_logger, oldToNewCasKeyOffset, temp, temp2, temp3);
									#endif
									
									hasEntriesWithBadExtra = true;
								}
								
								CasKey casKey;
								StringBuffer<> path;
								bucket.m_casKeyTable.GetPathAndKey(path, casKey, bucket.m_pathTable, offset);
								if (path.count <= 2)
									hasInvalidExtraInputs = true;
							}
							if (hasEntriesWithBadExtra)
								++entriesWithBadExtra;
							if (hasInvalidExtraInputs)
								++invalidExtraInputs;
							if (hasDuplicatedExtraInputs)
								++entriesWithDuplicatedExtra;
#if 0
							if (printInvalid && (hasInvalidSharedInputs || hasEntriesWithBadExtra || hasInvalidExtraInputs))
							{
								writeLine(line.Clear().Appendf(TC("EntryIndex: %u InvalidShared: %u BadExtra: %u InvalidExtra: %u"), entryIndex, hasInvalidSharedInputs, hasEntriesWithBadExtra, hasInvalidExtraInputs));
								printInvalid = false;
								writeEntry(bucket, entries);
								break;
							}
#endif
							++entryIndex;

							if (inputsCount < minCount)
								minCount = inputsCount;
							if (inputsCount > maxCount)
								maxCount = inputsCount;
						}
						if (!printInvalid)
							break;

						u32 diff = maxCount - minCount;
						if (diff > largestDiff)
						{
							largestDiff = diff;
							largestDiffKey = kv2.first;
						}
					}
					lock2.Leave();

					writeLine(line.Clear().Appendf(TC("    #%u - %llu (v%u)"), index++, kv.first, bucket.m_pathTable.GetVersion()));
					writeLine(line.Clear().Appendf(TC("      Invalid shared: %llu/%llu"), keysWithInvalidSharedInputs, (bucket.m_cacheEntryLookup.size())));
					writeLine(line.Clear().Appendf(TC("      Invalid extra: %llu/%llu"), invalidExtraInputs, totalExtraInputs));
					writeLine(line.Clear().Appendf(TC("      With bad extra: %llu"), entriesWithBadExtra));
					writeLine(line.Clear().Appendf(TC("      With duplicated extra: %llu"), entriesWithDuplicatedExtra));
					writeLine(line.Clear().Appendf(TC("      LargestDiff: %u"), largestDiff));
					writeLine(line.Clear().Appendf(TC("      MostEntries: %llu"), mostEntries));

					if (largestDiff && printInvalid && printLargestDiff)
					{
						writeEntry(bucket, bucket.m_cacheEntryLookup[largestDiffKey]);
					}
				}
			}
		}
		else if (command.Equals(TCV("updateentries")))
		{
			HashMap2<u32, u32> oldToNewCasKeyOffset;
			MemoryBlock memory(TC("UpdateEntries"), 64*1024);
			oldToNewCasKeyOffset.Init(memory, 1);
			Vector<u32> temp;
			Vector<u8> temp2;
			Vector<u8> temp3;

			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				Bucket& bucket = kv.second;
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lookupLock);
				Vector<CasKey> zeroRefKeys;
				u64 removed = 0;
				for (auto& kv2 : bucket.m_cacheEntryLookup)
				{
					CacheEntries& entries = kv2.second;
					SCOPED_WRITE_LOCK(entries.lock, lock3);
					entries.UpdateEntries(m_logger, oldToNewCasKeyOffset, temp, temp2, temp3, [&](const CacheEntry& corruptEntry)
						{
							ReleaseCacheEntryRefs(bucket, corruptEntry, zeroRefKeys, bucket.m_casKeyTable.GetSize());
							++removed;
						});
				}
				lookupLock.Leave();
				QueueCasDrops(zeroRefKeys);
				bucket.totalEntryCount -= Min(bucket.totalEntryCount, removed);
				m_totalEntryCount -= Min(m_totalEntryCount.load(), removed);
				if (removed)
					bucket.hasDeletedEntries = true;
				bucket.needsSave = true;
			}
		}
		else if (command.Equals(TCV("pathtable")))
		{
			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				Bucket& bucket = kv.second;
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock2);

				writeLine(line.Clear().Appendf(TC("Bucket #%u"), bucket.index));

				Set<TString> sortedPaths;

				bucket.m_pathTable.TraversePaths([&](const StringView& path)
					{
						if (!sortedPaths.emplace(path.data).second)
							writeLine(TCV("EEEEERRRRRROOOORRRR!!!!!!"));
					});

				for (auto& path : sortedPaths)
					writeLine(line.Clear().Append(TCV("   ")).Append(path));
			}
		}
		else if (command.Equals(TCV("usedpaths")))
		{
			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				Bucket& bucket = kv.second;
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock2);

				writeLine(line.Clear().Appendf(TC("Bucket #%u"), bucket.index));

				Set<TString> sortedPaths;

				BinaryReader tableReader(bucket.m_casKeyTable.GetMemory(), 0, bucket.m_casKeyTable.GetSize());
				while (tableReader.GetLeft())
				{
					u32 stringOffset = (u32)tableReader.Read7BitEncoded();
					tableReader.ReadCasKey();
					StringBuffer<> path;
					bucket.m_pathTable.GetString(path, stringOffset);
					sortedPaths.emplace(path.data);
				}

				for (auto& path : sortedPaths)
					writeLine(line.Clear().Append(TCV("   ")).Append(path));
			}
		}
		else if (command.Equals(TCV("usedsegments")))
		{
			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				UnorderedMap<u32, u32> segments;

				Bucket& bucket = kv.second;
				SCOPED_READ_LOCK(bucket.m_cacheEntryLookupLock, lock2);

				writeLine(line.Clear().Appendf(TC("Bucket #%u"), bucket.index));

				BinaryReader tableReader(bucket.m_pathTable.GetMemory(), bucket.m_pathTable.GetCommonSize(), bucket.m_pathTable.GetSize());
				while (tableReader.GetLeft())
				{
					tableReader.Read7BitEncoded(); // parent
					u32 strOffset = u32(tableReader.Read7BitEncoded());
					if (strOffset == 0)
					{
						strOffset = u32(tableReader.GetPosition());
						tableReader.SkipString();
					}
					++segments[strOffset];
				}

				Map<u32, Vector<TString>> sortedSegments;

				for (auto& kv2 : segments)
				{
					tableReader.SetPosition(kv2.first);
					StringBuffer<> segment;
					tableReader.ReadString(segment);
					sortedSegments[1000000 - kv2.second].push_back(segment.data);
				}
				for (auto& kv2 : sortedSegments)
				{
					writeLine(line.Clear().Append(TCV("  ")).AppendValue(1000000 - kv2.first));
					for (auto& str : kv2.second)
						writeLine(line.Clear().Append(TCV("    ")).Append(str));
				}
			}
		}
		else if (command.Equals(TCV("largestsharedinput")))
		{
			CacheEntries* largestEntries = nullptr;
			Bucket* largestEntriesBucket = nullptr;
			u64 largestSize = 0;
			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				Bucket& bucket = kv.second;
				for (auto& kv2 : bucket.m_cacheEntryLookup)
				{
					CacheEntries& entries = kv2.second;
					SCOPED_READ_LOCK(entries.lock, lock3);
					if (entries.sharedInputCasKeyOffsets.size() <= largestSize)
						continue;
					largestSize = entries.sharedInputCasKeyOffsets.size();
					largestEntries = &entries;
					largestEntriesBucket = &bucket;
				}
			}
			writeLine(line.Clear().Append(TCV("Largest entry (based on shared inputs)")));
			if (largestEntries)
				writeEntry(*largestEntriesBucket, *largestEntries);
		}
		else if (command.Equals(TCV("largestentry")))
		{
			CacheEntries* largestEntries = nullptr;
			Bucket* largestEntriesBucket = nullptr;
			u64 largestSize = 0;
			SCOPED_FUTEX(m_bucketsLock, bucketsLock);
			for (auto& kv : m_buckets)
			{
				kv.second.activeUseLock.EnterRead(); // block exclusive compaction (table swap + entry rewrite) while reading
				auto useGuard = MakeGuard([&]() { kv.second.activeUseLock.LeaveRead(); });
				Bucket& bucket = kv.second;
				for (auto& kv2 : bucket.m_cacheEntryLookup)
				{
					CacheEntries& entries = kv2.second;
					u64 totalSize = entries.GetTotalSize(CacheNetworkVersion, true);
					SCOPED_READ_LOCK(entries.lock, lock3);
					if (totalSize <= largestSize)
						continue;
					largestSize = totalSize;
					largestEntries = &entries;
					largestEntriesBucket = &bucket;
				}
			}
			writeLine(line.Clear().Appendf(TC("Largest entry (based on total size of %s)"), BytesToText(largestSize).str));
			if (largestEntries)
				writeEntry(*largestEntriesBucket, *largestEntries);
		}
		else if (command.Equals(TCV("obliterate")))
		{
			m_shouldWipe = true;
			writeLine(line.Clear().Appendf(TC("Cache server database obliteration queued!")));
		}
		else if (command.Equals(TCV("maintenance")))
		{
			m_forceAllSteps = true;
			RequestMaintenance();
			writeLine(line.Clear().Appendf(TC("Cache server maintenance queued!")));
		}
		else if (command.Equals(TCV("save")))
		{
			Save();
		}
		else
		{
			writeLine(line.Clear().Appendf(TC("Unknown command: %s"), command.data));
		}

		Write("", 1);

		if (!writeSuccess || !file.Close())
			return false;

		CasKey key;
		bool deferCreation = false;
		if (!m_storage.StoreCasFile(key, tempFile.data, CasKeyZero, deferCreation))
			return false;

		writer.WriteCasKey(key);

		DeleteFileW(tempFile.data);
		return true;
	}
}
