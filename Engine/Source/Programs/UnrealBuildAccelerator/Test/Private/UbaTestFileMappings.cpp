// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaLogger.h"
#include "UbaFileMapping.h"
#include "UbaFileMappingBuffer.h"
#include "UbaSharedMemoryAllocator.h"

UBA_DEFINE_TEST_GROUP(FileMapping, 40)

namespace uba
{
	bool TestFileMappingInner(LoggerWithWriter& logger, const StringBufferBase& rootDir, FileMappingBackend& backend)
	{
		FileMappingHandle fmh = backend.Create(logger, PAGE_READWRITE|SEC_RESERVE, 1024*1024, nullptr, TC("Test"));
		CHECK_TRUE(fmh.IsValid());
		u8* memory = backend.Map(logger, fmh, FILE_MAP_READ|FILE_MAP_WRITE, 0, 64*1024, false);
		CHECK_TRUE(memory);
		CHECK_TRUE(backend.Unmap(logger, memory, 64*1024, TC(""), false));
		CHECK_TRUE(backend.Close(logger, fmh, TC("")));
		return true;
	}

	UBA_TEST(FileMapping, Basic)
	{
		FileMappingBackend backend;
		CHECK_TRUE(TestFileMappingInner(logger, testRootDir, backend));

		#if PLATFORM_WINDOWS
		if (!IsRunningWine())
			return true;
		HMODULE m = LoadLibraryW(L"UbaWine.dll.so");
		CHECK_TRUEF(m, TC("Failed to load UbaWine module"));
		FileMappingBackend wineBackend;
		CHECK_TRUE(FileMapping_GetWineBackend(wineBackend, logger, m));
		CHECK_TRUE(TestFileMappingInner(logger, testRootDir, wineBackend));
		#endif
		return true;
	}

#if !PLATFORM_WINDOWS
	// Darwin rejects mmap(MAP_PRIVATE) on a POSIX shm object with EINVAL, and FileMapping_Create always
	// uses shm_open on Mac (the disk-backing branch is PLATFORM_LINUX only). MemoryMapType_CopyOnWrite
	// therefore can never succeed there, so neither half of this test is meaningful on Mac.
	UBA_TEST_IF(FileMapping, HostMappingAddressCollision, !IsMac)
	{
		FileMapping_EnsureFdServer(logger);
		constexpr u64 size = 3 * PageSize;
		FileMappingHandle backing = FileMapping_Create(logger, PAGE_READWRITE, size, nullptr, TC("AddressCollision"));
		CHECK_TRUE(backing.IsValid());
		auto closeBacking = MakeGuard([&]() { FileMapping_Close(logger, backing, TC("AddressCollision")); });
		u8* occupied = FileMapping_Map(logger, backing, FILE_MAP_READ | FILE_MAP_WRITE, 0, size);
		CHECK_TRUE(occupied);
		auto unmapOccupied = MakeGuard([&]() { FileMapping_Unmap(logger, occupied, size, TC("AddressCollision")); });
		memset(occupied, 0x5a, size);

		// The incoming mapping contains different bytes so an accidental MAP_FIXED overwrite is visible.
		FileMappingHandle incoming = FileMapping_Create(logger, PAGE_READWRITE, size, nullptr, TC("IncomingSnapshot"));
		CHECK_TRUE(incoming.IsValid());
		auto closeIncoming = MakeGuard([&]() { FileMapping_Close(logger, incoming, TC("IncomingSnapshot")); });
		for (u32 page = 0; page != 3; ++page)
		{
			FileMappingHandle duplicate = FileMapping_DuplicateFromHost(incoming, "IncomingSnapshot");
			CHECK_TRUE(duplicate.IsValid());
			u8* mapped = FileMapping_MapFromHost2(duplicate, PageSize, 0, MemoryMapType_CopyOnWrite,
				occupied + page * PageSize, "IncomingSnapshot");
			CHECK_TRUE(!mapped);
			for (u64 i = 0; i != size; ++i)
				CHECK_TRUE(occupied[i] == 0x5a);
		}

		// Address-independent attachment still works, and writing the private view must not change backing.
		u8* mapped = FileMapping_MapFromHost2(FileMapping_DuplicateFromHost(incoming, "IncomingSnapshot"),
			size, 0, MemoryMapType_CopyOnWrite, nullptr, "IncomingSnapshot");
		CHECK_TRUE(mapped);
		auto unmapIncoming = MakeGuard([&]() { FileMapping_Unmap(logger, mapped, size, TC("IncomingSnapshot")); });
		CHECK_TRUE(mapped[0] == 0);
		mapped[0] = 0x7b;
		u8* shared = FileMapping_Map(logger, incoming, FILE_MAP_READ, 0, size);
		CHECK_TRUE(shared);
		auto unmapShared = MakeGuard([&]() { FileMapping_Unmap(logger, shared, size, TC("IncomingSnapshot")); });
		CHECK_TRUE(shared[0] == 0);
		return true;
	}
#endif

