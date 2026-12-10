// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaCacheClient.h"
#include "UbaCacheBucket.h"
#include "UbaCacheServer.h"
#include "UbaCompactTables.h"
#include "UbaFileAccessor.h"
#include "UbaHashMap.h"
#include "UbaNetworkBackendTcp.h"
#include "UbaNetworkClient.h"
#include "UbaNetworkMessage.h"
#include "UbaNetworkServer.h"
#include "UbaProcessStartInfo.h"
#include "UbaRootPaths.h"
#include "UbaSessionServer.h"
#include "UbaStorageServer.h"

UBA_DEFINE_TEST_GROUP(Cache, 80)

namespace uba
{
	template<typename Key, typename Value, typename Hash = std::hash<Key>, typename EqualTo = std::equal_to<Key>>
	using GrowingNoLockUnorderedMap = UnorderedMap<Key, Value, Hash, EqualTo, GrowingAllocatorNoLock>;

	struct TestRecord
	{
		Set<u32> offsets;
		u32 expectedRangeCount;
		u32 expectedExtraCount;
	};

	bool CheckCacheEntry(Logger& logger, CacheEntries& entries, CacheEntry& entry, const TestRecord* rec, bool checkOffsets, bool checkExpectedCounts)
	{
		Set<u32> sharedOffsets;
		{
			BinaryReader sharedReader(entries.sharedInputCasKeyOffsets);
			while (sharedReader.GetLeft())
				CHECK_TRUE(sharedOffsets.insert(u32(sharedReader.Read7BitEncoded())).second);
		}

		Set<u32> entryOffsets;

		u32 rangeCount = 0;
		BinaryReader rangeReader(entry.sharedInputCasKeyOffsetRanges);
		while (rangeReader.GetLeft())
		{
			++rangeCount;
			u64 begin = rangeReader.Read7BitEncoded();
			u64 end = rangeReader.Read7BitEncoded();
			BinaryReader sharedReader(entries.sharedInputCasKeyOffsets.data(), begin, end);
			while (sharedReader.GetLeft())
			{
				u64 offset;
				CHECK_TRUE(sharedReader.TryRead7BitEncoded(offset));
				CHECK_TRUE(entryOffsets.insert(u32(offset)).second);
			}
		}

		u32 extraCount = 0;
		BinaryReader extraReader(entry.extraInputCasKeyOffsets);
		while (extraReader.GetLeft())
		{
			++extraCount;
			u32 offset = u32(extraReader.Read7BitEncoded());
			CHECK_TRUE(sharedOffsets.find(offset) == sharedOffsets.end());
			CHECK_TRUE(entryOffsets.insert(offset).second);
		}

		if (rec)
		{
			if (checkExpectedCounts)
			{
				CHECK_TRUE(rangeCount == rec->expectedRangeCount);
				CHECK_TRUE(extraCount == rec->expectedExtraCount);
			}

			if (checkOffsets)
			{
				CHECK_TRUE(rec->offsets == entryOffsets);
			}
			else
			{
				CHECK_TRUE(rec->offsets.size() == entryOffsets.size());
			}
		}
		return true;
	}

	void UpdateCacheEntries(LoggerWithWriter& logger, CacheEntries& entries, u32 multiplier)
	{
		HashMap2<u32, u32> oldToNewCasKeyOffset;
		MemoryBlock memory(TC("UpdateCacheEntries"), 64*1024);
		oldToNewCasKeyOffset.Init(memory, 100);
		if (multiplier)
			for (u32 i=0; i!=200; ++i)
				oldToNewCasKeyOffset.Insert(i) = i * multiplier;
		Vector<u32> temp;
		Vector<u8> temp2;
		Vector<u8> temp3;
		entries.UpdateEntries(logger, oldToNewCasKeyOffset, temp, temp2, temp3);
	}

	UBA_TEST(Cache, Entry)
	{
		CacheEntries entries;

		using Record = TestRecord;
		auto CheckEntry = [&](CacheEntry& entry, const Record* rec, bool checkOffsets, bool checkExpectedCounts) { return CheckCacheEntry(logger, entries, entry, rec, checkOffsets, checkExpectedCounts); };

		auto AddEntry = [&](const Record& rec, bool checkExpectedCount)
			{
				Vector<u8> inputOffsets;
				u64 bytes = 0;
				for (u32 i : rec.offsets)
					bytes += Get7BitEncodedCount(i);
				inputOffsets.resize(bytes);
				BinaryWriter writer(inputOffsets.data(), 0, inputOffsets.size());
				for (u32 i : rec.offsets)
					writer.Write7BitEncoded(i);

				CacheEntry entry;
				entries.BuildInputs(entry, rec.offsets);
				entries.entries.push_back(entry);
				return CheckEntry(entry, &rec, true, checkExpectedCount);
			};

		auto UpdateEntries = [&](u32 multiplier) { UpdateCacheEntries(logger, entries, multiplier); };

		auto Clear = [&]()
			{
				entries.entries.clear();
				entries.sharedInputCasKeyOffsets.clear();
				entries.sharedLogLines.clear();
				entries.idCounter = 0;
				entries.primaryId = ~0u; // Id of entry that shared offsets was made from
			};

		#if 0
		StorageImpl* storageImpl  = nullptr;
		CompactCasKeyTable* cckt = nullptr;
		#if PLATFORM_WINDOWS
		FileAccessor fa(logger, TC("e:\\temp\\CacheEntry.bin"));
		#else
		FileAccessor fa(logger, TC("/mnt/e/temp/CacheEntry.bin"));
		#endif
		fa.OpenMemoryRead();
		BinaryReader fileReader(fa.GetData(), 0, fa.GetSize());
		entries.ReadFromDisk(logger, fileReader, 9);
		fa.Close();
		//UpdateEntries(0);
		for (auto& entry : entries.entries)
			CHECK_TRUE(CheckEntry(entry, nullptr, false, false));
		return true;
		#endif

		Vector<Record> records0 = 
		{
			{ { 1 }, 1, 0 },
			{ { 0 }, 0, 1 },
		};

		Vector<Record> records1 = 
		{
			{ { 1, 4 }, 1, 0 },
			{ { 1, 2, 3, 4 }, 1, 2 },
			{ { 1, 2, 3, 4, 5 }, 1, 3 },
			{ { 1, 2, 3, 4, 5, 6 }, 1, 4 },
		};

		Vector<Record> records2 = 
		{
			{ { 1, 4, 6 }, 1, 0 },
			{ { 0, 4, 6 }, 1, 1 },
			{ { 2, 4, 6 }, 1, 1 },
			{ { 1, 4, 5 }, 1, 1 },
			{ { 1, 4, 7 }, 1, 1 },
			{ { 1, 3, 6 }, 2, 1 },
			{ { 1, 5, 6 }, 2, 1 },
			{ { 1, 5, 7 }, 1, 2 },
			{ { 1, 3, 5, 7 }, 1, 3 },
			{ { 1, 3, 5, 7, 8 }, 1, 4 },
			{ { 1, 4, 6, 7 }, 1, 1 },
			{ { 1, 4, 6, 7, 8 }, 1, 2 },
			{ { 0, 1, 4, 6 }, 1, 1 },
			{ { 1, 4, 5, 6 }, 1, 1 },
			{ { 0, 1 }, 1, 1 },
			{ { 0, 2 }, 0, 2 },
			{ { 0, 4 }, 1, 1 },
			{ { 0, 5 }, 0, 2 },
			{ { 0, 6 }, 1, 1 },
			{ { 0, 7 }, 0, 2 },
			{ { 1, 2 }, 1, 1 },
			{ { 1, 4 }, 1, 0 },
			{ { 1, 5 }, 1, 1 },
			{ { 1, 6 }, 2, 0 },
			{ { 1, 7 }, 1, 1 },
			{ { 2, 4 }, 1, 1 },
			{ { 2, 3 }, 0, 2 },
			{ { 7, 8 }, 0, 2 },
			{ { 0 }, 0, 1 },
			{ { 1 }, 1, 0 },
			{ { 2 }, 0, 1 },
			{ { 3 }, 0, 1 },
			{ { 4 }, 1, 0 },
			{ { 5 }, 0, 1 },
			{ { 6 }, 1, 0 },
			{ { 7 }, 0, 1 },
		};

		Vector<Record> records3 = 
		{
			{ { 2, 4, 6, 10, 14, 18 }, 1, 0 },
			{ { 2, 4, 6, 10, 14, 18 }, 1, 0 },
			{ { 2, 4, 5, 10, 15, 18 }, 3, 2 },
			{ { 2, 4, 6, 10, 19, 20 }, 1, 2 },
			{ { 0, 1 }, 0, 2 },
			{ { 4, 10, 18 }, 3, 0 },
			{ { 7, 8 }, 0, 2 },
			{ { 6, 7, 8 }, 1, 2 },
			{ { 5, 6, 7, 8 }, 1, 3 },
			{ { 2, 4, 6, 7, 8, 10, 14 }, 1, 2 },
			{ { 2, 4, 6, 7, 8, 10, 14, 18 }, 1, 2 },
			{ { 7, 8, 10 }, 1, 2 },
			{ { 7, 8, 10, 14, 18 }, 1, 2 },
			{ { 4, 7, 14, 18 }, 2, 1 },
		};

		Vector<Record> records4 = 
		{
			{ { 1, 4, 7 }, 1, 0 },
			{ { 1, 5, 6 }, 1, 2 },
		};

		Vector<Record> records5 = 
		{
			{ { 1, 3, 6 }, 1, 0 },
			{ { 1, 3, 5, 7 }, 1, 2 },
		};

		Vector<Record>* recordGroups[] =
		{
			&records0,
			&records1,
			&records2,
			&records3,
			&records4,
			&records5,
		};

		for (auto recordsPtr : recordGroups)
		{
			auto& records = *recordsPtr;
			Clear();
			for (auto& rec : records)
				CHECK_TRUE(AddEntry(rec, true));
			for (u32 i=0; i!=4; ++i)
			{
				entries.sharedInputCasKeyOffsets.reserve(entries.sharedInputCasKeyOffsets.size() + 64);
				for (auto& entry : entries.entries)
				{
					entry.sharedInputCasKeyOffsetRanges.reserve(entry.sharedInputCasKeyOffsetRanges.size() + 64);
					entry.extraInputCasKeyOffsets.reserve(entry.extraInputCasKeyOffsets.size() + 64);
					entry.outputCasKeyOffsets.reserve(entry.outputCasKeyOffsets.size() + 64);
					entry.inputCasRefs.reserve(entry.inputCasRefs.size() + 64);
				}
				UpdateEntries(i);
				CHECK_TRUE(entries.sharedInputCasKeyOffsets.capacity() == entries.sharedInputCasKeyOffsets.size());
				u32 index = 0;
				for (auto& entry : entries.entries)
				{
					CHECK_TRUE(entry.sharedInputCasKeyOffsetRanges.capacity() == entry.sharedInputCasKeyOffsetRanges.size());
					CHECK_TRUE(entry.extraInputCasKeyOffsets.capacity() == entry.extraInputCasKeyOffsets.size());
					CHECK_TRUE(entry.outputCasKeyOffsets.capacity() == entry.outputCasKeyOffsets.size());
					CHECK_TRUE(entry.inputCasRefs.capacity() == entry.inputCasRefs.size());
					CHECK_TRUE(CheckEntry(entry, &records[index++], i < 2, true));
				}
			}
		}

		for (auto recordsPtr : recordGroups)
		{
			auto& records = *recordsPtr;

			for (u32 i=0;i!=records.size(); ++i)
			{
				Clear();
				CHECK_TRUE(AddEntry(records[i], false));

				for (u32 j=0;j!=records.size(); ++j)
				{
					u32 index = (i + j + 1) % records.size();
					CHECK_TRUE(AddEntry(records[index], false));
				}
			}

		}

		return true;
	}

