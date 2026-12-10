// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaCompressedFileHeader.h"
#include "UbaConfig.h"
#include "UbaFileAccessor.h"
#include "UbaFileMapping.h"
#include "UbaProcess.h"
#include "UbaProcessStartInfoHolder.h"
#include "UbaSessionServer.h"
#include "UbaScheduler.h"
#include "UbaTest.h"

#if !PLATFORM_WINDOWS
#include <sys/mman.h>
#endif

UBA_DEFINE_TEST_GROUP(DirectoryVisibility, 155)

namespace uba
{
	static StringBuffer<> VisibilityPath(StringView root, StringView suffix)
	{
		StringBuffer<> path;
		path.Append(root).EnsureEndsWithSlash().Append(suffix).FixPathSeparators();
		return path;
	}

	static StringKey VisibilityKey(StringView path)
	{
		return CaseInsensitiveFs ? ToStringKeyLower(path) : ToStringKey(path);
	}

	static bool VisibilityCreateFile(LoggerWithWriter& logger, StringView dir, StringView name, StringView contents)
	{
		StringBuffer<> terminated(dir);
		CHECK_TRUE(DirectoryCache().CreateDirectory(logger, terminated.data));
		return CreateTestFile(logger, dir, name, contents);
	}

	static bool RunVisibilitySession(LoggerWithWriter& logger, const StringBufferBase& root, const TestSessionFunction& test, bool remote = false)
	{
		// Keep the list deliberately non-canonical to exercise configuration parsing too.
		auto hidden = VisibilityPath(root, TCV("WorkingDir/hidden"));
		auto other = VisibilityPath(root, TCV("WorkingDir/other hidden"));
		StringBuffer<> folders;
		folders.Append(';').Append(hidden).Append(TCV("/./;;")).Append(other).Append(TCV("/;"));
		Config config;
		config.AddTable(TC("Session")).AddValue(TC("InvisibleFolders"), folders.data);
		return remote ? RunRemote(logger, root, config, test) : RunLocal(logger, root, config, test);
	}