	bool TestFileMappingBufferInner(LoggerWithWriter& logger, const StringBufferBase& rootDir, FileMappingBackend& backend)
	{
		TrackSystemUsage tsu(logger);
		SharedMemoryAllocator allocator(logger, backend);
		allocator.Init(64ull*1024*1024);
		FileMappingBuffer mappingBuffer(logger, allocator);

		mappingBuffer.Init(TC("Temp"), 4ull*1024*1024, 1024*1024);

		for (u32 i = 0; i != 65; ++i)
		{
			MappedView view = mappingBuffer.AllocAndMapView(1024, 1, TC("Foo"));

			u64 v = i + 1337;
			*(u64*)view.memory = v;
			u64 value = *(u64*)view.memory;
			CHECK_TRUE(value == v);
			mappingBuffer.UnmapView(view, TC("Foo"));

			view = mappingBuffer.MapView(view.handle, view.offset, 1024, TC("Foo"));
			value = *(u64*)view.memory;
			CHECK_TRUE(value == v);
			mappingBuffer.UnmapView(view, TC("Foo"));
		}

		{
			// Allow shrink
			MappedView view1 = mappingBuffer.AllocAndMapView(1024, 1, TC("Foo"));
			MappedView view2 = mappingBuffer.AllocAndMapView(1024, 1, TC("Foo"));
			mappingBuffer.UnmapView(view1, TC("Foo"), 1024);
			mappingBuffer.UnmapView(view2, TC("Foo"), 512);
		}

		{
			// Independent
			MappedView view = mappingBuffer.AllocAndMapView(1024, 1, TC("Foo"), true);
			*(u64*)view.memory = 1337;
			u64 value = *(u64*)view.memory;
			CHECK_TRUE(value == 1337);
			mappingBuffer.UnmapView(view, TC("Foo"), 1024);
			view = mappingBuffer.MapView(view.handle, view.offset, 1024, TC("Foo"));
			value = *(u64*)view.memory;
			CHECK_TRUE(value == 1337);
			mappingBuffer.UnmapView(view, TC("Foo"), 1024);
		}
		return true;
	}

	UBA_TEST(FileMapping, Buffer)
	{
		FileMappingBackend backend;
		CHECK_TRUE(TestFileMappingBufferInner(logger, testRootDir, backend));

#if PLATFORM_WINDOWS
		if (!IsRunningWine())
			return true;
		HMODULE m = LoadLibraryW(L"UbaWine.dll.so");
		CHECK_TRUEF(m, TC("Failed to load UbaWine module"));
		FileMappingBackend wineBackend;
		CHECK_TRUE(FileMapping_GetWineBackend(wineBackend, logger, m));
		CHECK_TRUE(TestFileMappingBufferInner(logger, testRootDir, wineBackend));
#endif
		return true;
	}
}