	void GetTestAppPath(LoggerWithWriter& logger, StringBufferBase& out);
	void InvalidateCachedInfo(StorageImpl& storage, StringBufferBase& fileName)
	{
		StringBuffer<> fixedFilePath;
		storage.InvalidateCachedFileInfo(GetKeyAndFixedName(fixedFilePath, fileName.data));
	}

	UBA_TEST(Cache, CompactPath)
	{
		for (u32 useCommon=0; useCommon<=1; ++useCommon)
		{
			const tchar* pathsStr[] =
			{
				TC("Foo/Bar/Meh.h"),
				TC("Foo/Bar/Meh.cpp"),
				TC("Foo/Bar/Moo.h"),
				TC("Foo/Boo/Rud.h"),
				TC("Foo/Boo/Rud.cpp"),
				TC(")/Boo/Rud.cpp"),
				TC("%/cl.cpp"),
				TC(")/Boo/Rud.inl"),
			};
			constexpr u32 PathCount = sizeof_array(pathsStr);

			StringBuffer<128> paths[PathCount];
			for (u32 i=0;i!=PathCount; ++i)
				paths[i].Append(pathsStr[i]).FixPathSeparators();

			CompactPathTable table(CaseInsensitiveFs, 0, 0, 3);
			table.InitMem();
			if (useCommon)
				table.AddCommonStringSegments();

			u32 offsets[PathCount];
			for (u32 i=0;i!=PathCount; ++i)
				offsets[i] = table.AddNoLock(paths[i].data, paths[i].count);

			CompactPathTable table2(CaseInsensitiveFs, 0, 0, 3);
			table2.InitMem();
			if (useCommon)
				table2.AddCommonStringSegments();

			CompactPathTable::AddContext context{table};
			for (u32 i=0;i!=PathCount; ++i)
			{
				u32 offsets2 = table2.AddNoLock(context, offsets[i]);

				StringBuffer<> temp;
				CHECK_TRUEF(table2.GetString(temp, offsets2), TC("Error getting offset %u from table2"), offsets2);
				CHECK_TRUEF(temp.Equals(paths[i].data), TC("Error adding %s to table2. Found %s"), paths[i].data, temp.data);
			}
		}

		for (u32 version=0; version<=CacheBucketVersion; ++version)
		{
			CompactPathTable table(CaseInsensitiveFs, 0, 0, version);

			StringBuffer<> str;
			u32 offset;

			auto testStr = [&](const StringView& str)
				{
					StringBuffer<> str2;
					offset = table.Add(str.data, str.count);
					table.GetString(str2, offset);
					return str.Equals(str2.data);
				};

			CHECK_TRUE(testStr(str.Append("foo")));
			CHECK_TRUE(testStr(str.Clear().Append("foo").EnsureEndsWithSlash().Append("bar.h")));
			CHECK_TRUE(testStr(str.Clear().Append(PathSeparator).Append("foo").Append(PathSeparator).Append("bar.h")));

			CompactPathTable table2(CaseInsensitiveFs, 0, 0, version);
			BinaryReader reader(table.GetMemory(), 0, table.GetSize());
			table2.ReadMem(reader, true);
			u32 offset2 = table2.Add(str.data, str.count);
			CHECK_TRUE(offset == offset2);
		}
		return true;
	}

	UBA_TEST(Cache, CompactCasKey)
	{
		CompactCasKeyTable table;
		u32 offset0 = table.AddNoLock(CasKeyZero, 0);
		u32 offset1 = table.AddNoLock(CasKeyZero, 1);
		u32 offset2 = table.AddNoLock(CasKeyZero, 2);

		CompactCasKeyTable table2;
		BinaryReader reader(table.GetMemory(), 0, table.GetSize());
		table2.ReadMem(reader, true);
		CHECK_TRUE(table2.AddNoLock(CasKeyZero, 0) == offset0);
		CHECK_TRUE(table2.AddNoLock(CasKeyZero, 1) == offset1);
		CHECK_TRUE(table2.AddNoLock(CasKeyZero, 2) == offset2);

		for (u32 i=0;i!=32;++i)
		{
			CompactCasKeyTable table3(table.GetKeyCount());
			for (u32 j=0;j!=i;++j)
				table3.AddNoLock(CasKeyZero, j);
		}
		return true;
	}

