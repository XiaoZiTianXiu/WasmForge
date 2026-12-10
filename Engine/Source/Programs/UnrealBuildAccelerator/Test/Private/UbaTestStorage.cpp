// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaCompressedFileHeader.h"
#include "UbaConfig.h"
#include "UbaFileAccessor.h"
#include "UbaNetworkBackendTcp.h"
#include "UbaStorageClient.h"
#include "UbaStorageServer.h"
#include "UbaStorageUtils.h"
#include "UbaThread.h"

UBA_DEFINE_TEST_GROUP(Storage, 70)

namespace uba
{
	UBA_TEST(Storage, DeferredSourceDeleteRace)
	{
		WorkManagerImpl workManager(1);
		StringBuffer<> rootDir(testRootDir);
		rootDir.Append(TCV("UbaDeferredSourceDeleteRace"));
		StorageCreateInfo storageInfo(rootDir.data, logger.m_writer, workManager);
		storageInfo.storeCompressed = false;
		StorageImpl storage(storageInfo);
		CHECK_TRUE(storage.LoadCasTable());

		StringBuffer<> sourceFile;
		const StringView contents = TCV("Deferred source contents");
		CHECK_TRUE(CreateTestFile(sourceFile, logger, rootDir, TCV("source.bin"), contents));
		StringKey sourceKey = CaseInsensitiveFs ? ToStringKeyLower(sourceFile) : ToStringKey(sourceFile);

		Event deleteStarted(EventResetType_Auto);
		Event deleteFinished(EventResetType_Auto);
		Atomic<bool> stop = false;
		Thread deleteThread([&]() -> u32
			{
				for (;;)
				{
					deleteStarted.IsSet();
					if (stop)
						return 0;
					storage.DeleteExternalFileMapping(sourceKey, sourceFile.data);
					deleteFinished.Set();
				}
			}, TC("DeleteDeferredSource"));
		auto threadGuard = MakeGuard([&]() { stop = true; deleteStarted.Set(); deleteThread.Wait(); });

		for (u32 i = 0; i != 4096; ++i)
		{
			storage.SetDropCasExternalName(sourceKey, true);
			// Alternate deletion racing registration and deletion racing a fetch.
			if (i & 1)
				deleteStarted.Set();
			CasKey casKey;
			CHECK_TRUE(storage.StoreCasFile(casKey, sourceFile.data, CasKeyZero, true));
			if (!(i & 1))
			{
				// A fetch owns these locks while using the source outside the lookup lock.
				StorageImpl::CasEntryWriteLock entryLock(storage.GetOrCreateCasEntry(casKey));
				SCOPED_FUTEX(storage.m_deferredCasCreationLookupLock, lookupLock);
				auto& deferred = storage.m_deferredCasCreationLookup.find(casKey)->second;
				SCOPED_FUTEX(deferred.lock, sourceLock);
				lookupLock.Leave();
				deleteStarted.Set();
				for (u32 check = 0; check != 256; ++check)
				{
					SCOPED_FUTEX(storage.m_deferredCasCreationLookupLock, checkLock);
					CHECK_TRUE(storage.m_deferredCasCreationLookupByName.contains(sourceKey));
				}
			}

			StorageImpl::CasEntry* entry = nullptr;
			if (storage.HasCasFile(casKey, &entry, true, false))
			{
				auto entryGuard = MakeGuard([&]() { storage.ReleaseCasEntry(*entry, true); });
				CHECK_TRUE(entry->memorySize == contents.count * sizeof(tchar));
				auto& sharedMemory = storage.GetSharedMemory();
				u8* data = sharedMemory.MapView(entry->memoryHandle, sourceFile.data, SharedMemoryMapType_ReadOnly);
				CHECK_TRUE(data);
				auto viewGuard = MakeGuard([&]() { sharedMemory.UnmapView(entry->memoryHandle, data); });
				CHECK_TRUE(memcmp(data, contents.data, entry->memorySize) == 0);
			}
			deleteFinished.IsSet();
			storage.DeleteExternalFileMapping(sourceKey, sourceFile.data);
			CHECK_TRUE(storage.m_deferredCasCreationLookupByName.empty());
			CHECK_TRUE(storage.m_deferredCasCreationLookup.empty());
		}
		return true;
	}

	UBA_TEST(Storage, NtfsCompressionPolicy)
	{
		WorkManagerImpl workManager(1);
		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("UbaNtfsCompressionPolicy"));

		StorageCreateInfo storageInfo(rootDir.data, logger.m_writer, workManager);
		storageInfo.casCapacityBytes = 0;
		{
			StorageImpl storage(storageInfo);
			CHECK_TRUE(!storage.ShouldUseNtfsCompression(TC("output.obj"), 2 * 1024 * 1024));
		}

		Config config;
		config.AddTable(TC("Storage")).AddValue(TC("NtfsCompressionMinFileSize"), TC("1mb"));
		storageInfo.Apply(config);