	static bool VisibilityRunProcess(LoggerWithWriter& logger, const tchar* workingDir, const RunProcessFunction& runProcess, const tchar* arguments, const tchar* dirs = TC(""), const tchar* files = TC(""))
	{
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		ProcessStartInfo info;
		info.application = app.data;
		info.workingDir = workingDir;
		info.arguments = arguments;
		info.overlayDirs = dirs;
		info.overlayFiles = files;
		ProcessHandle process = runProcess(info);
		CHECK_TRUE(process.IsValid());
		CHECK_TRUE(process.WaitForExit(30'000));
		if (process.GetExitCode() == 0)
			return true;
		for (auto& line : process.GetLogLines())
			logger.Error(line.text.c_str());
		return logger.Error(TC("Directory visibility process failed (%u): %s"), process.GetExitCode(), arguments);
	}

	UBA_TEST(DirectoryVisibility, Matching)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			DirectoryTableHolder& holder = session;
			auto hidden = VisibilityPath(ToView(wd), TCV("hidden"));
			CHECK_TRUE(holder.IsInInvisibleFolder(hidden));
			CHECK_TRUE(holder.IsInInvisibleFolder(VisibilityPath(hidden, TCV(""))));
			CHECK_TRUE(holder.IsInInvisibleFolder(VisibilityPath(hidden, TCV("nested/output.obj"))));
			CHECK_TRUE(holder.IsInInvisibleFolder(VisibilityPath(ToView(wd), TCV("other hidden/output"))));
			CHECK_TRUE(!holder.IsInInvisibleFolder(VisibilityPath(ToView(wd), TCV("hidden-sibling/output"))));
			CHECK_TRUE(!holder.IsInInvisibleFolder(VisibilityPath(ToView(wd), TCV("visible/hidden/output"))));
			CHECK_TRUE(!holder.IsInInvisibleFolder(ToView(wd)));
			CHECK_TRUE(!holder.IsInInvisibleFolder({}));
			// Prefix views need not end at a NUL, including a view of the folder itself.
			auto longer = VisibilityPath(hidden, TCV("child"));
			CHECK_TRUE(holder.IsInInvisibleFolder(StringView(longer.data, hidden.count)));
			CHECK_TRUE(!holder.IsInInvisibleFolder(StringView(longer.data, hidden.count - 1)));
			auto differentCase = VisibilityPath(ToView(wd), TCV("HIDDEN/output"));
			CHECK_TRUE(holder.IsInInvisibleFolder(differentCase) == CaseInsensitiveFs);
			return true;
		});
	}

	// UbaPlatform.h hardcodes CaseInsensitiveFs=false for Mac, but the default APFS volume is
	// case-insensitive. The two "case-sensitive sibling" steps below then put HIDDEN/visible.txt in the
	// same directory as hidden/, which the visibility filter correctly hides. The filtering is right;
	// the test's case-sensitivity assumption is not.
	UBA_TEST_IF(DirectoryVisibility, ParentEnumeration, !IsMac)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto hidden = VisibilityPath(ToView(wd), TCV("hidden"));
			CHECK_TRUE(VisibilityCreateFile(logger, hidden, TCV("existing.txt"), TCV("hidden contents")));
			CHECK_TRUE(VisibilityCreateFile(logger, ToView(wd), TCV("visible.txt"), TCV("visible")));
			if constexpr (!CaseInsensitiveFs)
				CHECK_TRUE(VisibilityCreateFile(logger, ToView(wd), TCV("HIDDEN/visible.txt"), TCV("case-sensitive sibling")));
			CHECK_TRUE(session.RefreshDirectory(wd, true));
			MemoryBlock memory(TC("VisibilityReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
			CHECK_TRUE(reader.EntryExists(hidden) == DirectoryTable::Exists_No);
			CHECK_TRUE(reader.EntryExists(VisibilityPath(hidden, TCV("existing.txt"))) == DirectoryTable::Exists_No);
			CHECK_TRUE(reader.EntryExists(VisibilityPath(ToView(wd), TCV("visible.txt"))) == DirectoryTable::Exists_Yes);
			if constexpr (!CaseInsensitiveFs)
				CHECK_TRUE(reader.EntryExists(VisibilityPath(ToView(wd), TCV("HIDDEN"))) == DirectoryTable::Exists_Yes);
			// Refresh must apply the same filter as the initial traversal.
			auto other = VisibilityPath(ToView(wd), TCV("other hidden"));
			CHECK_TRUE(VisibilityCreateFile(logger, other, TCV("late.txt"), TCV("late")));
			CHECK_TRUE(session.RefreshDirectory(wd));
			reader.ParseDirectoryTable(session.GetDirectoryTableSize(nullptr));
			CHECK_TRUE(reader.EntryExists(other) == DirectoryTable::Exists_No);
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, RegistrationDoesNotGrowTables)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto hidden = VisibilityPath(ToView(wd), TCV("hidden"));
			CHECK_TRUE(VisibilityCreateFile(logger, hidden, TCV("existing.txt"), TCV("data")));
			CHECK_TRUE(session.RefreshDirectory(wd, true));
			u32 before = session.GetDirectoryTableSize(nullptr).main;
			auto& holder = static_cast<DirectoryTableHolder&>(session);
			for (u32 i = 0; i != 128; ++i)
			{
				StringBuffer<> dir(hidden);
				dir.EnsureEndsWithSlash().AppendValue(i);
				auto file = VisibilityPath(dir, TCV("output.obj"));
				CHECK_TRUE(VisibilityCreateFile(logger, dir, TCV("output.obj"), TCV("data")));
				CHECK_TRUE(session.RegisterNewDirectory(dir.data, true));
				CHECK_TRUE(session.RegisterNewFile(file.data));
				CHECK_TRUE(session.RefreshDirectory(dir.data, true));
				CHECK_TRUE(holder.RegisterCreateFileForWrite({}, file, 4, 1, DefaultAttributes(), false, true));
				CHECK_TRUE(holder.RegisterDeleteFile({}, file));
				DirTableOffset offset;
				session.WriteDirectoryEntries(VisibilityKey(dir), dir, &offset);
				CHECK_TRUE(!IsValidEntry(offset));
			}
			CHECK_TRUE(session.GetDirectoryTableSize(nullptr).main == before);
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, OverlayIsolationAndSiblings)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto parent = VisibilityPath(ToView(wd), TCV("cold-parent"));
			auto dir = VisibilityPath(parent, TCV("overlay"));
			auto sibling = VisibilityPath(parent, TCV("sibling.txt"));
			CHECK_TRUE(VisibilityCreateFile(logger, parent, TCV("sibling.txt"), TCV("sibling")));
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			u32 before = session.GetDirectoryTableSize(nullptr).main;
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, dir));
			CHECK_TRUE(session.GetDirectoryTableSize(nullptr).main == before);
			MemoryBlock memory(TC("OverlayReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, before);
			reader.InitOverlay(overlay.memory, overlay.size);
			DirTableOffset offset;
			CHECK_TRUE(reader.EntryExists(dir, false, &offset) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(IsDirectory(reader.GetAttributes(offset)));
			CHECK_TRUE(reader.EntryExists(parent, true) != DirectoryTable::Exists_Yes);
			CHECK_TRUE(reader.EntryExists(sibling) == DirectoryTable::Exists_Maybe);
			session.WriteDirectoryEntries(VisibilityKey(parent), parent);
			reader.ParseDirectoryTable(session.GetDirectoryTableSize(&overlay));
			CHECK_TRUE(reader.EntryExists(sibling) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(reader.EntryExists(parent, true, &offset) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(!IsOverlayOffset(offset)); // A partial overlay must not replace the real parent's metadata.
			CHECK_TRUE(reader.EntryExists(dir) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(reader.EntryExists(VisibilityPath(dir, TCV("missing"))) == DirectoryTable::Exists_No);
			reader.DeinitOverlay();
			CHECK_TRUE(reader.EntryExists(dir) == DirectoryTable::Exists_No);
			CHECK_TRUE(reader.EntryExists(sibling) == DirectoryTable::Exists_Yes);
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, OverlayListsAndReset)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto dir = VisibilityPath(ToView(wd), TCV("hidden/first"));
			auto second = VisibilityPath(ToView(wd), TCV("other hidden/second"));
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, {}));
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, TCV(";;;")));
			CHECK_TRUE(overlay.size == 0);
			StringBuffer<> list;
			list.Append(';').Append(dir).Append(TCV("/./;;")).Append(dir).Append(';').Append(second).Append(TCV("/;"));
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, list));
			u32 size = overlay.size;
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, list));
			CHECK_TRUE(overlay.size == size);
			MemoryBlock memory(TC("OverlayListReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, 0);
			reader.InitOverlay(overlay.memory, overlay.size);
			CHECK_TRUE(reader.EntryExists(dir) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(reader.EntryExists(second) == DirectoryTable::Exists_Yes);
			reader.DeinitOverlay();
			{
				OverlayEditScope scope(overlay);
				session.ResetOverlay(overlay, nullptr, 0);
			}
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, second));
			reader.InitOverlay(overlay.memory, overlay.size);
			CHECK_TRUE(reader.EntryExists(dir) != DirectoryTable::Exists_Yes);
			CHECK_TRUE(reader.EntryExists(second) == DirectoryTable::Exists_Yes);
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, StartInfoOwnsOverlayList)
	{
		ProcessStartInfoHolder copy;
		{
			Config config;
			config.AddTable(TC("Process")).AddValue(TC("OverlayDirs"), TC("first;second"));
			ProcessStartInfoHolder original;
			original.Apply(config, TC("Process"));
			ProcessStartInfoHolder constructed(original);
			CHECK_TRUE(Equals(constructed.overlayDirs, TC("first;second")));
			copy = constructed;
		}
		CHECK_TRUE(Equals(copy.overlayDirs, TC("first;second")));
		CHECK_TRUE(copy.overlayDirs == copy.overlayDirsStr.c_str());
		return true;
	}

	UBA_TEST(DirectoryVisibility, OverlayParentPromotion)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			for (auto suffix : { TCV("hidden/parent"), TCV("unknown/parent") })
			{
				auto parent = VisibilityPath(ToView(wd), suffix);
				auto child = VisibilityPath(parent, TCV("child"));
				auto sibling = VisibilityPath(parent, TCV("sibling"));
				for (u32 order = 0; order != 2; ++order)
				{
					DirectoryTableOverlay overlay;
					session.CreateOverlay(overlay);
					auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
					CHECK_TRUE(session.PopulateOverlayDirs(overlay, order ? parent : child));
					MemoryBlock memory(TC("ParentPromotionReader"));
					DirectoryTable reader(memory);
					reader.Init(session.GetDirectoryTableMemory(), 0, 0);
					reader.InitOverlay(overlay.memory, overlay.size);
					if (!order)
					{
						CHECK_TRUE(reader.EntryExists(parent, true) != DirectoryTable::Exists_Yes);
						CHECK_TRUE(reader.EntryExists(child) == DirectoryTable::Exists_Yes);
						CHECK_TRUE(reader.EntryExists(sibling) == (session.IsInInvisibleFolder(parent) ? DirectoryTable::Exists_No : DirectoryTable::Exists_Maybe));
					}
					CHECK_TRUE(session.PopulateOverlayDirs(overlay, order ? child : parent));
					reader.ParseDirectoryTable({ 0, overlay.size });
					for (u32 fresh = 0; fresh != 2; ++fresh)
					{
						CHECK_TRUE(reader.EntryExists(parent) == DirectoryTable::Exists_Yes);
						CHECK_TRUE(reader.EntryExists(parent, true) == DirectoryTable::Exists_Yes);
						CHECK_TRUE(reader.EntryExists(child) == DirectoryTable::Exists_Yes);
						CHECK_TRUE(reader.EntryExists(sibling) == DirectoryTable::Exists_No);
						reader.DeinitOverlay();
						reader.InitOverlay(overlay.memory, overlay.size);
					}
					u32 size = overlay.size;
					CHECK_TRUE(session.PopulateOverlayDirs(overlay, child));
					CHECK_TRUE(session.PopulateOverlayDirs(overlay, parent));
					CHECK_TRUE(overlay.size == size);
				}
			}
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, OverlayParentSnapshot)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto parent = VisibilityPath(ToView(wd), TCV("cold"));
			auto child = VisibilityPath(parent, TCV("child"));
			auto sibling = VisibilityPath(parent, TCV("sibling"));
			auto hidden = VisibilityPath(ToView(wd), TCV("hidden"));
			auto hiddenChild = VisibilityPath(hidden, TCV("child"));
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, child));
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, hiddenChild));
			DirTableSnapshot snapshots[2];
			auto free = MakeGuard([&]()
			{
				for (auto& snap : snapshots)
				{
					if (!snap.handle.IsValid()) continue;
					FileMapping_Unmap(logger, snap.mappedMemory, snap.mappedSize, TC("VisibilitySnapshot"), false);
					FileMapping_Close(logger, snap.handle, TC("VisibilitySnapshot"));
				}
			});
			for (u32 i = 0; i != 2; ++i)
			{
				const u8* previous = i ? snapshots[0].mappedMemory : nullptr;
				CHECK_TRUE(CreateDirectoryTableSnapshot(snapshots[i], 16 * 1024 * 1024, previous, i ? snapshots[0].mappedSize : 0,
					session.GetDirectoryTableMemory(), 0, overlay.memory, overlay.size, TC("VisibilitySnapshot"), logger));
				auto& reader = *(DirectoryTable*)snapshots[i].mappedMemory;
				CHECK_TRUE(reader.EntryExists(parent, true) != DirectoryTable::Exists_Yes);
				CHECK_TRUE(reader.EntryExists(child) == DirectoryTable::Exists_Yes);
				CHECK_TRUE(reader.EntryExists(sibling) == DirectoryTable::Exists_Maybe);
				CHECK_TRUE(reader.EntryExists(hidden, true) != DirectoryTable::Exists_Yes);
				CHECK_TRUE(reader.EntryExists(hiddenChild) == DirectoryTable::Exists_Yes);
				CHECK_TRUE(reader.EntryExists(VisibilityPath(hidden, TCV("missing"))) == DirectoryTable::Exists_No);
			}
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, MixedOverlays)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto dir = VisibilityPath(ToView(wd), TCV("hidden/mixed"));
			auto file = VisibilityPath(dir, TCV("file.txt"));
			CHECK_TRUE(VisibilityCreateFile(logger, dir, TCV("file.txt"), TCV("data")));
			CHECK_TRUE(session.CreateVirtualFile(file.data, "data", 4, true, false));
			for (u32 order = 0; order != 2; ++order)
			{
				DirectoryTableOverlay overlay;
				session.CreateOverlay(overlay);
				auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
				if (order == 0)
					CHECK_TRUE(session.PopulateOverlayDirs(overlay, dir));
				CHECK_TRUE(session.PopulateOverlayFiles(overlay, file));
				if (order == 1)
					CHECK_TRUE(session.PopulateOverlayDirs(overlay, dir));
				MemoryBlock memory(TC("MixedOverlayReader"));
				DirectoryTable reader(memory);
				reader.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
				reader.InitOverlay(overlay.memory, overlay.size);
				CHECK_TRUE(reader.EntryExists(dir) == DirectoryTable::Exists_Yes);
				DirTableOffset offset;
				CHECK_TRUE(reader.EntryExists(file, false, &offset) == DirectoryTable::Exists_Yes);
				DirectoryTable::EntryInformation entry;
				reader.GetEntryInformation(entry, offset);
				CHECK_TRUE(entry.size == 4);
				CHECK_TRUE(!IsDirectory(entry.attributes));
				reader.DeinitOverlay();
				CHECK_TRUE(reader.EntryExists(file) != DirectoryTable::Exists_Yes);
			}
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, CompressedOverlayInputSize)
	{
		#if PLATFORM_WINDOWS
		// An overlay input with no mapping is described from disk. When it was stored compressed the overlay must report
		// its content size, as reading it does, not the compressed size on disk.
		Config config;
		config.AddTable(TC("Session")).AddValue(TC("StoreIntermediateFilesCompressed"), true);
		return RunLocal(logger, testRootDir, config, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto file = VisibilityPath(ToView(wd), TCV("compressed.obj"));
			constexpr u64 contentSize = 1234;
			{
				CompressedFileHeader header(CasKeyZero);
				u8 payload[16] = {};
				FileAccessor writer(logger, file.data);
				CHECK_TRUE(writer.CreateWrite());
				CHECK_TRUE(writer.Write(&header, sizeof(header), 0));
				CHECK_TRUE(writer.Write(&contentSize, sizeof(contentSize), sizeof(header)));
				CHECK_TRUE(writer.Write(payload, sizeof(payload), sizeof(header) + sizeof(contentSize)));
				CHECK_TRUE(writer.Close());
			}
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			CHECK_TRUE(session.PopulateOverlayFiles(overlay, file));
			MemoryBlock memory(TC("CompressedOverlayReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
			reader.InitOverlay(overlay.memory, overlay.size);
			DirTableOffset offset;
			CHECK_TRUE(reader.EntryExists(file, false, &offset) == DirectoryTable::Exists_Yes);
			DirectoryTable::EntryInformation entry;
			reader.GetEntryInformation(entry, offset);
			CHECK_TRUEF(entry.size == contentSize, TC("Overlay reported size %llu, expected content size %llu"), entry.size, contentSize);
			return true;
		});
		#else
		return true;
		#endif
	}

	UBA_TEST(DirectoryVisibility, OverlayResetReleasesLookupMemory)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			// A reused process tears down and rebuilds its overlay once per job. The lookup it inherits from the snapshot lives
			// in a fixed-size arena that never reclaims memory, so nothing added after the snapshot may land there or a
			// long-lived process eventually runs out.
			auto dir = VisibilityPath(ToView(wd), TCV("mixed"));
			auto shadowed = VisibilityPath(dir, TCV("shadowed.txt"));
			auto sibling = VisibilityPath(dir, TCV("sibling.txt"));
			auto added = VisibilityPath(dir, TCV("added.txt"));
			auto onlyOverlay = VisibilityPath(ToView(wd), TCV("hidden/only-overlay/out.txt"));
			CHECK_TRUE(VisibilityCreateFile(logger, dir, TCV("shadowed.txt"), TCV("disk")));
			CHECK_TRUE(VisibilityCreateFile(logger, dir, TCV("sibling.txt"), TCV("disk")));
			session.WriteDirectoryEntries(VisibilityKey(dir), dir);
			auto getFileInformation = [](FileInformation& out, StringKey, StringView) // Supply metadata directly: this tests lookup lifetime, while PopulateOverlayFiles uses disk metadata on POSIX.
			{
				out.size = 7;
				out.attributes = DefaultAttributes();
				return true;
			};

			DirTableSnapshot snapshot;
			CHECK_TRUE(CreateDirectoryTableSnapshot(snapshot, 16 * 1024 * 1024, nullptr, 0, session.GetDirectoryTableMemory(), session.GetDirectoryTableSize(nullptr).main, nullptr, 0, TC("OverlayResetSnapshot"), logger));
			auto freeSnapshot = MakeGuard([&]()
			{
				FileMapping_Unmap(logger, snapshot.mappedMemory, snapshot.mappedSize, TC("OverlayResetSnapshot"), false);
				FileMapping_Close(logger, snapshot.handle, TC("OverlayResetSnapshot"));
			});
			auto& reader = *(DirectoryTable*)snapshot.mappedMemory;
			u64 arenaSize = reader.m_memoryBlock.writtenSize;

			auto sizeOf = [&](const StringBufferBase& path, u64& outSize)
			{
				DirTableOffset offset;
				if (reader.EntryExists(path, false, &offset) != DirectoryTable::Exists_Yes)
					return false;
				DirectoryTable::EntryInformation info;
				reader.GetEntryInformation(info, offset);
				outSize = info.size;
				return true;
			};
			u64 diskSize = 0;
			CHECK_TRUE(sizeOf(shadowed, diskSize));

			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });

			for (u32 cycle = 0; cycle != 8; ++cycle)
			{
				{
					OverlayEditScope scope(overlay);
					session.ResetOverlay(overlay, nullptr, 0);
				}
				for (auto file : { ToView(shadowed), ToView(added), ToView(onlyOverlay) })
					CHECK_TRUE(session.PopulateOverlayFile(overlay, file, getFileInformation));
				reader.InitOverlay(overlay.memory, overlay.size);

				u64 size = 0;
				CHECK_TRUE(sizeOf(shadowed, size) && size == 7);
				CHECK_TRUE(sizeOf(added, size) && size == 7);
				CHECK_TRUE(sizeOf(onlyOverlay, size) && size == 7);
				CHECK_TRUE(sizeOf(sibling, size) && size == diskSize);

				reader.DeinitOverlay();

				CHECK_TRUE(sizeOf(shadowed, size) && size == diskSize);
				CHECK_TRUE(reader.EntryExists(added) == DirectoryTable::Exists_No);
				CHECK_TRUE(reader.EntryExists(onlyOverlay) != DirectoryTable::Exists_Yes);
				CHECK_TRUE(sizeOf(sibling, size) && size == diskSize);

				CHECK_TRUE(reader.m_memoryBlock.writtenSize == arenaSize);
			}
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, FixedOverlayCapacity)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			constexpr u32 capacity = 16 * 1024;
			Vector<u8> data(capacity + 64, 0xcd); // Detect writes past the fixed buffer.
			DirectoryTableOverlay overlay;
			overlay.memory = data.data();
			overlay.committed = capacity;
			session.m_logger.isMuted = true; // Overflow is expected.
			auto unmute = MakeGuard([&]() { session.m_logger.isMuted = false; });
			CHECK_TRUE(session.EnsureOverlayMemory(overlay, capacity));
			CHECK_TRUE(!session.EnsureOverlayMemory(overlay, capacity + 1));
			u32 count = 0;
			for (; count != 1024; ++count)
			{
				auto dir = VisibilityPath(ToView(wd), TCV("hidden/"));
				dir.AppendValue(count);
				u32 before = overlay.size;
				if (!session.PopulateOverlayDirs(overlay, dir))
				{
					// The parent entry may fit even when the child's own record does not.
					CHECK_TRUE(overlay.size >= before && overlay.size <= capacity);
					break;
				}
			}
			CHECK_TRUE(count > 0 && count < 1024);
			CHECK_TRUE(overlay.size <= capacity);
			CHECK_TRUE(overlay.committed == capacity);
			CHECK_TRUE(overlay.memory == data.data());
			for (u32 i = capacity; i != data.size(); ++i)
				CHECK_TRUE(data[i] == 0xcd);
			MemoryBlock memory(TC("LargeOverlayReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, 0);
			reader.InitOverlay(overlay.memory, overlay.size);
			for (u32 i = 0; i != count; ++i)
			{
				auto dir = VisibilityPath(ToView(wd), TCV("hidden/"));
				dir.AppendValue(i);
				CHECK_TRUE(reader.EntryExists(dir) == DirectoryTable::Exists_Yes);
			}
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, DirectoryAttributesWithoutDisk)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			CHECK_TRUE(session.RefreshDirectory(wd, true));
			auto dir = VisibilityPath(ToView(wd), TCV("virtual-dir"));
			auto file = VisibilityPath(ToView(wd), TCV("after-dir.txt"));
			CHECK_TRUE(session.RegisterCreateFileForWrite({}, dir, 0, 0, DefaultDirAttributes(), false, false));
			CHECK_TRUE(session.RegisterCreateFileForWrite({}, file, 123, 456, DefaultAttributes(), false, false));
			MemoryBlock memory(TC("DirectoryAttributesReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
			DirTableOffset offset;
			CHECK_TRUE(reader.EntryExists(dir, false, &offset) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(IsDirectory(reader.GetAttributes(offset)));
			CHECK_TRUE(reader.EntryExists(file, false, &offset) == DirectoryTable::Exists_Yes);
			DirectoryTable::EntryInformation entry;
			reader.GetEntryInformation(entry, offset);
			CHECK_TRUE(entry.size == 123 && entry.lastWrite == 456);
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, BoundedOverlayInput)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto dir = VisibilityPath(ToView(wd), TCV("hidden/bounded"));
			// End the view exactly at an inaccessible page: even looking for a terminator is a bug.
			constexpr u32 pageSize = 4096;
			#if PLATFORM_WINDOWS
			u8* pages = (u8*)VirtualAlloc(nullptr, 2 * pageSize, MEM_RESERVE, PAGE_NOACCESS);
			CHECK_TRUE(pages);
			auto free = MakeGuard([&]() { VirtualFree(pages, 0, MEM_RELEASE); });
			CHECK_TRUE(VirtualAlloc(pages, pageSize, MEM_COMMIT, PAGE_READWRITE));
			#else
			u8* pages = (u8*)mmap(nullptr, 2 * pageSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
			CHECK_TRUE(pages != MAP_FAILED);
			auto free = MakeGuard([&]() { munmap(pages, 2 * pageSize); });
			CHECK_TRUE(mprotect(pages, pageSize, PROT_READ | PROT_WRITE) == 0);
			#endif
			tchar* input = (tchar*)(pages + pageSize) - dir.count;
			memcpy(input, dir.data, dir.count * sizeof(tchar));
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, StringView(input, dir.count)));
			CHECK_TRUE(overlay.lookup.find(VisibilityKey(dir)) != overlay.lookup.end());
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, InvalidOverlayPaths)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar*, const RunProcessFunction&, uintptr_t)
		{
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); session.m_logger.isMuted = false; });
			session.m_logger.isMuted = true; // These failures are expected.
			CHECK_TRUE(!session.PopulateOverlayDirs(overlay, TCV("relative/path")));
			CHECK_TRUE(!session.PopulateOverlayDirs(overlay, TCV(".")));
			if constexpr (IsWindows)
			{
				CHECK_TRUE(!session.PopulateOverlayDirs(overlay, TCV("C:")));
				CHECK_TRUE(!session.PopulateOverlayDirs(overlay, TCV("C:relative")));
			}
			TString tooLong(4096, 'x');
			tooLong[0] = '/';
			CHECK_TRUE(!session.PopulateOverlayDirs(overlay, tooLong));
			CHECK_TRUE(overlay.size == 0);
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, RootOverlay)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			StringBuffer<> root;
			if constexpr (IsWindows)
				root.Append(wd, 3);
			else
				root.Append('/');
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, root));
			MemoryBlock memory(TC("RootOverlayReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, 0);
			reader.InitOverlay(overlay.memory, overlay.size);
			DirTableOffset offset;
			CHECK_TRUE(reader.EntryExists(root, true, &offset) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(IsDirectory(reader.GetAttributes(offset)));
			return true;
		});
	}

	UBA_TEST(DirectoryVisibility, OverlayMutation)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t)
		{
			auto dir = VisibilityPath(ToView(wd), TCV("hidden/mutable"));
			auto file = VisibilityPath(dir, TCV("created.txt"));
			DirectoryTableOverlay overlay;
			session.CreateOverlay(overlay);
			auto guard = MakeGuard([&]() { session.DestroyOverlay(overlay); });
			CHECK_TRUE(session.PopulateOverlayDirs(overlay, dir));
			{
				OverlayEditScope scope(overlay);
				CHECK_TRUE(session.RegisterOverlayCreateOrWrite(scope, {}, file, 7, 1, DefaultAttributes()));
			}
			MemoryBlock memory(TC("OverlayMutationReader"));
			DirectoryTable reader(memory);
			reader.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
			reader.InitOverlay(overlay.memory, overlay.size);
			CHECK_TRUE(reader.EntryExists(file) == DirectoryTable::Exists_Yes);
			{
				OverlayEditScope scope(overlay);
				CHECK_TRUE(session.RegisterOverlayDelete(scope, {}, file));
				CHECK_TRUE(session.RegisterOverlayDelete(scope, {}, dir));
			}
			reader.ParseDirectoryTable(session.GetDirectoryTableSize(&overlay));
			DirTableOffset offset;
			CHECK_TRUE(reader.EntryExists(dir, false, &offset) == DirectoryTable::Exists_Yes);
			CHECK_TRUE(reader.GetAttributes(offset) == 0); // The explicit deletion must beat the directory-only entry.
			return true;
		});
	}

	static bool VisibilityProcesses(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& runProcess, uintptr_t)
	{
		auto hidden = VisibilityPath(ToView(wd), TCV("hidden"));
		auto leaf = VisibilityPath(hidden, TCV("leaf"));
		auto cold = VisibilityPath(ToView(wd), TCV("cold"));
		auto synthetic = VisibilityPath(cold, TCV("synthetic"));
		auto coldWrite = VisibilityPath(ToView(wd), TCV("cold-write"));
		auto writeOverlay = VisibilityPath(coldWrite, TCV("synthetic"));
		CHECK_TRUE(VisibilityCreateFile(logger, coldWrite, TCV("sibling.txt"), TCV("sibling")));
		CHECK_TRUE(VisibilityCreateFile(logger, cold, TCV("sibling.txt"), TCV("sibling")));
		CHECK_TRUE(VisibilityCreateFile(logger, hidden, TCV("old.txt"), TCV("old")));
		CHECK_TRUE(VisibilityCreateFile(logger, ToView(wd), TCV("visible.txt"), TCV("visible")));
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("notexists=hidden notexists=hidden/old.txt isfile=visible.txt")));
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("isdir=hidden/leaf listdir=hidden/leaf,0 notexists=hidden notexists=hidden/old.txt isfile=visible.txt spawn=isdir=hidden/leaf;notexists=hidden"), leaf.data));
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("notexists=hidden/leaf notexists=hidden isfile=visible.txt")));
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("isdir=hidden mkdir=hidden/new write=hidden/new/a,output copy=visible.txt,hidden/copied rename=hidden/new/a,hidden/new/b unlink=hidden/copied mkdir=hidden/removed rmdir=hidden/removed"), hidden.data));
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("notexists=hidden notexists=hidden/new notexists=hidden/new/b isfile=visible.txt")));
		// Outputs must still reach disk even though subsequent processes cannot see them.
		CHECK_TRUE(FileExists(logger, hidden, TCV("new/b")));
		MemoryBlock memory(TC("ProcessVisibilityReader"));
		DirectoryTable reader(memory);
		reader.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
		CHECK_TRUE(reader.EntryExists(hidden) == DirectoryTable::Exists_No);
		// A real sibling under a cold parent still needs its normal host lookup.
		CHECK_TRUE(session.m_directoryTable.m_lookup.find(VisibilityKey(cold)) == session.m_directoryTable.m_lookup.end());
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("listdir=cold,2 isdir=cold/synthetic isfile=cold/sibling.txt notexists=cold/missing"), synthetic.data));
		// Creating a file must also fetch an unqueried real parent's listing.
		CHECK_TRUE(session.m_directoryTable.m_lookup.find(VisibilityKey(coldWrite)) == session.m_directoryTable.m_lookup.end());
		CHECK_TRUE(VisibilityRunProcess(logger, wd, runProcess, TC("write=cold-write/new.txt,new listdir=cold-write,3 isfile=cold-write/sibling.txt"), writeOverlay.data));
		return true;
	}

	UBA_TEST(DirectoryVisibility, ProcessesLocal)
	{
		return RunVisibilitySession(logger, testRootDir, VisibilityProcesses);
	}

	UBA_TEST(DirectoryVisibility, ProcessesRemote)
	{
		return RunVisibilitySession(logger, testRootDir, VisibilityProcesses, true);
	}

	static bool VisibilityReuse(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t remote, bool rejectSecond = false)
	{
		SchedulerCreateInfo schedulerInfo(session);
		schedulerInfo.enableProcessReuse = true;
		schedulerInfo.maxLocalProcessors = remote ? 0 : 1;
		Scheduler scheduler(schedulerInfo);
		if (rejectSecond)
			session.m_logger.isMuted = true;
		auto unmute = MakeGuard([&]() { session.m_logger.isMuted = false; });
		Event done(EventResetType_Manual);
		Atomic<u32> finished = 0;
		Atomic<bool> failed = false;
		scheduler.SetProcessFinishedCallback([&](u32, const ProcessHandle& process)
		{
			if (process.GetExitCode())
			{
				failed = true;
				if (!rejectSecond)
				{
					logger.Error(TC("Overlay reuse action exited with %u"), process.GetExitCode());
					for (auto& line : process.GetLogLines())
						logger.Error(line.text.c_str());
				}
			}
			if (++finished == 3 || (failed && !rejectSecond))
				done.Set();
		});
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		auto first = VisibilityPath(ToView(wd), TCV("hidden/first"));
		auto second = VisibilityPath(ToView(wd), TCV("hidden/second"));
		ProcessStartInfo info;
		info.application = app.data;
		info.workingDir = wd;
		info.processReuseKey = 1;
		const tchar* args[] = {
			TC("-visibilityReuse=0;isdir=hidden/first;notexists=hidden/second"),
			TC("-visibilityReuse=1;isdir=hidden/second;notexists=hidden/first"),
			TC("-visibilityReuse=2;notexists=hidden/first;notexists=hidden/second")
		};
		// Exercise multiple entries within the 16 KB limit on both initial dispatch and reuse.
		TString firstDirs(first.data), secondDirs(second.data);
		for (u32 i = 0; i != 128; ++i)
		{
			auto dir = VisibilityPath(ToView(wd), TCV("hidden/bulk/"));
			dir.AppendValue(i);
			firstDirs.append(TC(";")).append(dir.data);
			secondDirs.append(TC(";")).append(dir.data);
		}
		const tchar* dirs[] = { firstDirs.c_str(), secondDirs.c_str(), TC("") };
		if (rejectSecond)
			dirs[1] = TC("relative/path");
		u32 previous = 0;
		for (u32 i = 0; i != 3; ++i)
		{
			info.arguments = args[i];
			info.overlayDirs = dirs[i];
			EnqueueProcessInfo enqueue(info);
			enqueue.canExecuteRemotely = remote != 0;
			enqueue.dependencies = i ? &previous : nullptr;
			enqueue.dependencyCount = i ? 1 : 0;
			previous = scheduler.EnqueueProcess(enqueue);
		}
		scheduler.Start();
		if (!done.IsSet(30'000) || (failed && !rejectSecond))
		{
			scheduler.Cancel();
			return logger.Error(TC("Overlay reuse failed after %u actions"), u32(finished));
		}
		u32 succeededCount, failedCount, skippedCount;
		scheduler.GetResults(succeededCount, failedCount, skippedCount);
		scheduler.Stop();
		CHECK_TRUE(finished == 3);
		if (rejectSecond)
		{
			CHECK_TRUEF(succeededCount == 1 && failedCount == 1 && skippedCount == 1, TC("Rejected reuse results: succeeded=%u failed=%u skipped=%u"), succeededCount, failedCount, skippedCount);
		}
		return true;
	}

	UBA_TEST(DirectoryVisibility, ReuseLocal)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityReuse(logger, session, wd, run, 0);
		});
	}

	UBA_TEST(DirectoryVisibility, ReuseRemote)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityReuse(logger, session, wd, run, 1);
		}, true);
	}

	UBA_TEST(DirectoryVisibility, RejectedReuseLocal)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityReuse(logger, session, wd, run, 0, true);
		});
	}

	UBA_TEST(DirectoryVisibility, RejectedReuseRemote)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityReuse(logger, session, wd, run, 1, true);
		}, true);
	}

	static bool VisibilityRejectedProcess(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, bool oversized)
	{
		TString dirs = TC("relative/path");
		if (oversized)
		{
			dirs.clear();
			for (u32 i = 0; i != 1024; ++i)
			{
				auto dir = VisibilityPath(ToView(wd), TCV("hidden/"));
				dir.AppendValue(i);
				dirs.append(dir.data).append(TC(";"));
			}
		}
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		ProcessStartInfo info;
		info.application = app.data;
		info.workingDir = wd;
		info.arguments = TC("write=unexpected.txt,ran");
		info.overlayDirs = dirs.c_str();
		session.m_logger.isMuted = true;
		auto unmute = MakeGuard([&]() { session.m_logger.isMuted = false; });
		ProcessHandle process = run(info);
		if (process.IsValid()) // Local validation can reject before a handle is returned.
		{
			CHECK_TRUE(process.WaitForExit(30'000));
			CHECK_TRUE(process.GetExitCode() != 0);
		}
		CHECK_TRUE(!FileExists(logger, ToView(wd), TCV("unexpected.txt")));
		return true;
	}

	UBA_TEST(DirectoryVisibility, InvalidProcessLocal)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityRejectedProcess(logger, session, wd, run, false);
		});
	}

	UBA_TEST(DirectoryVisibility, InvalidProcessRemote)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityRejectedProcess(logger, session, wd, run, false);
		}, true);
	}

	UBA_TEST(DirectoryVisibility, OversizedProcessRemote)
	{
		return RunVisibilitySession(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
		{
			return VisibilityRejectedProcess(logger, session, wd, run, true);
		}, true);
	}
}