	UBA_TEST(Cache, HashTable)
	{
		{
			MemoryBlock memoryBlock(TC("TestHashTable"), 1024*1024);
			HashMap<u32, u32> casMap;
			casMap.Init(memoryBlock, 3);
			CHECK_TRUE(!casMap.Find(1));
			casMap.Insert(1) = 2;
			CHECK_TRUE(*casMap.Find(1) == 2);
			casMap.Insert(1) = 3;
			CHECK_TRUE(*casMap.Find(1) == 3);

			HashMap<u32, u32, true> casMap2;
			casMap2.Init(4);
			for (u32 i=0;i!=4; ++i)
			{
				casMap2.Insert(i) = i;
				CHECK_TRUE(*casMap2.Find(i) == i);
			}
			for (u32 i=0;i!=4; ++i)
				CHECK_TRUE(*casMap2.Find(i) == i);

			casMap2.Insert(4) = 4;
			for (u32 i=0;i!=5; ++i)
				CHECK_TRUE(*casMap2.Find(i) == i);

			for (u32 i=5;i!=1000; ++i)
			{
				CHECK_TRUE(!casMap2.Find(i));
				casMap2.Insert(i) = i;
				CHECK_TRUE(*casMap2.Find(i) == i);
			}
		}

#if 0
		struct CasFileInfo { CasFileInfo(u32 s = 0) : size(s) {} u32 size; bool isUsed; }; // These are compressed cas, should never be over 4gb
		constexpr u64 memoryReserveSize = 192*1024*1024;
		struct ProfileScope
		{
			ProfileScope() : startTime(GetTime()) {}
			~ProfileScope() { u64 duration = GetTime() - startTime; LoggerWithWriter(g_consoleLogWriter, TC("")).Info(TC("Time: %s"), TimeToText(duration).str); }
			u64 startTime;
		};

		u32 totalCasCount = 1'800'000;

		{
			ProfileScope _;
			MemoryBlock memoryBlock;
			if (!memoryBlock.Init(memoryReserveSize, nullptr, true))
				memoryBlock.Init(memoryReserveSize);

			HashMap<CasKey, CasFileInfo> casMap;
			casMap.Init(memoryBlock, totalCasCount);

			CasKey key;

			for (u32 i=0; i!=totalCasCount; ++i)
			{
				key.a = i;
				casMap.Insert(key);
			}

			for (u32 i=0; i!=totalCasCount; ++i)
			{
				key.a = i;
				casMap.Find(key);
			}
		}

		{
			ProfileScope _;
			MemoryBlock memoryBlock;
			if (!memoryBlock.Init(memoryReserveSize, nullptr, true))
				memoryBlock.Init(memoryReserveSize);

			GrowingNoLockUnorderedMap<CasKey, CasFileInfo> casMap(&memoryBlock);
			casMap.reserve(totalCasCount);

			CasKey key;

			for (u32 i=0; i!=totalCasCount; ++i)
			{
				key.a = i;
				casMap.try_emplace(key);
			}

			for (u32 i=0; i!=totalCasCount; ++i)
			{
				key.a = i;
				auto it = casMap.find(key);
			}
		}
#endif
		return true;
	}