		CHECK_TRUE(storageInfo.ntfsCompressionMinFileSize == 1024 * 1024);
		StorageImpl storage(storageInfo);
		CHECK_TRUE(!storage.ShouldUseNtfsCompression(TC("output.obj"), 1024 * 1024 - 1));
		CHECK_TRUE(storage.ShouldUseNtfsCompression(TC("output.obj"), 1024 * 1024) == IsWindows);
		return true;
	}

	UBA_TEST_IF(Storage, Basic, !IsLinux) // TODO: Revisit Linux... fails on farm but works locally
	{
		WorkManagerImpl workManager(1);
		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));
		StorageCreateInfo storageInfo(rootDir.data, logger.m_writer, workManager);
		storageInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		StorageImpl storage(storageInfo);

		StringBuffer<> detoursLib;
		GetDirectoryOfCurrentModule(logger, detoursLib);
		detoursLib.EnsureEndsWithSlash().Append(UBA_DETOURS_LIBRARY);

		storage.LoadCasTable();

		CasKey key;
		bool deferCreation = false;
		CHECK_TRUEF(storage.StoreCasFile(key, detoursLib.data, CasKeyZero, deferCreation), TC("Failed to store file %s"), detoursLib.data);
		CHECK_TRUEF(!(key == CasKeyZero), TC("Failed to find file %s"), detoursLib.data);

		StringBuffer<> detoursLibCopy(detoursLib);
		detoursLibCopy.Append(TCV(".tmp"));

		auto deleteFile = MakeGuard([&]() { return DeleteFileW(detoursLibCopy.data); });

		CHECK_TRUEF(storage.CopyOrLink(key, detoursLibCopy.data, DefaultAttributes()), TC("Failed to copy cas to file %s"), detoursLibCopy.data);

		FileHandle original;
		CHECK_TRUEF(OpenFileSequentialRead(logger, detoursLib.data, original), TC("Failed to open %s for read"), detoursLib.data);
		auto closeOriginal = MakeGuard([&]() { return CloseFile(detoursLib.data, original); });

		FileHandle copy;
		CHECK_TRUEF(OpenFileSequentialRead(logger, detoursLibCopy.data, copy), TC("Failed to open %s for read"), detoursLibCopy.data);
		auto closeCopy = MakeGuard([&]() { return CloseFile(detoursLibCopy.data, copy); });

		u64 originalSize;
		CHECK_TRUEF(GetFileSizeEx(originalSize, original), TC("Failed to get size of %s"), detoursLib.data);
		u64 copySize;
		CHECK_TRUEF(GetFileSizeEx(copySize, copy), TC("Failed to get size of %s"), detoursLibCopy.data);
		CHECK_TRUEF(!(originalSize != copySize), TC("Size mismatch between %s and %s (%llu vs %llu)"), detoursLib.data, detoursLibCopy.data, originalSize, copySize);

		u8 originalBuffer[PageSize];
		u8 copyBuffer[PageSize];
		u64 left = originalSize;
		while (left)
		{
			u64 toRead = Min(left, (u64)sizeof(originalBuffer));
			CHECK_TRUEF(ReadFile(logger, detoursLib.data, original, originalBuffer, toRead), TC("Failed to read %u from %s"), detoursLib.data);
			CHECK_TRUEF(ReadFile(logger, detoursLibCopy.data, copy, copyBuffer, toRead), TC("Failed to read %u from %s"), detoursLibCopy.data);
			CHECK_TRUEF(!(memcmp(originalBuffer, copyBuffer, toRead) != 0), TC("Data mismatch between %s and %s"), detoursLib.data, detoursLibCopy.data);

			left -= toRead;
		}

		CHECK_TRUEF(closeOriginal.Execute(), TC("Failed to close %s"), detoursLib.data);

		CHECK_TRUEF(closeCopy.Execute(), TC("Failed to close %s"), detoursLibCopy.data);

		CHECK_TRUEF(deleteFile.Execute(), TC("Failed to delete %s"), detoursLibCopy.data);

		return true;
	}

	UBA_TEST_IF(Storage, CompressedDiskPreferred, IsWindows)
	{
		WorkManagerImpl workManager(1);
		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("UbaCompressedDiskPreferred"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageCreateInfo storageInfo(rootDir.data, logger.m_writer, workManager);
		storageInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		storageInfo.storeCompressed = true;
		StorageImpl storage(storageInfo);
		CHECK_TRUE(storage.LoadCasTable());

		rootDir.EnsureEndsWithSlash();
		StringBuffer<> sourceFile(rootDir);
		sourceFile.Append(TCV("source.obj"));

		u8 sourceData[4096];
		memset(sourceData, 'A', sizeof(sourceData));
		CasKey sourceKey = CalculateCasKey(sourceData, sizeof(sourceData), true, nullptr, sourceFile.data);
		CompressedFileHeader header(sourceKey);
		Storage::WriteResult writeResult;
		CHECK_TRUE(storage.WriteCompressedFile(writeResult, TC("Memory"), InvalidFileHandle, sourceData, sizeof(sourceData), sourceFile.data, &header, sizeof(header)));

		StringKey sourceFileKey = CaseInsensitiveFs ? ToStringKeyLower(sourceFile) : ToStringKey(sourceFile);
		storage.SetCachedFileInfo(sourceFileKey, sourceKey, 0, writeResult.storedSize);

		u32 providerCallCount = 0;
		storage.RegisterExternalFileMappingsProvider([&](Storage::ExternalFileMapping& out, StringKey fileNameKey, const tchar*)
			{
				CHECK_TRUE(fileNameKey == sourceFileKey);
				++providerCallCount;
				out.size = sizeof(sourceData);
				out.storedSize = writeResult.storedSize;
				return true; // Deliberately no handle: using the external mapping would fail.
			});

		CasKey storedKey;
		CHECK_TRUE(storage.StoreCasFile(storedKey, sourceFile.data, CasKeyZero, false));
		CHECK_TRUE(storedKey == sourceKey);
		CHECK_TRUE(providerCallCount == 1);

		StringBuffer<> copiedFile(rootDir);
		copiedFile.Append(TCV("copied.obj"));
		CHECK_TRUE(storage.CopyOrLink(storedKey, copiedFile.data, DefaultAttributes()));
		FileAccessor copiedFileAccessor(logger, copiedFile.data);
		CHECK_TRUE(copiedFileAccessor.OpenMemoryRead());
		CHECK_TRUE(copiedFileAccessor.GetSize() == sizeof(sourceData));
		CHECK_TRUE(memcmp(copiedFileAccessor.GetData(), sourceData, sizeof(sourceData)) == 0);

		StringBuffer<> largeSourceFile(rootDir);
		largeSourceFile.Append(TCV("large.obj"));
		constexpr u64 largePayloadSize = BufferSlotSize + 1;
		Vector<u8> largePayload(largePayloadSize, 'L');
		CasKey largeSourceKey = CalculateCasKey(largePayload.data(), largePayload.size(), true, nullptr, largeSourceFile.data);
		CompressedFileHeader largeHeader(largeSourceKey);
		FileAccessor largeSourceFileAccessor(logger, largeSourceFile.data);
		CHECK_TRUE(largeSourceFileAccessor.CreateMemoryWrite(false, DefaultAttributes(), sizeof(largeHeader) + largePayloadSize));
		memcpy(largeSourceFileAccessor.GetData(), &largeHeader, sizeof(largeHeader));
		memcpy(largeSourceFileAccessor.GetData() + sizeof(largeHeader), largePayload.data(), largePayload.size());
		CHECK_TRUE(largeSourceFileAccessor.Close());

		StringKey largeSourceFileKey = CaseInsensitiveFs ? ToStringKeyLower(largeSourceFile) : ToStringKey(largeSourceFile);
		storage.SetCachedFileInfo(largeSourceFileKey, largeSourceKey, 0, sizeof(largeHeader) + largePayloadSize);
		storage.RegisterExternalFileMappingsProvider([&](Storage::ExternalFileMapping& out, StringKey fileNameKey, const tchar*)
			{
				CHECK_TRUE(fileNameKey == largeSourceFileKey);
				out.size = largePayloadSize;
				out.storedSize = sizeof(largeHeader) + largePayloadSize;
				return true;
			});

		CasKey largeStoredKey;
		CHECK_TRUE(storage.StoreCasFile(largeStoredKey, largeSourceFile.data, CasKeyZero, false));
		CHECK_TRUE(largeStoredKey == largeSourceKey);
		StringBuffer<> largeCasFile;
		CHECK_TRUE(storage.GetCasFileName(largeCasFile, largeStoredKey));
		FileAccessor largeCasFileAccessor(logger, largeCasFile.data);
		CHECK_TRUE(largeCasFileAccessor.OpenMemoryRead());
		CHECK_TRUE(largeCasFileAccessor.GetSize() == largePayload.size());
		CHECK_TRUE(memcmp(largeCasFileAccessor.GetData(), largePayload.data(), largePayload.size()) == 0);
		return true;
	}

	UBA_TEST(Storage, LargeCompressedWrite)
	{
		WorkManagerImpl workManager(4);
		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("UbaLargeCompressedWrite"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageCreateInfo storageInfo(rootDir.data, logger.m_writer, workManager);
		storageInfo.casCapacityBytes = 256ull * 1024 * 1024;
		StorageImpl storage(storageInfo);

		rootDir.EnsureEndsWithSlash();
		StringBuffer<> compressedFile(rootDir);
		compressedFile.Append(TCV("large.obj"));

		constexpr u64 sourceSize = BufferSlotSize * 4 + 1;
		Vector<u8> sourceData(sourceSize, 0);
		u32 random = 0x12345678;
		for (u64 i = 0; i != BufferSlotSize + BufferSlotHalfSize; ++i)
		{
			random = random * 1664525 + 1013904223;
			sourceData[i] = u8(random >> 24);
		}

		CasKey sourceKey = CalculateCasKey(sourceData.data(), sourceData.size(), true, &workManager, compressedFile.data);
		CasKey concurrentSourceKey;
		Thread casKeyThread([&]()
			{
				concurrentSourceKey = CalculateCasKey(sourceData.data(), sourceData.size(), true, &workManager, compressedFile.data);
				return 0;
			}, TC("TestCasKey"));
		u8 placeholderHeader[sizeof(CompressedFileHeader)] = {};
		bool headerFinalized = false;
		Storage::WriteResult writeResult;
		CHECK_TRUE(storage.WriteCompressedFile(writeResult, TC("Memory"), InvalidFileHandle, sourceData.data(), sourceData.size(), compressedFile.data, placeholderHeader, sizeof(placeholderHeader), 0, nullptr, [&](FileAccessor& destinationFile)
			{
				headerFinalized = true;
				if (!casKeyThread.Wait())
					return false;
				CompressedFileHeader header(concurrentSourceKey);
				if (!SetFilePointer(logger, compressedFile.data, destinationFile.GetHandle(), 0))
					return false;
				return destinationFile.Write(&header, sizeof(header));
			}));
		CHECK_TRUE(headerFinalized);

		FileAccessor compressedFileAccessor(logger, compressedFile.data);
		CHECK_TRUE(compressedFileAccessor.OpenMemoryRead());
		CHECK_TRUE(compressedFileAccessor.GetSize() == writeResult.storedSize);
		CHECK_TRUE(compressedFileAccessor.GetSize() > sizeof(CompressedFileHeader) + sizeof(u64));
		CHECK_TRUE(((CompressedFileHeader*)compressedFileAccessor.GetData())->casKey == sourceKey);

		const u8* compressedData = compressedFileAccessor.GetData() + sizeof(CompressedFileHeader);
		u64 decompressedSize = *(const u64*)compressedData;
		compressedData += sizeof(u64);
		CHECK_TRUE(decompressedSize == sourceData.size());

		Vector<u8> decompressedData(decompressedSize);
		u64 compressedSize = compressedFileAccessor.GetSize() - sizeof(CompressedFileHeader) - sizeof(u64);
		CHECK_TRUE(storage.DecompressMemoryToMemory(compressedData, compressedSize, decompressedData.data(), decompressedData.size(), compressedFile.data, TC("Memory")));
		CHECK_TRUE(memcmp(decompressedData.data(), sourceData.data(), sourceData.size()) == 0);
		return true;
	}

	UBA_TEST(Storage, SegmentedCompressedWrite)
	{
		WorkManagerImpl workManager(4);
		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("UbaSegmentedCompressedWrite"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageCreateInfo storageInfo(rootDir.data, logger.m_writer, workManager);
		storageInfo.casCapacityBytes = 256ull * 1024 * 1024;
		StorageImpl storage(storageInfo);
		SharedMemoryAllocator& allocator = storage.GetSharedMemory();

		// Model compressed object outputs: several allocations are trimmed after their useful
		// prefixes, leaving isolated small holes which a subsequently growing PCH consumes.
		constexpr u64 objectAllocationSize = 4 * 1024 * 1024;
		constexpr u64 objectUsedSize = 1 * 1024 * 1024;
		Vector<SharedMemoryHandle> objectHandles;
		for (u32 i = 0; i != 12; ++i)
		{
			SharedMemoryHandle handle = allocator.CreateHandle(logger, TC("TrimmedObject"));
			allocator.ExtendMemory(handle, objectAllocationSize, TC("TrimmedObject"), false);
			objectHandles.push_back(handle);
		}
		auto objectGuard = MakeGuard([&]()
			{
				for (SharedMemoryHandle handle : objectHandles)
					allocator.CloseHandle(logger, handle, TC("TrimmedObject"));
			});
		for (SharedMemoryHandle handle : objectHandles)
			allocator.TrimMemory(handle, objectUsedSize);

		constexpr u64 sourceSize = BufferSlotSize + PageSize;
		constexpr u64 growthSize = 2 * 1024 * 1024;
		SharedMemoryHandle sourceHandle = allocator.CreateHandle(logger, TC("GrowingPch"));
		auto sourceGuard = MakeGuard([&]() { allocator.CloseHandle(logger, sourceHandle, TC("GrowingPch")); });
		for (u64 allocated = 0; allocated != sourceSize;)
		{
			u64 toAllocate = Min(growthSize, sourceSize - allocated);
			allocator.ExtendMemory(sourceHandle, toAllocate, TC("GrowingPch"), false);
			allocated += toAllocate;
		}

		Vector<u8> sourceData(sourceSize);
		u32 random = 0x12345678;
		for (u8& value : sourceData)
		{
			random = random * 1664525 + 1013904223;
			value = u8(random >> 24);
		}

		CHECK_TRUE(allocator.WriteMemory(sourceHandle, sourceData.data(), sourceData.size()));
		CasKey contiguousKey = CalculateCasKey(sourceData.data(), sourceSize, true, &workManager, TC("GrowingPch"));

		SharedMemoryBuffer readBuffer;
		CHECK_TRUE(allocator.GetMemoryBuffer(readBuffer, sourceHandle, 0, sourceSize));
		CHECK_TRUE(allocator.GetRefCount(sourceHandle) == 2);
		CHECK_TRUE(readBuffer.slices.size() > 1);
		CasKey segmentedKey = CalculateCasKey(readBuffer, true, &workManager, TC("GrowingPch"));
		CHECK_TRUE(segmentedKey == contiguousKey);

		rootDir.EnsureEndsWithSlash();
		StringBuffer<> compressedFile(rootDir);
		compressedFile.Append(TCV("segmented.pch"));
		CompressedFileHeader header(segmentedKey);
		Storage::WriteResult writeResult;
		CHECK_TRUE(storage.WriteCompressedFile(writeResult, TC("SharedMemorySlices"), InvalidFileHandle, nullptr, sourceSize, compressedFile.data, &header, sizeof(header), 0, &readBuffer));

		FileAccessor compressedFileAccessor(logger, compressedFile.data);
		CHECK_TRUE(compressedFileAccessor.OpenMemoryRead());
		const u8* compressedData = compressedFileAccessor.GetData() + sizeof(header);
		u64 decompressedSize = *(const u64*)compressedData;
		compressedData += sizeof(u64);
		CHECK_TRUE(decompressedSize == sourceSize);

		Vector<u8> decompressedData(decompressedSize);
		u64 compressedSize = compressedFileAccessor.GetSize() - sizeof(CompressedFileHeader) - sizeof(u64);
		CHECK_TRUE(storage.DecompressMemoryToMemory(compressedData, compressedSize, decompressedData.data(), decompressedData.size(), compressedFile.data, TC("Memory")));
		CHECK_TRUE(memcmp(decompressedData.data(), sourceData.data(), sourceData.size()) == 0);

		StringBuffer<> mappedSource(rootDir);
		mappedSource.Append(TCV("mapped-source.pch"));
		StringKey mappedSourceKey = CaseInsensitiveFs ? ToStringKeyLower(mappedSource) : ToStringKey(mappedSource);
		storage.RegisterExternalFileMappingsProvider([&](Storage::ExternalFileMapping& out, StringKey fileNameKey, const tchar*)
			{
				if (fileNameKey != mappedSourceKey)
					return false;
				out.handle = allocator.DuplicateHandle(sourceHandle, TC("SegmentedCompressedWrite"));
				out.size = sourceSize;
				out.createIndependentMapping = true;
				return true;
			});

		CasKey mappedKey;
		CHECK_TRUE(storage.StoreCasFile(mappedKey, mappedSource.data, CasKeyZero, false));
		CHECK_TRUE(mappedKey == segmentedKey);
		StringBuffer<> mappedCopy(rootDir);
		mappedCopy.Append(TCV("mapped-copy.pch"));
		CHECK_TRUE(storage.CopyOrLink(mappedKey, mappedCopy.data, DefaultAttributes()));
		FileAccessor mappedCopyAccessor(logger, mappedCopy.data);
		CHECK_TRUE(mappedCopyAccessor.OpenMemoryRead());
		CHECK_TRUE(mappedCopyAccessor.GetSize() == sourceData.size());
		CHECK_TRUE(memcmp(mappedCopyAccessor.GetData(), sourceData.data(), sourceData.size()) == 0);
		readBuffer.Reset();
		CHECK_TRUE(allocator.GetRefCount(sourceHandle) == 1);

		SharedMemoryHandle pinnedHandle = allocator.CreateHandle(logger, TC("PinnedBuffer"));
		allocator.ExtendMemory(pinnedHandle, PageSize, TC("PinnedBuffer"), false);
		u32 pinnedValue = 0x12345678;
		CHECK_TRUE(allocator.WriteMemory(pinnedHandle, &pinnedValue, sizeof(pinnedValue)));
		SharedMemoryBuffer pinnedBuffer;
		CHECK_TRUE(allocator.GetMemoryBuffer(pinnedBuffer, pinnedHandle, 0, sizeof(pinnedValue)));
		allocator.CloseHandle(logger, pinnedHandle, TC("PinnedBufferOwner"));
		u32 readPinnedValue = 0;
		CHECK_TRUE(pinnedBuffer.ReadMemory(&readPinnedValue, 0, sizeof(readPinnedValue)));
		CHECK_TRUE(readPinnedValue == pinnedValue);
		pinnedBuffer.Reset();
		return true;
	}

	UBA_TEST(Storage, RemoteStore)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp serverTcp(logWriter, TC("ServerTcp"));
		NetworkBackendTcp clientTcp(logWriter, TC("ClientTcp"));

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);
		auto dg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageServerCreateInfo storageServerInfo(server, rootDir.data, logger.m_writer);
		storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		StorageServer storageServer(storageServerInfo);

		auto g = MakeGuard([&]() { server.DisconnectClients(); });

		rootDir.Append(TCV("Client"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageClientCreateInfo storageClientInfo(client, rootDir.data);
		StorageClient storageClient(storageClientInfo);
		storageClient.Start();

		CHECK_TRUE(storageClient.LoadCasTable(true));

		rootDir.EnsureEndsWithSlash();

		CHECK_TRUEF(server.StartListen(serverTcp, 1234), TC("Failed to listen"));
		Sleep(100);
		CHECK_TRUEF(client.Connect(clientTcp, TC("127.0.0.1"), 1234), TC("Failed to connect"));
		auto cg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> fileName;
		{
			fileName.Append(rootDir).Append(TCV("UbaTestFile"));
			FileAccessor fileHandle(logger, fileName.data);
			CHECK_TRUEF(fileHandle.CreateWrite(), TC("Failed to create file for write"));
			u8 byte = 'H';
			CHECK_TRUE(fileHandle.Write(&byte, 1));
			CHECK_TRUE(fileHandle.Close());
		}

		CasKey key;
		bool storeCompressed = false;
		if (!storageClient.StoreCasFileClient(key, ToStringKeyLower(fileName), fileName.data, SharedMemoryHandle{}, 0, 0, TC("UbaTestFile"), false, storeCompressed))
			return logger.Error(TC("Failed to store file %s"), fileName.data);

		fileName.Clear().Append(testRootDir).Append(TCV("Uba")).Append(PathSeparator).Append(TCV("UbaTestFile"));
		CHECK_TRUEF(storageServer.CopyOrLink(key, fileName.data, DefaultAttributes()), TC("Failed to copy cas to file %s"), fileName.data);
		return true;
	}

	UBA_TEST(Storage, RemoteFetchUncompressedFromCompressedServer)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp serverTcp(logWriter, TC("ServerTcp"));
		NetworkBackendTcp storeTcp(logWriter, TC("StoreTcp"));
		NetworkBackendTcp fetchTcp(logWriter, TC("FetchTcp"));

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient storeClient(ctorSuccess, logWriter);
		NetworkClient fetchClient(ctorSuccess, logWriter);
		auto dg = MakeGuard([&]() { storeClient.Disconnect(); fetchClient.Disconnect(); });

		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("UbaRemoteFetchUncompressed"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageServerCreateInfo storageServerInfo(server, rootDir.data, logWriter);
		storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		storageServerInfo.storeCompressed = true;
		StorageServer storageServer(storageServerInfo);
		auto sg = MakeGuard([&]() { server.DisconnectClients(); });

		StringBuffer<> storeRoot(rootDir);
		storeRoot.Append(TCV("StoreClient"));
		StorageClientCreateInfo storeStorageInfo(storeClient, storeRoot.data);
		StorageClient storeStorage(storeStorageInfo);
		storeStorage.Start();
		CHECK_TRUE(storeStorage.LoadCasTable(true));

		StringBuffer<> fetchRoot(rootDir);
		fetchRoot.Append(TCV("FetchClient"));
		StorageClientCreateInfo fetchStorageInfo(fetchClient, fetchRoot.data);
		StorageClient fetchStorage(fetchStorageInfo);
		fetchStorage.Start();
		CHECK_TRUE(fetchStorage.LoadCasTable(true));

		CHECK_TRUEF(server.StartListen(serverTcp, 1234), TC("Failed to listen"));
		Sleep(100);
		CHECK_TRUEF(storeClient.Connect(storeTcp, TC("127.0.0.1"), 1234), TC("Failed to connect store client"));
		CHECK_TRUEF(fetchClient.Connect(fetchTcp, TC("127.0.0.1"), 1234), TC("Failed to connect fetch client"));

		storeRoot.EnsureEndsWithSlash();
		StringBuffer<> sourceFile(storeRoot);
		sourceFile.Append(TCV("UbaTestFile.obj"));
		{
			FileAccessor file(logger, sourceFile.data);
			CHECK_TRUEF(file.CreateWrite(), TC("Failed to create source file"));
			const u8 contents[] = { 'R', 'A', 'D', 'O', 'B', 'J' };
			CHECK_TRUE(file.Write(contents, sizeof(contents)));
			CHECK_TRUE(file.Close());
		}

		CasKey casKey;
		bool storeCompressed = false;
		CHECK_TRUEF(storeStorage.StoreCasFileClient(casKey, ToStringKeyLower(sourceFile), sourceFile.data, SharedMemoryHandle{}, 0, 0, TC("UbaTestFile.obj"), false, storeCompressed), TC("Failed to store source file"));
		CHECK_TRUE(!IsCompressed(casKey));

		Storage::RetrieveResult result;
		CHECK_TRUEF(fetchStorage.RetrieveCasFile(result, casKey, StringKeyZero, TC("KnownInput")), TC("Failed to retrieve uncompressed CAS from compressed server"));
		CHECK_TRUE(result.casKey == casKey);

		StringBuffer<> retrievedFile;
		fetchStorage.GetCasFileName(retrievedFile, result.casKey);
		CHECK_TRUEF(FilesEqual(logger, sourceFile.data, retrievedFile.data), TC("Retrieved CAS content differs from source"));
		return true;
	}

	UBA_TEST(Storage, RemoteFetch)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp serverTcp(logWriter, TC("ServerTcp"));
		NetworkBackendTcp clientTcp(logWriter, TC("ClientTcp"));

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);
		auto dg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageServerCreateInfo storageServerInfo(server, rootDir.data, logger.m_writer);
		storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		storageServerInfo.storeCompressed = false;
		StorageServer storageServer(storageServerInfo);

		auto g = MakeGuard([&]() { server.DisconnectClients(); });

		rootDir.Append(TCV("Client"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageClientCreateInfo storageClientInfo(client, rootDir.data);
		StorageClient storageClient(storageClientInfo);
		storageClient.Start();

		CHECK_TRUE(storageClient.LoadCasTable(true));

		rootDir.EnsureEndsWithSlash();

		CHECK_TRUEF(server.StartListen(serverTcp, 1234), TC("Failed to listen"));
		Sleep(100);
		CHECK_TRUEF(client.Connect(clientTcp, TC("127.0.0.1"), 1234), TC("Failed to connect"));
		auto cg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> fileName;
#if 1
		{
			fileName.Append(rootDir).Append(TCV("UbaTestFile"));
			FileAccessor fileHandle(logger, fileName.data);
			CHECK_TRUEF(fileHandle.CreateWrite(), TC("Failed to create file for write"));
			u8 byte = 'H';
			CHECK_TRUE(fileHandle.Write(&byte, 1));
			CHECK_TRUE(fileHandle.Close());
		}
#else
		fileName.Append(TCV("e:\\dev\\fn\\QAGame\\Saved\\StagedBuilds\\PS5_Temp\\Split\\qagame\\content\\paks\\qagame-ps5.ucas\\.copied"));
#endif

		CasKey casKey;
		if (!storageServer.CalculateCasKey(casKey, {}, fileName.data))
			return false;

		casKey = AsCompressed(casKey, false);

		Storage::RetrieveResult result;
		if (!storageClient.RetrieveCasFile(result, casKey, {}, fileName.data))
			return logger.Error(TC("Failed to retrieve file %s"), fileName.data);

		storageClient.DropCasFile(casKey, true, fileName.data, false);
		storageServer.DropCasFile(casKey, true, fileName.data, false);
		if (!storageClient.RetrieveCasFile(result, casKey, {}, fileName.data))
			return logger.Error(TC("Failed to retrieve file %s"), fileName.data);

		if constexpr (StorageNetworkVersion >= 5)
		{
			StringKey testFileNameKey = ToStringKeyLower(fileName);

			auto& sharedMem = storageServer.GetSharedMemory();
			auto memHandle = sharedMem.CreateHandle(logger, TC(""));
			sharedMem.ExtendMemory(memHandle, 1);
			u8* mem = sharedMem.MapView(memHandle, TC(""), SharedMemoryMapType_ReadWrite);
			*mem = 'H';
			sharedMem.UnmapView(memHandle, mem);

			storageServer.RegisterExternalFileMappingsProvider([&](Storage::ExternalFileMapping& out, StringKey fileNameKey, const tchar* fileName)
				{
					CHECK_TRUE(fileNameKey == testFileNameKey);
					out.handle = sharedMem.DuplicateHandle(memHandle, TC(""));
					out.size = 1;
					out.dropCasAfterUse = true;
					out.createIndependentMapping = true;
					return true;
				});

			storageClient.DropCasFile(casKey, true, fileName.data, false);
			storageServer.DropCasFile(casKey, true, fileName.data, false);
			CHECK_TRUEF(storageClient.RetrieveCasFile(result, casKey, testFileNameKey, TC("KnownInput")), TC("Failed to retrieve file %s"), fileName.data);

			storageClient.DropCasFile(casKey, true, fileName.data, false);
			storageServer.DropCasFile(casKey, true, fileName.data, false);
			CHECK_TRUEF(storageClient.RetrieveCasFile(result, casKey, testFileNameKey, TC("KnownInput")), TC("Failed to retrieve file %s"), fileName.data);
		}

		return true;
	}

	UBA_TEST(Storage, RemoteFetchLarge) // Multi-segment fetch; exercises StorageMessageType_FetchSegments batching (server announces support in connect, client reserves one message id per segment)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp serverTcp(logWriter, TC("ServerTcp"));
		NetworkBackendTcp clientTcp(logWriter, TC("ClientTcp"));

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);
		auto dg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageServerCreateInfo storageServerInfo(server, rootDir.data, logger.m_writer);
		storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		storageServerInfo.storeCompressed = false;
		StorageServer storageServer(storageServerInfo);

		auto g = MakeGuard([&]() { server.DisconnectClients(); });

		rootDir.Append(TCV("Client"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageClientCreateInfo storageClientInfo(client, rootDir.data);
		StorageClient storageClient(storageClientInfo);
		storageClient.Start();

		CHECK_TRUE(storageClient.LoadCasTable(true));

		rootDir.EnsureEndsWithSlash();

		CHECK_TRUEF(server.StartListen(serverTcp, 1234), TC("Failed to listen"));
		Sleep(100);
		CHECK_TRUEF(client.Connect(clientTcp, TC("127.0.0.1"), 1234), TC("Failed to connect"));
		auto cg = MakeGuard([&]() { client.Disconnect(); });

		constexpr u64 FileSize = 3 * 1024 * 1024 + 12345; // several segments plus an uneven tail
		StringBuffer<> fileName;
		fileName.Append(rootDir).Append(TCV("UbaTestFileLarge"));
		{
			FileAccessor fileHandle(logger, fileName.data);
			CHECK_TRUEF(fileHandle.CreateWrite(), TC("Failed to create file for write"));
			u32 data[1024];
			u64 written = 0;
			u32 counter = 0;
			while (written < FileSize)
			{
				for (u32& d : data)
					d = counter++;
				u64 toWrite = Min(FileSize - written, u64(sizeof(data)));
				CHECK_TRUE(fileHandle.Write(data, toWrite));
				written += toWrite;
			}
			CHECK_TRUE(fileHandle.Close());
		}

		CasKey casKey;
		CHECK_TRUE(storageServer.CalculateCasKey(casKey, {}, fileName.data));
		casKey = AsCompressed(casKey, false);

		Storage::RetrieveResult result;
		CHECK_TRUEF(storageClient.RetrieveCasFile(result, casKey, {}, fileName.data), TC("Failed to retrieve file %s"), fileName.data);

		StringBuffer<> casFile;
		storageClient.GetCasFileName(casFile, result.casKey);
		FileAccessor original(logger, fileName.data);
		CHECK_TRUE(original.OpenMemoryRead());
		FileAccessor retrieved(logger, casFile.data);
		CHECK_TRUE(retrieved.OpenMemoryRead());
		CHECK_TRUEF(original.GetSize() == retrieved.GetSize(), TC("Retrieved size %llu does not match original %llu"), retrieved.GetSize(), original.GetSize());
		CHECK_TRUEF(memcmp(original.GetData(), retrieved.GetData(), original.GetSize()) == 0, TC("Retrieved content does not match original"));
		return true;
	}

	UBA_TEST(Storage, RemoteStore2)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp serverTcp(logWriter, TC("ServerTcp"));
		NetworkBackendTcp clientTcp(logWriter, TC("ClientTcp"));

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);
		auto dg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageServerCreateInfo storageServerInfo(server, rootDir.data, logger.m_writer);
		storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		storageServerInfo.createIndependentMappings = true;
		StorageServer storageServer(storageServerInfo);

		auto g = MakeGuard([&]() { server.DisconnectClients(); });

		rootDir.Append(TCV("Client"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageClientCreateInfo storageClientInfo(client, rootDir.data);
		StorageClient storageClient(storageClientInfo);
		storageClient.Start();

		CHECK_TRUE(storageClient.LoadCasTable(true));

		rootDir.EnsureEndsWithSlash();

		CHECK_TRUEF(server.StartListen(serverTcp, 1234), TC("Failed to listen"));
		Sleep(100);
		CHECK_TRUEF(client.Connect(clientTcp, TC("127.0.0.1"), 1234), TC("Failed to connect"));
		auto cg = MakeGuard([&]() { client.Disconnect(); });

		StringBuffer<> sourceFileName;
		{
			sourceFileName.Append(rootDir).Append(TCV("UbaTestFile"));
			FileAccessor fileHandle(logger, sourceFileName.data);
			CHECK_TRUEF(fileHandle.CreateWrite(), TC("Failed to create file for write"));
			u8 byte = 'H';
			CHECK_TRUE(fileHandle.Write(&byte, 1));
			CHECK_TRUE(fileHandle.Close());
		}

		StringBuffer<> destFileName;
		CasKey key;
		auto store = [&]()
			{
				bool storeCompressed = true;
				if (!storageClient.StoreCasFileClient(key, ToStringKeyLower(sourceFileName), sourceFileName.data, SharedMemoryHandle{}, 0, 0, TC("UbaTestFile"), false, storeCompressed))
					return logger.Error(TC("Failed to store file %s"), sourceFileName.data);
				return true;
			};

		auto copy = [&]()
			{
				destFileName.Clear().Append(testRootDir).Append(TCV("Uba")).Append(PathSeparator).Append(TCV("UbaTestFile"));
				CHECK_TRUE(storageServer.WaitForCasFile(key, destFileName.data));
				if (!storageServer.CopyOrLink(key, destFileName.data, DefaultAttributes(), false, 1, {}, false, true))
					return logger.Error(TC("Failed to copy cas to file %s"), destFileName.data);
				CHECK_TRUEF(FilesEqual(logger, sourceFileName.data, destFileName.data), TC("Files %s and %s not equal"), sourceFileName.data, destFileName.data);
				return true;
			};

		CHECK_TRUE(store());
		CHECK_TRUE(copy());
		CHECK_TRUE(store());
		CHECK_TRUE(copy());

		CHECK_TRUE(store());
		CHECK_TRUE(store());
		CHECK_TRUE(copy());
		CHECK_TRUE(copy());

		CHECK_TRUE(storageServer.StoreCasFile(key, sourceFileName.data, {}, true));

		//client.Fetch
		CHECK_TRUE(store());
		//if (!copy())
		//	return false;

		// Large file
		{
			sourceFileName.Clear().Append(rootDir).Append(TCV("UbaTestFile2"));
			FileAccessor fileHandle(logger, sourceFileName.data);
			CHECK_TRUEF(fileHandle.CreateWrite(), TC("Failed to create file for write"));
			
			// 256*64*1024 = 16mb file
			u32 data[16*1024];
			for (u32 i=0;i!=256; ++i)
			{
				for (u32 j=0;j!=sizeof_array(data); ++j)
					data[j] = u32(rand());
				CHECK_TRUE(fileHandle.Write(data, sizeof(data)));
			}
			CHECK_TRUE(fileHandle.Close());
		}

		CHECK_TRUE(store());
		CHECK_TRUE(copy());

		return true;
	}

}