	UBA_TEST(Cache, ClientAndServer)
	{
		LogWriter& logWriter = logger.m_writer;
		NetworkBackendTcp tcpBackend(logWriter);

		StringBuffer<MaxPath> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));

		StringBuffer<MaxPath> inputFile;
		StringBuffer<MaxPath> outputFile;

		{
			bool ctorSuccess = true;
			NetworkServer server(ctorSuccess, { logWriter });

			CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

			StorageServerCreateInfo storageServerInfo(server, rootDir.data, logWriter);
			storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
			auto& storageServer = *new StorageServer(storageServerInfo);
			auto ssg = MakeGuard([&]() { delete &storageServer; });

			CacheServerCreateInfo csci(storageServer, rootDir.data, logWriter);
			CacheServer cacheServer(csci);
			CHECK_TRUE(cacheServer.Load(false));

			SessionServerCreateInfo sessionInfo(storageServer, server, logWriter);
			sessionInfo.rootDir = rootDir.data;
			auto& session = *new SessionServer(sessionInfo);
			auto sg = MakeGuard([&]() { delete &session; });

			u16 port = 1356;
			CHECK_TRUE(server.StartListen(tcpBackend, port));
			auto disconnectServer = MakeGuard([&]() { server.DisconnectClients(); });

			StringBuffer<MaxPath> workingDir;
			workingDir.Append(testRootDir).Append(TCV("WorkingDir"));
			CHECK_TRUE(DeleteAllFiles(logger, workingDir.data));
			CHECK_TRUE(storageServer.CreateDirectory(workingDir.data));
			CHECK_TRUE(DeleteAllFiles(logger, workingDir.data, false));

			StringBuffer<> testApp;
			GetTestAppPath(logger, testApp);

			StringView content(TCV("Foo"));

			CHECK_TRUE(CreateTestFile(inputFile, logger, workingDir, TCV("Input.txt"), content));

			Vector<tchar> data;
			data.resize(sizeof(Guid)*100000);
			for (u32 i=0;i!=100000; ++i)
				CreateGuid(((Guid*)data.data())[i]);
			content = StringView(data.data(), u32(data.size()));

			CHECK_TRUE(CreateTestFile(outputFile, logger, workingDir, TCV("Output.exe"), content, DefaultAttributes(true)));

			StackBinaryWriter<256> inputs;
			inputs.WriteString(inputFile);

			StackBinaryWriter<256> outputs;
			outputs.WriteString(outputFile);

			StackBinaryWriter<256> logLines;
			logLines.WriteString(TC("Hello"));
			logLines.WriteByte(1);

			ProcessStartInfo psi;
			psi.application = testApp.data;

			{
				NetworkClient client(ctorSuccess, { logWriter });
				CacheClientCreateInfo ccci(logWriter, storageServer, client, session);
				ccci.useRoots = false;
				ccci.useMappingForCreatedCas = false; // Needed since cacheclient and server shares same cas and we don't want cas to be evicted
				CacheClient cacheClient(ccci);

				CHECK_TRUE(client.Connect(tcpBackend, TC("127.0.0.1"), port));
				auto disconnectClient = MakeGuard([&]() { client.Disconnect(); });

				//cacheClient.RegisterPathHash(workingDir.data, CasKey(1, 2, 3));

				{
					CacheResult result;
					CHECK_TRUE(!cacheClient.FetchFromCache(result, RootPaths(), 0, psi));
					CHECK_TRUE(!result.hit);
					CHECK_TRUE(cacheClient.WriteToCache(RootPaths(), 0, psi, inputs.GetData(), inputs.GetPosition(), outputs.GetData(), outputs.GetPosition(), logLines.GetData(), logLines.GetPosition()));
					CHECK_TRUE(DeleteFileW(outputFile.data));
					CHECK_TRUE(!FileExists(logger, outputFile.data));
					CHECK_TRUE(cacheClient.FetchFromCache(result, RootPaths(), 0, psi));
					CHECK_TRUE(FileExists(logger, outputFile.data));
					CHECK_TRUE(result.logLines.size() == 1);
					CHECK_TRUE(result.logLines[0].text == TC("Hello"));
				}

				{
					CHECK_TRUE(DeleteFileW(inputFile.data));
					CHECK_TRUE(CreateTestFile(inputFile, logger, workingDir, TCV("Input.txt"), TCV("Bar")));
					InvalidateCachedInfo(storageServer, inputFile);

					CacheResult result;
					CHECK_TRUE(!cacheClient.FetchFromCache(result, RootPaths(), 0, psi));
					CHECK_TRUE(!result.hit);

					CHECK_TRUE(cacheClient.WriteToCache(RootPaths(), 0, psi, inputs.GetData(), inputs.GetPosition(), outputs.GetData(), outputs.GetPosition(), logLines.GetData(), logLines.GetPosition()));

					CHECK_TRUE(DeleteFileW(outputFile.data));
					CHECK_TRUE(!FileExists(logger, outputFile.data));
					CHECK_TRUE(cacheClient.FetchFromCache(result, RootPaths(), 0, psi));
					CHECK_TRUE(FileExists(logger, outputFile.data));

					#if !PLATFORM_WINDOWS
					CHECK_TRUE(IsExecutable(GetFileAttributesW(outputFile.data)));
					#endif

					CHECK_TRUE(result.logLines.size() == 1);
					CHECK_TRUE(result.logLines[0].text == TC("Hello"));
				}
			}

			CHECK_TRUE(cacheServer.RunMaintenance(true, true, []() { return false; }));

			{
				NetworkClient client(ctorSuccess, { logWriter });
				CacheClientCreateInfo ccci(logWriter, storageServer, client, session);
				ccci.useRoots = false;
				CacheClient cacheClient(ccci);

				CHECK_TRUE(client.Connect(tcpBackend, TC("127.0.0.1"), port));
				auto disconnectClient = MakeGuard([&]() { client.Disconnect(); });

				{
					CacheResult result;
					CHECK_TRUE(cacheClient.FetchFromCache(result, RootPaths(), 0, psi));
					CHECK_TRUE(result.logLines.size() == 1);
					CHECK_TRUE(result.logLines[0].text == TC("Hello"));
				}
			}

			CHECK_TRUE(cacheServer.Save());
			CHECK_TRUE(storageServer.SaveCasTable(true));
		}

		{
			bool ctorSuccess = true;
			NetworkServer server(ctorSuccess, { logWriter });
			StorageServerCreateInfo storageServerInfo(server, rootDir.data, logWriter);
			storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
			StorageServer storageServer(storageServerInfo);
			storageServer.LoadCasTable();

			StorageImpl::FileEntry* inputFileEntry;
			StorageImpl::FileEntry* outputFileEntry;
			CHECK_TRUE(storageServer.GetFileEntry(inputFileEntry, inputFile.data));
			CHECK_TRUE(storageServer.GetFileEntry(outputFileEntry, outputFile.data));

			#if UBA_TRACK_IS_EXECUTABLE
			CHECK_TRUE(!inputFileEntry->isExecutable);
			CHECK_TRUE(outputFileEntry->isExecutable);
			#endif

			CacheServerCreateInfo csci(storageServer, rootDir.data, logWriter);
			CacheServer cacheServer(csci);
			CHECK_TRUE(cacheServer.Load(false));
		}
		return true;
	}

	UBA_TEST(Cache, CorruptEntryCleanupCallback)
	{
		CacheEntries entries;
		entries.sharedInputCasKeyOffsets.push_back(1);
		entries.sharedInputCasKeyOffsets.push_back(2);

		CacheEntry entry;
		entry.id = 42;
		StackBinaryWriter<16> ranges;
		ranges.Write7BitEncoded(0);
		ranges.Write7BitEncoded(2);
		ranges.Write7BitEncoded(1); // Overlaps the previous range and must be rejected
		ranges.Write7BitEncoded(2);
		entry.sharedInputCasKeyOffsetRanges.resize(ranges.GetPosition());
		memcpy(entry.sharedInputCasKeyOffsetRanges.data(), ranges.GetData(), ranges.GetPosition());
		entry.outputCasKeyOffsets.push_back(3);
		entry.inputCasRefs.push_back(4);
		entries.entries.push_back(std::move(entry));

		HashMap2<u32, u32> oldToNewCasKeyOffset;
		MemoryBlock memory(TC("CorruptEntryCleanupCallback"), 64*1024);
		oldToNewCasKeyOffset.Init(memory, 1);
		Vector<u32> temp;
		Vector<u8> temp2;
		Vector<u8> temp3;
		u32 callbackCount = 0;
		bool callbackDataValid = true;
		entries.UpdateEntries(logger, oldToNewCasKeyOffset, temp, temp2, temp3, [&](const CacheEntry& corruptEntry)
			{
				++callbackCount;
				callbackDataValid &= corruptEntry.id == 42;
				callbackDataValid &= !corruptEntry.outputCasKeyOffsets.empty();
				callbackDataValid &= !corruptEntry.inputCasRefs.empty();
			});

		CHECK_TRUE(callbackCount == 1);
		CHECK_TRUE(callbackDataValid);
		CHECK_TRUE(entries.entries.empty());
		return true;
	}

	UBA_TEST(Cache, StorageMissAndAbandonedStoreCleanup)
	{
		LogWriter& logWriter = logger.m_writer;
		StringBuffer<MaxPath> rootDir;
		rootDir.Append(testRootDir).Append(TCV("UbaStorageMissCleanup"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		bool ctorSuccess = true;
		NetworkBackendTcp tcpBackend(logWriter);
		NetworkServer server(ctorSuccess, { logWriter });
		StorageServerCreateInfo storageInfo(server, rootDir.data, logWriter);
		StorageServer storage(storageInfo);
		u16 port = 1366;
		CHECK_TRUE(server.StartListen(tcpBackend, port));
		auto disconnectServer = MakeGuard([&]() { server.DisconnectClients(); });

		NetworkClient client(ctorSuccess, { logWriter });
		CHECK_TRUE(client.Connect(tcpBackend, TC("127.0.0.1"), port));
		auto disconnectClient = MakeGuard([&]() { client.Disconnect(); });

		const u8 missingData[] = { 1, 2, 3, 4 };
		CasKey missingKey = storage.CalculateCasKey(missingData, sizeof(missingData), true);
		u64 countBefore;
		{
			SCOPED_READ_LOCK(storage.m_casLookupLock, lock);
			countBefore = storage.m_casLookup.size();
		}

		StackBinaryWriter<64> writer;
		NetworkMessage msg(client, StorageServiceId, StorageMessageType_ExistsOnServer, writer);
		writer.WriteCasKey(missingKey);
		StackBinaryReader<16> reader;
		CHECK_TRUE(msg.Send(reader));
		CHECK_TRUE(!reader.ReadBool());
		{
			SCOPED_READ_LOCK(storage.m_casLookupLock, lock);
			CHECK_TRUE(storage.m_casLookup.size() == countBefore);
		}

		const u8 abandonedData[] = { 5, 6, 7, 8 };
		CasKey abandonedKey = storage.CalculateCasKey(abandonedData, sizeof(abandonedData), true);
		StackBinaryWriter<128> storeWriter;
		NetworkMessage storeMessage(client, StorageServiceId, StorageMessageType_StoreBegin, storeWriter);
		storeWriter.WriteCasKey(abandonedKey);
		storeWriter.WriteU64(1024);
		storeWriter.WriteU64(1024);
		storeWriter.WriteString(TCV("abandoned-test-store"));
		StackBinaryReader<16> storeReader;
		CHECK_TRUE(storeMessage.Send(storeReader));
		u16 storeId = storeReader.ReadU16();
		CHECK_TRUE(storeId != 0 && storeId != u16(~0));
		client.Disconnect();
		disconnectClient.Cancel();
		disconnectServer.Execute();
		CHECK_TRUE(storage.GetActiveStoreRefCount() == 0);

		UnorderedSet<CasKey> candidates;
		StorageImpl::CasGcStats gcStats;
		storage.DropUnreferencedCasFiles(candidates, gcStats);
		CHECK_TRUE(gcStats.snapshotTime != 0);
		CHECK_TRUE(gcStats.emptyNodesRemoved != 0);
		{
			SCOPED_READ_LOCK(storage.m_casLookupLock, lock);
			CHECK_TRUE(storage.m_casLookup.find(abandonedKey) == storage.m_casLookup.end());
		}

		return true;
	}

	UBA_TEST(Cache, RefCount)
	{
		LogWriter& logWriter = logger.m_writer;
		NetworkBackendTcp tcpBackend(logWriter);

		StringBuffer<MaxPath> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));

		StringBuffer<MaxPath> inputFile;
		StringBuffer<MaxPath> outputFile;

		auto countReferencedCas = [](StorageServer& storage)
			{
				u32 count = 0;
				SCOPED_READ_LOCK(storage.m_casLookupLock, lock);
				for (auto& kv : storage.m_casLookup)
					if (kv.second.cacheRefCount > 0)
						++count;
				return count;
			};

		{
			bool ctorSuccess = true;
			NetworkServer server(ctorSuccess, { logWriter });

			CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

			StorageServerCreateInfo storageServerInfo(server, rootDir.data, logWriter);
			storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
			auto& storageServer = *new StorageServer(storageServerInfo);
			auto ssg = MakeGuard([&]() { delete &storageServer; });

			CacheServerCreateInfo csci(storageServer, rootDir.data, logWriter);
			csci.expirationTimeSeconds = 0; // no expiry in this phase
			CacheServer cacheServer(csci);
			CHECK_TRUE(cacheServer.Load(false));

			SessionServerCreateInfo sessionInfo(storageServer, server, logWriter);
			sessionInfo.rootDir = rootDir.data;
			auto& session = *new SessionServer(sessionInfo);
			auto sg = MakeGuard([&]() { delete &session; });

			u16 port = 1357;
			CHECK_TRUE(server.StartListen(tcpBackend, port));
			auto disconnectServer = MakeGuard([&]() { server.DisconnectClients(); });

			StringBuffer<MaxPath> workingDir;
			workingDir.Append(testRootDir).Append(TCV("WorkingDir"));
			CHECK_TRUE(DeleteAllFiles(logger, workingDir.data));
			CHECK_TRUE(storageServer.CreateDirectory(workingDir.data));
			CHECK_TRUE(DeleteAllFiles(logger, workingDir.data, false));

			StringBuffer<> testApp;
			GetTestAppPath(logger, testApp);

			CHECK_TRUE(CreateTestFile(inputFile, logger, workingDir, TCV("Input.txt"), TCV("Foo")));
			CHECK_TRUE(CreateTestFile(outputFile, logger, workingDir, TCV("Output.bin"), TCV("RefCountedOutputContent")));

			StackBinaryWriter<256> inputs;
			inputs.WriteString(inputFile);
			StackBinaryWriter<256> outputs;
			outputs.WriteString(outputFile);
			StackBinaryWriter<16> logLines;

			ProcessStartInfo psi;
			psi.application = testApp.data;

			{
				NetworkClient client(ctorSuccess, { logWriter });
				CacheClientCreateInfo ccci(logWriter, storageServer, client, session);
				ccci.useRoots = false;
				ccci.useMappingForCreatedCas = false;
				CacheClient cacheClient(ccci);
				CHECK_TRUE(client.Connect(tcpBackend, TC("127.0.0.1"), port));
				auto disconnectClient = MakeGuard([&]() { client.Disconnect(); });
				CHECK_TRUE(cacheClient.WriteToCache(RootPaths(), 0, psi, inputs.GetData(), inputs.GetPosition(), outputs.GetData(), outputs.GetPosition(), logLines.GetData(), logLines.GetPosition()));
			}

			// Published cache entry must hold refs on its output cas
			CHECK_TRUE(countReferencedCas(storageServer) >= 1);

			// Refcounts survive maintenance while entries are alive
			CHECK_TRUE(cacheServer.RunMaintenance(true, true, []() { return false; }));
			CHECK_TRUE(countReferencedCas(storageServer) >= 1);

			CHECK_TRUE(cacheServer.Save());
			CHECK_TRUE(storageServer.SaveCasTable(true));
		}

		{
			// Refcounts are rebuilt when loading buckets from disk
			bool ctorSuccess = true;
			NetworkServer server(ctorSuccess, { logWriter });
			StorageServerCreateInfo storageServerInfo(server, rootDir.data, logWriter);
			storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
			StorageServer storageServer(storageServerInfo);
			storageServer.LoadCasTable();

			CacheServerCreateInfo csci(storageServer, rootDir.data, logWriter);
			csci.expirationTimeSeconds = 1;
			CacheServer cacheServer(csci);
			CHECK_TRUE(cacheServer.Load(false));
			CHECK_TRUE(countReferencedCas(storageServer) >= 1);

			// Expire everything; entry deletion must release the refs and delete the cas
			Sleep(2500);
			CHECK_TRUE(cacheServer.RunMaintenance(true, true, []() { return false; }));
			SCOPED_READ_LOCK(storageServer.m_casLookupLock, lock);
			for (auto& kv : storageServer.m_casLookup)
				CHECK_TRUE(kv.second.cacheRefCount == 0);
		}
		return true;
	}

	// Shared scaffolding for the cache server edge case tests below
	struct CacheTestServer
	{
		CacheTestServer(LoggerWithWriter& log, const StringBufferBase& testRootDir, u16 listenPort, u64 expirationSeconds = 0, u64 casCapacity = 1024ull*1024*1024, u32 maxMetadataCount = 1000)
		:	logger(log)
		,	logWriter(log.m_writer)
		,	tcpBackend(logWriter)
		,	server(ctorSuccess, { logWriter })
		,	port(listenPort)
		{
			rootDir.Append(testRootDir).Append(TCV("Uba"));
			valid = DeleteAllFiles(logger, rootDir.data);

			StorageServerCreateInfo storageInfo(server, rootDir.data, logWriter);
			storageInfo.casCapacityBytes = casCapacity;
			storageInfo.manuallyHandleOverflow = true; // capacity handled by cache server maintenance; keeps eviction deterministic for tests
			storage = new StorageServer(storageInfo);

			CacheServerCreateInfo cacheInfo(*storage, rootDir.data, logWriter);
			cacheInfo.expirationTimeSeconds = expirationSeconds;
			cacheInfo.lowDiskEvictionLimit = 0; // keep eviction capacity-driven so tests are deterministic on low-disk machines
			cacheInfo.maxMetadataCount = maxMetadataCount;
			cacheServer = new CacheServer(cacheInfo);
			valid &= cacheServer->Load(false);

			SessionServerCreateInfo sessionInfo(*storage, server, logWriter);
			sessionInfo.rootDir = rootDir.data;
			session = new SessionServer(sessionInfo);

			valid &= server.StartListen(tcpBackend, port);

			workingDir.Append(testRootDir).Append(TCV("WorkingDir"));
			valid &= DeleteAllFiles(logger, workingDir.data);
			valid &= storage->CreateDirectory(workingDir.data);
			valid &= DeleteAllFiles(logger, workingDir.data, false);
		}

		~CacheTestServer()
		{
			server.DisconnectClients();
			delete session;
			delete cacheServer;
			delete storage;
		}

		u32 CountReferencedCas()
		{
			u32 count = 0;
			SCOPED_READ_LOCK(storage->m_casLookupLock, lock);
			for (auto& kv : storage->m_casLookup)
				if (kv.second.cacheRefCount > 0)
					++count;
			return count;
		}

		u64 SumCasRefCounts()
		{
			u64 sum = 0;
			SCOPED_READ_LOCK(storage->m_casLookupLock, lock);
			for (auto& kv : storage->m_casLookup)
				sum += kv.second.cacheRefCount;
			return sum;
		}

		bool WaitForTransferRefsReleased(u32 timeoutMs = 10000)
		{
			// Client disconnects are processed asynchronously server-side; connections hold transfer refs (CasEntry::refCount)
			// until then, and eviction skips cas with live transfers. Wait before running maintenance that expects eviction
			for (u32 waited = 0; waited < timeoutMs; waited += 10)
			{
				u64 transferRefs = 0;
				{
					SCOPED_READ_LOCK(storage->m_casLookupLock, lock);
					for (auto& kv : storage->m_casLookup)
						transferRefs += kv.second.refCount;
				}
				if (!transferRefs)
					return true;
				Sleep(10);
			}
			return false;
		}

		bool WaitForBucketMaintenance(u32 minRuns, u32 timeoutMs = 10000)
		{
			for (u32 waited = 0; waited < timeoutMs; waited += 100)
			{
				Vector<char> json;
				cacheServer->WriteMaintenanceJson(json, 100);
				json.push_back(0);
				u32 runs = 0;
				for (const char* p = json.data(); (p = strstr(p, "\"durationMs\"")) != nullptr; ++p)
					++runs;
				if (runs >= minRuns)
					return true;
				Sleep(100);
			}
			return false;
		}

		LoggerWithWriter& logger;
		LogWriter& logWriter;
		NetworkBackendTcp tcpBackend;
		bool ctorSuccess = true;
		NetworkServer server;
		StorageServer* storage = nullptr;
		CacheServer* cacheServer = nullptr;
		SessionServer* session = nullptr;
		StringBuffer<MaxPath> rootDir;
		StringBuffer<MaxPath> workingDir;
		u16 port;
		bool valid = false;
	};

	struct CacheTestClient
	{
		CacheTestClient(CacheTestServer& s)
		:	server(s)
		,	client(s.ctorSuccess, { s.logWriter })
		{
			CacheClientCreateInfo ccci(s.logWriter, *s.storage, client, *s.session);
			ccci.useRoots = false;
			ccci.useMappingForCreatedCas = false;
			cacheClient = new CacheClient(ccci);
			connected = client.Connect(s.tcpBackend, TC("127.0.0.1"), s.port);
		}

		~CacheTestClient()
		{
			delete cacheClient;
			client.Disconnect();
		}

		bool Store(const tchar* args, const StringBufferBase& inputFile, const StringBufferBase& outputFile)
		{
			ProcessStartInfo psi;
			psi.application = TC("CacheTestApp");
			psi.arguments = args;
			StackBinaryWriter<512> inputs;
			inputs.WriteString(inputFile);
			StackBinaryWriter<512> outputs;
			outputs.WriteString(outputFile);
			return cacheClient->WriteToCache(RootPaths(), 0, psi, inputs.GetData(), inputs.GetPosition(), outputs.GetData(), outputs.GetPosition(), nullptr, 0);
		}

		bool Fetch(const tchar* args)
		{
			ProcessStartInfo psi;
			psi.application = TC("CacheTestApp");
			psi.arguments = args;
			CacheResult result;
			return cacheClient->FetchFromCache(result, RootPaths(), 0, psi) && result.hit;
		}

		CacheTestServer& server;
		NetworkClient client;
		CacheClient* cacheClient = nullptr;
		bool connected = false;
	};

	UBA_TEST(Cache, RefCountSharedOutput)
	{
		// Two entries sharing the same output cas; deleting one entry (store overwrite path) must not delete the shared cas
		CacheTestServer ts(logger, testRootDir, 1358);
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> inputFile, output1, output2;
		CHECK_TRUE(CreateTestFile(inputFile, logger, ts.workingDir, TCV("Input.txt"), TCV("SharedInput")));
		CHECK_TRUE(CreateTestFile(output1, logger, ts.workingDir, TCV("Out1.bin"), TCV("SharedOutputContent")));
		CHECK_TRUE(CreateTestFile(output2, logger, ts.workingDir, TCV("Out2.bin"), TCV("SharedOutputContent"))); // same content, same cas key

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Store(TC("cmd1"), inputFile, output1));
			CHECK_TRUE(tc.Store(TC("cmd2"), inputFile, output2));

			// Overwrite cmd1's entry with a different output; the shared cas loses one ref but must survive on cmd2's ref
			CHECK_TRUE(DeleteFileW(output1.data));
			CHECK_TRUE(CreateTestFile(output1, logger, ts.workingDir, TCV("Out1.bin"), TCV("DifferentContent")));
			InvalidateCachedInfo(*ts.storage, output1);
			CHECK_TRUE(tc.Store(TC("cmd1"), inputFile, output1));

			// cmd2 must still be able to fetch its output from cas
			CHECK_TRUE(DeleteFileW(output2.data));
			CHECK_TRUE(tc.Fetch(TC("cmd2")));
			CHECK_TRUE(FileExists(logger, output2.data));
			CHECK_TRUE(tc.Fetch(TC("cmd1")));
		}
		return true;
	}

	UBA_TEST(Cache, DisconnectReasonInHistory)
	{
		// Server-initiated disconnects must surface their reason in the clients json ("Message" column on the web page)
		CacheTestServer ts(logger, testRootDir, 1363);
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> inputFile, outputFile;
		CHECK_TRUE(CreateTestFile(inputFile, logger, ts.workingDir, TCV("Input.txt"), TCV("ReasonInput")));
		CHECK_TRUE(CreateTestFile(outputFile, logger, ts.workingDir, TCV("Out.bin"), TCV("ReasonOutput")));

		CacheTestClient tc(ts);
		CHECK_TRUE(tc.connected);
		CHECK_TRUE(tc.Store(TC("cmd1"), inputFile, outputFile));

		u32 clientId = 0;
		{
			Vector<char> json;
			ts.cacheServer->WriteClientsJson(json, 10);
			json.push_back(0);
			const char* idPos = strstr(json.data(), "\"id\":");
			CHECK_TRUE(idPos != nullptr);
			clientId = u32(strtoul(idPos + 5, nullptr, 10));
		}

		ts.cacheServer->DisconnectClient(clientId); // same path as the web page disconnect button

		bool foundReason = false;
		for (u32 waited = 0; waited < 10000 && !foundReason; waited += 100)
		{
			Vector<char> json;
			ts.cacheServer->WriteClientsJson(json, 10);
			json.push_back(0);
			foundReason = strstr(json.data(), "\"message\":\"Disconnected from web page\"") != nullptr;
			if (!foundReason)
				Sleep(100);
		}
		CHECK_TRUE(foundReason);
		return true;
	}

	UBA_TEST(Cache, RefCountCopyStep)
	{
		// Copy-step aliasing: a key can be an input of one entry and an output of another. The input only holds a ref
		// if the cas existed in casdb when the entry was stored; releases must stay symmetric (no ref underflow)
		CacheTestServer ts(logger, testRootDir, 1359);
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> aliasedInput, copyInput, copyOutput, otherOutput;
		StringView aliasedContent(TCV("AliasedCopyContent"));
		CHECK_TRUE(CreateTestFile(copyInput, logger, ts.workingDir, TCV("CopySrc.txt"), TCV("CopySource")));
		CHECK_TRUE(CreateTestFile(copyOutput, logger, ts.workingDir, TCV("CopyDst.bin"), aliasedContent));
		CHECK_TRUE(CreateTestFile(aliasedInput, logger, ts.workingDir, TCV("AliasedInput.bin"), aliasedContent)); // same content as copyOutput
		CHECK_TRUE(CreateTestFile(otherOutput, logger, ts.workingDir, TCV("Other.bin"), TCV("OtherOutput")));

		// Connections hold transient refs on the cas they touched until disconnect, so each store runs in its own
		// client scope and refcounts are sampled with no client connected (entry refs only)
		auto store = [&](const tchar* args, const StringBufferBase& inputFile, const StringBufferBase& outputFile)
			{
				CacheTestClient tc(ts);
				return tc.connected && tc.Store(args, inputFile, outputFile);
			};
		auto settledRefSum = [&]()
			{
				u64 refs = ts.SumCasRefCounts();
				for (u32 i = 0; i != 50 && refs != ts.SumCasRefCounts(); ++i) // disconnect release can lag slightly
				{
					Sleep(100);
					refs = ts.SumCasRefCounts();
				}
				return refs;
			};

		// cmdEarly stored while the aliased key is not in casdb; its input takes no ref
		CHECK_TRUE(store(TC("cmdEarly"), aliasedInput, otherOutput));
		u64 refsAfterEarly = settledRefSum();

		// cmdCopy publishes the aliased content as an output cas
		CHECK_TRUE(store(TC("cmdCopy"), copyInput, copyOutput));
		u64 refsAfterCopy = settledRefSum();
		CHECK_TRUE(refsAfterCopy == refsAfterEarly + 1);

		// cmdLate's aliased input must hold a ref now (the key is an output of cmdCopy)
		CHECK_TRUE(store(TC("cmdLate"), aliasedInput, otherOutput));
		u64 refsAfterLate = settledRefSum();
		CHECK_TRUE(refsAfterLate == refsAfterCopy + 2); // +1 otherOutput ref, +1 aliased input ref

		// Overwrite cmdCopy's entry; the aliased cas loses its output ref but must survive on cmdLate's input ref.
		// This is the copy-step hazard: releasing an output ref while input refs are outstanding must not underflow,
		// and the erased entry must release exactly what the replacement re-adds (ref-neutral overwrite)
		u32 referencedBefore = ts.CountReferencedCas();
		CHECK_TRUE(DeleteFileW(copyOutput.data));
		CHECK_TRUE(CreateTestFile(copyOutput, logger, ts.workingDir, TCV("CopyDst.bin"), TCV("ChangedCopyContent")));
		InvalidateCachedInfo(*ts.storage, copyOutput);
		CHECK_TRUE(store(TC("cmdCopy"), copyInput, copyOutput));
		u64 refsAfterOverwrite = settledRefSum();
		if (refsAfterOverwrite != refsAfterLate)
		{
			logger.Warning(TC("DEBUG refs: early %llu copy %llu late %llu afterOverwrite %llu referencedBefore %u referencedAfter %u"), refsAfterEarly, refsAfterCopy, refsAfterLate, refsAfterOverwrite, referencedBefore, ts.CountReferencedCas());
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, dbg);
			for (auto& kv : ts.storage->m_casLookup)
				logger.Warning(TC("DEBUG cas %s refs %u size %llu exists %u verified %u dropped %u"), CasKeyString(kv.first).str, kv.second.cacheRefCount.load(), kv.second.size, u32(kv.second.exists), u32(kv.second.verified), u32(kv.second.dropped));
		}
		CHECK_TRUE(refsAfterOverwrite == refsAfterLate); // -1 aliased output ref, +1 ref for the new output cas
		CHECK_TRUE(ts.CountReferencedCas() == referencedBefore + 1); // new output cas ref'd; aliased cas still referenced

		// All three entries must still be fetchable
		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Fetch(TC("cmdEarly")));
			CHECK_TRUE(tc.Fetch(TC("cmdCopy")));
			CHECK_TRUE(tc.Fetch(TC("cmdLate")));
		}
		return true;
	}

	UBA_TEST(Cache, CapacityEvictionBroadcast)
	{
		// Cas over capacity gets evicted even while referenced: keys are broadcast, buckets drop their entries and release the refs
		CacheTestServer ts(logger, testRootDir, 1360, 0, 1); // 1 byte capacity; any stored output overflows
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> inputFile, outputFile;
		Vector<tchar> big; // random content so compression can't shrink it under the capacity limit
		big.resize(sizeof(Guid)*4000);
		for (u32 i = 0, e = u32(big.size()*sizeof(tchar)/sizeof(Guid)); i != e; ++i)
			CreateGuid(((Guid*)big.data())[i]);
		CHECK_TRUE(CreateTestFile(inputFile, logger, ts.workingDir, TCV("Input.txt"), TCV("Foo")));
		CHECK_TRUE(CreateTestFile(outputFile, logger, ts.workingDir, TCV("Big.bin"), StringView(big.data(), u32(big.size()))));

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Store(TC("cmdBig"), inputFile, outputFile));
			CHECK_TRUE(ts.CountReferencedCas() >= 1);
		}

		// Forced maintenance runs eviction, broadcasts the evicted keys and lets the bucket drop its entries.
		// Eviction skips cas with live transfer refs, so the disconnect must be fully processed first
		CHECK_TRUE(ts.WaitForTransferRefsReleased());
		CHECK_TRUE(ts.cacheServer->RunMaintenance(true, true, []() { return false; }));

		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			for (auto& kv : ts.storage->m_casLookup)
				CHECK_TRUE(kv.second.cacheRefCount == 0);
		}

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(!tc.Fetch(TC("cmdBig"))); // entry referencing evicted cas must be gone
		}
		return true;
	}

	UBA_TEST(Cache, ForceDeleteInputStrip)
	{
		// Force-deleting a cas that an entry references as INPUT must strip the recorded ref, not delete the entry.
		// Inputs are only hashes used for matching; only a missing OUTPUT invalidates an entry
		CacheTestServer ts(logger, testRootDir, 1362);
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> producerInput, producerOutput, consumerInput, consumerOutput;
		StringView aliasedContent(TCV("AliasedInputStripContent"));
		CHECK_TRUE(CreateTestFile(producerInput, logger, ts.workingDir, TCV("ProducerIn.txt"), TCV("ProducerInput")));
		CHECK_TRUE(CreateTestFile(producerOutput, logger, ts.workingDir, TCV("ProducerOut.bin"), aliasedContent));
		CHECK_TRUE(CreateTestFile(consumerInput, logger, ts.workingDir, TCV("ConsumerIn.bin"), aliasedContent)); // same cas key as producer's output
		CHECK_TRUE(CreateTestFile(consumerOutput, logger, ts.workingDir, TCV("ConsumerOut.bin"), TCV("ConsumerOutputContent")));

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Store(TC("cmdProducer"), producerInput, producerOutput));
			CHECK_TRUE(tc.Store(TC("cmdConsumer"), consumerInput, consumerOutput)); // takes an input ref on the aliased key
		}

		// The disconnect above is processed asynchronously server-side and the connection holds a transient
		// transfer ref until then. DropCasFileEvictReferenced refuses while CasEntry::refCount is nonzero
		CHECK_TRUE(ts.WaitForTransferRefsReleased());

		// The aliased key is the only cas with two refs (producer output + consumer input); force-delete it
		CasKey aliasedKey = CasKeyZero;
		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			for (auto& kv : ts.storage->m_casLookup)
				if (kv.second.cacheRefCount == 2)
					aliasedKey = kv.first;
		}
		CHECK_TRUE(aliasedKey != CasKeyZero);
		CHECK_TRUE(ts.storage->DropCasFileEvictReferenced(aliasedKey, TC("Test"))); // delete the file like real eviction does; broadcast consumption skips keys whose cas still exists
		{
			SCOPED_FUTEX(ts.storage->m_accessLock, lock);
			ts.storage->m_trackedDeletes->insert(aliasedKey);
		}

		// Forced maintenance broadcasts the key; producer entry dies (output gone), consumer entry survives with the ref stripped
		CHECK_TRUE(ts.cacheServer->RunMaintenance(true, true, []() { return false; }));

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(!tc.Fetch(TC("cmdProducer")));
			CHECK_TRUE(DeleteFileW(consumerOutput.data));
			CHECK_TRUE(tc.Fetch(TC("cmdConsumer")));
			CHECK_TRUE(FileExists(logger, consumerOutput.data));
		}

		// All refs on the aliased key are gone and nothing underflowed
		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			for (auto& kv : ts.storage->m_casLookup)
				CHECK_TRUE(kv.first != aliasedKey || kv.second.cacheRefCount == 0);
		}
		return true;
	}

	UBA_TEST(Cache, RestoreEvictedCasKeepsRefs)
	{
		// A force-evicted cas can be uploaded again before its bucket consumes the deletion broadcast. The entry
		// then remains valid, so its logical ref must survive the delete/restore cycle and be released normally later.
		CacheTestServer ts(logger, testRootDir, 1365);
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> inputFile, outputFile;
		CHECK_TRUE(CreateTestFile(inputFile, logger, ts.workingDir, TCV("Input.txt"), TCV("RestoreEvictedInput")));
		CHECK_TRUE(CreateTestFile(outputFile, logger, ts.workingDir, TCV("Output.bin"), TCV("RestoreEvictedOutput")));

		CasKey outputKey;
		StringBuffer<> fixedOutputFile;
		CHECK_TRUE(ts.storage->CalculateCasKey(outputKey, GetKeyAndFixedName(fixedOutputFile, outputFile.data), outputFile.data));
		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Store(TC("cmdRestore"), inputFile, outputFile));
		}
		CHECK_TRUE(ts.WaitForTransferRefsReleased());

		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			auto findIt = ts.storage->m_casLookup.find(outputKey);
			CHECK_TRUE(findIt != ts.storage->m_casLookup.end());
			CHECK_TRUE(findIt->second.cacheRefCount == 1);
		}
		CHECK_TRUE(ts.storage->DropCasFileEvictReferenced(outputKey, TC("TestRestore")));

		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			auto findIt = ts.storage->m_casLookup.find(outputKey);
			CHECK_TRUE(findIt != ts.storage->m_casLookup.end());
			CHECK_TRUE(!findIt->second.exists);
			CHECK_TRUE(findIt->second.cacheRefCount == 1);
		}

		CasKey restoredKey;
		CHECK_TRUE(ts.storage->StoreCasFile(restoredKey, outputFile.data, CasKeyZero, false));
		CHECK_TRUE(restoredKey == outputKey);
		{
			SCOPED_FUTEX(ts.storage->m_accessLock, lock);
			ts.storage->m_trackedDeletes->insert(outputKey);
		}

		// Broadcast consumption sees that the cas was restored and keeps the cache entry and its ref.
		CHECK_TRUE(ts.cacheServer->RunMaintenance(true, true, []() { return false; }));
		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			auto findIt = ts.storage->m_casLookup.find(outputKey);
			CHECK_TRUE(findIt != ts.storage->m_casLookup.end());
			CHECK_TRUE(findIt->second.exists);
			CHECK_TRUE(findIt->second.cacheRefCount == 1);
		}

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(DeleteFileW(outputFile.data));
			CHECK_TRUE(tc.Fetch(TC("cmdRestore")));
		}

		// Replacing the cache entry releases the restored cas ref exactly once.
		CHECK_TRUE(DeleteFileW(outputFile.data));
		CHECK_TRUE(CreateTestFile(outputFile, logger, ts.workingDir, TCV("Output.bin"), TCV("ChangedOutput")));
		InvalidateCachedInfo(*ts.storage, outputFile);
		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Store(TC("cmdRestore"), inputFile, outputFile));
		}
		{
			SCOPED_READ_LOCK(ts.storage->m_casLookupLock, lock);
			auto findIt = ts.storage->m_casLookup.find(outputKey);
			CHECK_TRUE(findIt == ts.storage->m_casLookup.end() || findIt->second.cacheRefCount == 0);
		}
		return true;
	}

	UBA_TEST(Cache, BucketMaintenanceOnDisconnect)
	{
		// A bucket runs maintenance on its own when its last client disconnects; entries survive and stay fetchable
		CacheTestServer ts(logger, testRootDir, 1361);
		CHECK_TRUE(ts.valid);

		StringBuffer<MaxPath> inputFile, outputFile;
		CHECK_TRUE(CreateTestFile(inputFile, logger, ts.workingDir, TCV("Input.txt"), TCV("Foo")));
		CHECK_TRUE(CreateTestFile(outputFile, logger, ts.workingDir, TCV("Out.bin"), TCV("DisconnectTestOutput")));

		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(tc.Store(TC("cmd1"), inputFile, outputFile));
		}

		// Disconnect dropped activeUseCount to zero; bucket has never been maintained so a run must be queued
		CHECK_TRUE(ts.WaitForBucketMaintenance(1));

		// Entries and refs must be intact after the background maintenance
		CHECK_TRUE(ts.CountReferencedCas() >= 1);
		{
			CacheTestClient tc(ts);
			CHECK_TRUE(tc.connected);
			CHECK_TRUE(DeleteFileW(outputFile.data));
			CHECK_TRUE(tc.Fetch(TC("cmd1")));
			CHECK_TRUE(FileExists(logger, outputFile.data));
		}
		return true;
	}

	UBA_TEST(Cache, BucketMetadata)
	{
		// Distinct strings on the same bucket must accumulate, dupes must be ignored, and Fetch must read back everything Add stored
		CacheTestServer ts(logger, testRootDir, 1364);
		CHECK_TRUE(ts.valid);

		CacheTestClient tc(ts);
		CHECK_TRUE(tc.connected);

		CHECK_TRUE(tc.cacheClient->AddBucketMetadata(0, TC("foo")));
		CHECK_TRUE(tc.cacheClient->AddBucketMetadata(0, TC("bar")));
		CHECK_TRUE(tc.cacheClient->AddBucketMetadata(0, TC("foo"))); // dupe of an existing string; must not add a second copy

		Vector<TString> metadata;
		CHECK_TRUE(tc.cacheClient->FetchBucketMetadata(0, metadata));
		CHECK_TRUEF(metadata.size() == 2, TC("Expected 2 metadata strings, got %llu"), (unsigned long long)metadata.size());
		CHECK_TRUE(metadata[0] == TC("foo"));
		CHECK_TRUE(metadata[1] == TC("bar"));
		return true;
	}

	UBA_TEST(Cache, MetadataEviction)
	{
		CacheTestServer ts(logger, testRootDir, 1366, 0, 1024ull*1024*1024, 2);
		CHECK_TRUE(ts.valid);

		CacheTestClient tc(ts);
		CHECK_TRUE(tc.connected);

		CHECK_TRUE(tc.cacheClient->AddMetadata(TC("first"), TC("one")));
		CHECK_TRUE(tc.cacheClient->AddMetadata(TC("second"), TC("two")));

		tchar value[32];
		CHECK_TRUE(tc.cacheClient->GetMetadata(TC("first"), value, sizeof_array(value))); // Refresh first, making second the LRU entry
		CHECK_TRUE(TStrcmp(value, TC("one")) == 0);
		CHECK_TRUE(tc.cacheClient->AddMetadata(TC("third"), TC("three")));
		CHECK_TRUE(!tc.cacheClient->GetMetadata(TC("second"), value, sizeof_array(value)));
		CHECK_TRUE(tc.cacheClient->GetMetadata(TC("first"), value, sizeof_array(value)));
		CHECK_TRUE(tc.cacheClient->GetMetadata(TC("third"), value, sizeof_array(value)));

		CHECK_TRUE(tc.cacheClient->AddMetadata(TC("first"), TC("updated"))); // Updating an entry also refreshes it
		CHECK_TRUE(tc.cacheClient->AddMetadata(TC("fourth"), TC("four")));
		CHECK_TRUE(!tc.cacheClient->GetMetadata(TC("third"), value, sizeof_array(value)));
		CHECK_TRUE(tc.cacheClient->GetMetadata(TC("first"), value, sizeof_array(value)));
		CHECK_TRUE(TStrcmp(value, TC("updated")) == 0);
		CHECK_TRUE(tc.cacheClient->GetMetadata(TC("fourth"), value, sizeof_array(value)));
		return true;
	}

#if 0
	UBA_TEST(Cache, Load)
	{
		#if PLATFORM_WINDOWS
		const tchar* fileName = TC("e:\\temp\\uploads\\114629205754");
		#else
		const tchar* fileName = TC("/mnt/e/temp/uploads/114629205754");
		#endif

		FileAccessor bucketFile(logger, fileName);
		CHECK_TRUE(bucketFile.OpenMemoryRead());
		BinaryReader reader(bucketFile.GetData(), 0, bucketFile.GetSize());
		u32 bucketVersion = reader.ReadU32();
		CacheBucket::LoadStats stats;
		StorageServer* storage = nullptr;

		CacheBucket bucket(0, 0);
		CHECK_TRUE(bucket.Load(logger, reader, bucketVersion, stats, *storage));
		bucketFile.Close();

		LoggerWithWriter lg(g_consoleLogWriter);
		u32 entriesIndex = 0;
		for (auto& kv : bucket.m_cacheEntryLookup)
		{
			lg.Info(TC("Entries %u"), entriesIndex++);
			auto& entries = kv.second;

			if (entriesIndex == 358)
			{
				FileAccessor fa(logger, TC("e:\\temp\\CacheEntry.bin"));
				fa.CreateMemoryWrite(false, DefaultAttributes(), entries.GetTotalSize(CacheNetworkVersion, true));
				BinaryWriter w(fa.GetData(), 0, fa.GetSize());
				entries.Write(w, CacheNetworkVersion, true);
				fa.Close();
			}

			u32 entryIndex = 0;
			for (auto& entry : entries.entries)
				CHECK_TRUE(CheckCacheEntry(entries, entry, nullptr, false, false));
		}
		return true;
	}
#endif
}
