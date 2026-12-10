// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaWineFileSystem.h"

#if PLATFORM_WINDOWS

#include "UbaDirectoryIterator.h"
#include "UbaEnvironment.h"
#include "UbaFileMapping.h"
#include "UbaLogger.h"
#include "UbaProcessStats.h"
#include "UbaUnorderedMap.h"

namespace uba
{
	struct WineFsFunctions // FileSystem_* exports of UbaWine.dll.so
	{
		u32 (WINAPI* stat)(const wchar_t* path, u32 pathLen, u32 flags, WineFsStat* out) = nullptr;
		u32 (WINAPI* openDir)(const wchar_t* path, u32 pathLen, u64* outDir, WineFsStat* outDirStat) = nullptr;
		u32 (WINAPI* readDir)(u64 dir, u8* buffer, u32 capacity, u32* outUsed) = nullptr;
		void (WINAPI* closeDir)(u64 dir) = nullptr;
		u32 (WINAPI* createFile)(const wchar_t* path, u32 pathLen, u32 desiredAccess, u32 shareMode, u32 createDisposition, u32 flagsAndAttributes, u32 createFlags, int* outFd) = nullptr;
		u32 (WINAPI* read)(int fd, void* buffer, u32 size, u32* outRead) = nullptr;
		u32 (WINAPI* write)(int fd, const void* buffer, u32 size, u32* outWritten) = nullptr;
		u32 (WINAPI* seek)(int fd, u64 position) = nullptr;
		u32 (WINAPI* setEndOfFile)(int fd, u64 size) = nullptr;
		u32 (WINAPI* fstat)(int fd, WineFsStat* out) = nullptr;
		u32 (WINAPI* setLastWriteTime)(int fd, u64 fileTime) = nullptr;
		u32 (WINAPI* close)(int fd) = nullptr;
		u32 (WINAPI* moveFile)(const wchar_t* from, u32 fromLen, const wchar_t* to, u32 toLen) = nullptr;
		u32 (WINAPI* deleteFile)(const wchar_t* path, u32 pathLen) = nullptr;
		u32 (WINAPI* linkUnnamed)(int fd, const wchar_t* path, u32 pathLen) = nullptr;
		u32 (WINAPI* getFallbackReason)() = nullptr;
		bool available = false;
	};

	bool WineFs_InitFileMapping(WineFsFunctions& f);

	WineFsFunctions& WineFs_GetFunctions()
	{
		static WineFsFunctions functions = []()
			{
				WineFsFunctions f;
				if (!IsRunningWine())
					return f;
				auto module = (HMODULE)GetUbaWineModule();
				if (!module)
					return f;
				auto init = (u32 (WINAPI*)())(void*)GetProcAddress(module, "FileSystem_Init");
				if (!init || init() != WineFsVersion) // Older UbaWine.dll.so
					return f;
				#define UBA_WINEFS_GET(member, name) f.member = (decltype(f.member))(void*)GetProcAddress(module, "FileSystem_" name); if (!f.member) return f;
				UBA_WINEFS_GET(stat, "Stat")
				UBA_WINEFS_GET(openDir, "OpenDir")
				UBA_WINEFS_GET(readDir, "ReadDir")
				UBA_WINEFS_GET(closeDir, "CloseDir")
				UBA_WINEFS_GET(createFile, "CreateFile")
				UBA_WINEFS_GET(read, "Read")
				UBA_WINEFS_GET(write, "Write")
				UBA_WINEFS_GET(seek, "Seek")
				UBA_WINEFS_GET(setEndOfFile, "SetEndOfFile")
				UBA_WINEFS_GET(fstat, "FStat")
				UBA_WINEFS_GET(setLastWriteTime, "SetLastWriteTime")
				UBA_WINEFS_GET(close, "Close")
				UBA_WINEFS_GET(moveFile, "MoveFile")
				UBA_WINEFS_GET(deleteFile, "DeleteFile")
				UBA_WINEFS_GET(linkUnnamed, "LinkUnnamed")
				UBA_WINEFS_GET(getFallbackReason, "GetFallbackReason")
				#undef UBA_WINEFS_GET
				f.available = true;
				return f;
			}();
		static bool fileMappingInitialized = functions.available && WineFs_InitFileMapping(functions); (void)fileMappingInitialized;
		return functions;
	}

	bool WineFs_IsEnabledInEnvironment()
	{
		static bool enabled = []()
			{
				wchar_t value[8];
				DWORD len = GetEnvironmentVariableW(L"UBA_WINE_DIRECT_FS", value, sizeof_array(value));
				return len == 1 && value[0] == '1';
			}();
		return enabled;
	}

	// Views of wine fd mappings are linux mmaps that wine knows nothing about, FileMapping_Unmap needs to know which ones they are
	Futex g_wineFsMappedViewsLock;
	UnorderedMap<const void*, u64> g_wineFsMappedViews;
	Atomic<u32> g_wineFsMappedViewCount;

	// Called once from WineFs_GetFunctions, before any caller can see functions.available
	bool WineFs_InitFileMapping(WineFsFunctions& f)
	{
		static WineFsFunctions& functions = f; // The static in WineFs_GetFunctions
		static FileMappingBackend backend; // Linux FileMapping_* in UbaWine.dll.so. Wine fds are plain linux fds there
		LoggerWithWriter logger(g_nullLogWriter);
		if (!FileMapping_GetWineBackend(backend, logger, (HMODULE)GetUbaWineModule()))
		{
			f.available = false;
			return false;
		}
		g_wineFdMapping.backend = &backend;
		g_wineFdMapping.map = [](Logger& logger, int fd, u32 desiredAccess, u64 offset, u64 size) -> u8*
			{
				if (!size) // Same as MapViewOfFile, the rest of the file
				{
					WineFsStat stat;
					if (u32 error = functions.fstat(fd, &stat))
					{
						SetLastError(error);
						return nullptr;
					}
					size = stat.size > offset ? stat.size - offset : 0; // Zero fails in mmap, like MapViewOfFile past the end
				}
				FileMappingHandle h(~0ull); // Caller owned fd, same as a handle from the linux FileMapping_CreateFromFile
				h.shmFd = fd;
				u32 access = FILE_MAP_READ | (desiredAccess & FILE_MAP_WRITE); // Views are always readable. FILE_MAP_COPY has no meaning here
				u8* address = backend.Map(logger, h, access, offset, size, false);
				if (!address)
					return nullptr; // Last error is set by the wine dll
				SCOPED_FUTEX(g_wineFsMappedViewsLock, lock);
				g_wineFsMappedViews[address] = size;
				++g_wineFsMappedViewCount;
				return address;
			};
		g_wineFdMapping.tryUnmap = [](Logger& logger, const void* address, u64 size)
			{
				if (!g_wineFsMappedViewCount)
					return false;
				SCOPED_FUTEX(g_wineFsMappedViewsLock, lock);
				auto findIt = g_wineFsMappedViews.find(address);
				if (findIt == g_wineFsMappedViews.end())
					return false;
				size = findIt->second;
				g_wineFsMappedViews.erase(findIt);
				--g_wineFsMappedViewCount;
				lock.Leave();
				backend.Unmap(logger, address, size, TC("WineFdMapping"), false);
				return true;
			};
		return true;
	}

	Atomic<int> g_wineFsEnabledOverride = -1;
	WineFsStats g_wineFsStats;
	thread_local u32 t_wineFsNoStatsScopeCount;

	constexpr u32 WineFsMaxFallbackExamples = 3;
	Futex g_wineFsFallbackExamplesLock;
	Vector<TString> g_wineFsFallbackExamples[WineFsOp_Count][WineFsFallback_Count];

	const tchar* const g_wineFsOpNames[] = { TC("Stat"), TC("TraverseDir"), TC("OpenRead"), TC("OpenWrite"), TC("FileAccessorWrite"), TC("LinkUnnamed"), TC("Move"), TC("Delete") };
	static_assert(sizeof_array(g_wineFsOpNames) == WineFsOp_Count);
	const tchar* const g_wineFsReasonNames[] = { TC("Unknown"), TC("PathForm"), TC("NotFoundExact"), TC("Symlink"), TC("SpecialFile"), TC("ShareMode"), TC("Flags"), TC("Disposition"), TC("ProtectedTarget"),
		TC("CaseVariant"), TC("MissingParent"), TC("Xattr"), TC("Directory"), TC("Name"), TC("Error"), TC("CrossDevice"), TC("Unnamed"), TC("VolumeSerial") };
	static_assert(sizeof_array(g_wineFsReasonNames) == WineFsFallback_Count);

	Futex g_wineFsVolumeSerialsLock;
	UnorderedMap<u64, u32> g_wineFsVolumeSerials; // (drive letter, device) -> volume serial as wine reports it

	// Not found answers are given directly, with the same error as wine
	u32 WineFs_SetNotFoundError(u32 res)
	{
		if (res == WineFsResult_FileNotFound)
			SetLastError(ERROR_FILE_NOT_FOUND);
		else if (res == WineFsResult_PathNotFound)
			SetLastError(ERROR_PATH_NOT_FOUND);
		return res;
	}

	u64 WineFs_GetVolumeSerialKey(StringView fileName, u64 device)
	{
		if (fileName.count >= 4 && fileName.data[0] == '\\' && fileName.data[2] == '?') // \\?\ and \??\ prefixes
			fileName = fileName.Skip(4);
		u64 letter = fileName.count ? u64(ToLower(fileName.data[0])) : 0;
		return (letter << 56) ^ device;
	}

	bool WineFs_IsEnabled()
	{
		int enabledOverride = g_wineFsEnabledOverride;
		bool enabled = enabledOverride == -1 ? WineFs_IsEnabledInEnvironment() : enabledOverride == 1;
		return enabled && WineFs_GetFunctions().available;
	}

	void WineFs_SetEnabled(bool enabled)
	{
		g_wineFsEnabledOverride = enabled ? 1 : 0;
	}

	void WineFs_ClearEnabledOverride()
	{
		g_wineFsEnabledOverride = -1;
	}

	WineFsStats& WineFs_GetStats()
	{
		return g_wineFsStats;
	}

	WineFsNoStatsScope::WineFsNoStatsScope() { ++t_wineFsNoStatsScopeCount; }
	WineFsNoStatsScope::~WineFsNoStatsScope() { --t_wineFsNoStatsScopeCount; }

	u32 WineFs_GetFallbackReason()
	{
		return WineFs_GetFunctions().getFallbackReason();
	}

	void WineFs_RecordDirect(WineFsOp op)
	{
		if (t_wineFsNoStatsScopeCount)
			return;
		++g_wineFsStats.direct;
		++g_wineFsStats.opDirect[op];
	}

	void WineFs_RecordFallback(WineFsOp op, u32 reason, StringView fileName)
	{
		if (t_wineFsNoStatsScopeCount)
			return;
		if (reason >= WineFsFallback_Count)
			reason = WineFsFallback_None;
		++g_wineFsStats.fallback;
		if (++g_wineFsStats.opFallback[op][reason] > WineFsMaxFallbackExamples)
			return;
		SCOPED_FUTEX(g_wineFsFallbackExamplesLock, lock);
		auto& examples = g_wineFsFallbackExamples[op][reason];
		if (examples.size() < WineFsMaxFallbackExamples)
			examples.push_back(fileName.ToString());
	}

	void WineFs_PrintSummary(Logger& logger)
	{
		if (!g_wineFsStats.direct && !g_wineFsStats.fallback)
			return;
		logger.Info(TC("  ------- Wine direct file system -------"));
		logger.Info(TC("  Operation               Direct      Wine"));
		for (u32 op = 0; op != WineFsOp_Count; ++op)
		{
			u64 fallback = 0;
			for (u32 reason = 0; reason != WineFsFallback_Count; ++reason)
				fallback += g_wineFsStats.opFallback[op][reason];
			u64 direct = g_wineFsStats.opDirect[op];
			if (!direct && !fallback)
				continue;
			logger.Info(TC("  %-18s %11llu %9llu"), g_wineFsOpNames[op], direct, fallback);
			for (u32 reason = 0; reason != WineFsFallback_Count; ++reason)
			{
				u64 count = g_wineFsStats.opFallback[op][reason];
				if (!count)
					continue;
				logger.Info(TC("     %-25s %9llu"), g_wineFsReasonNames[reason], count);
				SCOPED_FUTEX(g_wineFsFallbackExamplesLock, lock);
				for (auto& example : g_wineFsFallbackExamples[op][reason])
					logger.Info(TC("        %s"), example.c_str());
			}
		}
		logger.Info(TC(""));
	}

	u32 WineFs_Stat(StringView fileName, WineFsStat& out, u32 flags)
	{
		if (!WineFs_IsEnabled())
			return WineFsResult_Fallback;
		u32 res = WineFs_GetFunctions().stat(fileName.data, fileName.count, flags, &out);
		if (res == WineFsResult_Fallback)
		{
			WineFs_RecordFallback(WineFsOp_Stat, WineFs_GetFallbackReason(), fileName);
			return res;
		}
		WineFs_RecordDirect(WineFsOp_Stat);
		return WineFs_SetNotFoundError(res);
	}

	bool WineFs_GetVolumeSerial(u32& out, StringView fileName, const WineFsStat& stat)
	{
		u64 key = WineFs_GetVolumeSerialKey(fileName, stat.device);
		{
			SCOPED_FUTEX_READ(g_wineFsVolumeSerialsLock, lock);
			auto findIt = g_wineFsVolumeSerials.find(key);
			if (findIt != g_wineFsVolumeSerials.end())
			{
				out = findIt->second;
				return true;
			}
		}

		// Wine takes the serial from mountmgr, not the device, so ask wine once per device
		StringBuffer<> path(fileName);
		HANDLE handle = ::CreateFileW(path.data, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
		if (handle == INVALID_HANDLE_VALUE)
			return false;
		BY_HANDLE_FILE_INFORMATION info;
		bool success = ::GetFileInformationByHandle(handle, &info);
		::CloseHandle(handle);
		if (!success)
			return false;

		SCOPED_FUTEX(g_wineFsVolumeSerialsLock, lock);
		g_wineFsVolumeSerials[key] = info.dwVolumeSerialNumber;
		out = info.dwVolumeSerialNumber;
		return true;
	}

	u32 WineFs_CreateFile(FileHandle& outHandle, StringView fileName, u32 desiredAccess, u32 shareMode, u32 createDisposition, u32 flagsAndAttributes, u32 createFlags)
	{
		if (!WineFs_IsEnabled())
			return WineFsResult_Fallback;
		int fd;
		WineFsOp op = (desiredAccess & GENERIC_WRITE) ? WineFsOp_OpenWrite : WineFsOp_OpenRead;
		u32 res = WineFs_GetFunctions().createFile(fileName.data, fileName.count, desiredAccess, shareMode, createDisposition, flagsAndAttributes, createFlags, &fd);
		if (res == WineFsResult_Fallback)
		{
			WineFs_RecordFallback(op, WineFs_GetFallbackReason(), fileName);
			return res;
		}
		WineFs_RecordDirect(op);
		if (res == WineFsResult_Success)
			outHandle = FromWineFd(fd);
		return WineFs_SetNotFoundError(res);
	}

	u32 WineFs_Read(FileHandle handle, void* buffer, u32 size, u32& outRead)
	{
		return WineFs_GetFunctions().read(AsWineFd(handle), buffer, size, &outRead);
	}

	u32 WineFs_Write(FileHandle handle, const void* buffer, u32 size, u32& outWritten)
	{
		return WineFs_GetFunctions().write(AsWineFd(handle), buffer, size, &outWritten);
	}

	u32 WineFs_Seek(FileHandle handle, u64 position)
	{
		return WineFs_GetFunctions().seek(AsWineFd(handle), position);
	}

	u32 WineFs_SetEndOfFile(FileHandle handle, u64 size)
	{
		return WineFs_GetFunctions().setEndOfFile(AsWineFd(handle), size);
	}

	u32 WineFs_FStat(FileHandle handle, WineFsStat& out)
	{
		return WineFs_GetFunctions().fstat(AsWineFd(handle), &out);
	}

	u32 WineFs_SetLastWriteTime(FileHandle handle, u64 fileTime)
	{
		return WineFs_GetFunctions().setLastWriteTime(AsWineFd(handle), fileTime);
	}

	u32 WineFs_Close(FileHandle handle)
	{
		return WineFs_GetFunctions().close(AsWineFd(handle));
	}

	u32 WineFs_LinkUnnamed(FileHandle handle, StringView fileName)
	{
		u32 res = WineFs_GetFunctions().linkUnnamed(AsWineFd(handle), fileName.data, fileName.count);
		if (res == WineFsResult_Fallback)
		{
			WineFs_RecordFallback(WineFsOp_LinkUnnamed, WineFs_GetFallbackReason(), fileName);
			return WineFsLinkFallback;
		}
		WineFs_RecordDirect(WineFsOp_LinkUnnamed);
		return res;
	}

	bool WineFs_MoveFile(StringView from, StringView to)
	{
		if (!WineFs_IsEnabled())
			return false;
		if (WineFs_GetFunctions().moveFile(from.data, from.count, to.data, to.count) != WineFsResult_Success)
		{
			WineFs_RecordFallback(WineFsOp_Move, WineFs_GetFallbackReason(), to);
			return false;
		}
		WineFs_RecordDirect(WineFsOp_Move);
		return true;
	}

	bool WineFs_DeleteFile(StringView fileName)
	{
		if (!WineFs_IsEnabled())
			return false;
		if (WineFs_GetFunctions().deleteFile(fileName.data, fileName.count) != WineFsResult_Success)
		{
			WineFs_RecordFallback(WineFsOp_Delete, WineFs_GetFallbackReason(), fileName);
			return false;
		}
		WineFs_RecordDirect(WineFsOp_Delete);
		return true;
	}

	bool WineFs_TraverseDir(Logger& logger, StringView dirPath, const IteratorFunc& iteratorFunc, bool errorOnNotFound, const DirectoryInfoFunc& infoFunc, bool& outResult)
	{
		if (!WineFs_IsEnabled())
			return false;

		Timer timer(0, 1);
		auto mg = MakeGuard([&]() { KernelStats::GetCurrent().traverseDir += timer; });
		u64 startTime = GetTime();

		auto& functions = WineFs_GetFunctions();
		u64 dir;
		WineFsStat dirStat;
		u32 openRes = functions.openDir(dirPath.data, dirPath.count, &dir, &dirStat);
		if (openRes == WineFsResult_FileNotFound || openRes == WineFsResult_PathNotFound) // Same as the regular path for missing directories
		{
			WineFs_RecordDirect(WineFsOp_TraverseDir);
			outResult = !errorOnNotFound;
			return true;
		}
		if (openRes != WineFsResult_Success)
		{
			WineFs_RecordFallback(WineFsOp_TraverseDir, WineFs_GetFallbackReason(), dirPath);
			return false;
		}

		// Read everything before calling out so the regular path can still be used if an entry can't be handled
		Vector<u8> entries;
		u32 used = 0;
		bool success = true;
		while (true)
		{
			constexpr u32 ChunkSize = 64*1024;
			entries.resize(used + ChunkSize);
			u32 chunkUsed = 0;
			u32 res = functions.readDir(dir, entries.data() + used, ChunkSize, &chunkUsed);
			used += chunkUsed;
			if (res == WineFsResult_End)
				break;
			if (res != WineFsResult_Success)
			{
				success = false;
				break;
			}
		}
		u32 fallbackReason = success ? WineFsFallback_VolumeSerial : WineFs_GetFallbackReason();
		functions.closeDir(dir);

		u32 volumeSerial;
		if (!success || !WineFs_GetVolumeSerial(volumeSerial, dirPath, dirStat))
		{
			WineFs_RecordFallback(WineFsOp_TraverseDir, fallbackReason, dirPath);
			return false;
		}
		WineFs_RecordDirect(WineFsOp_TraverseDir);

		timer.time += GetTime() - startTime;

		if (infoFunc)
		{
			DirectoryInfo di;
			di.attributes = dirStat.attributes;
			di.volumeSerial = volumeSerial;
			di.id = dirStat.index;
			infoFunc(di);
		}

		for (u32 pos = 0; pos < used;)
		{
			auto& entry = *(WineFsDirEntry*)(entries.data() + pos);
			DirectoryEntry de;
			de.name = (const tchar*)(&entry + 1);
			de.nameLen = entry.nameLen;
			de.lastWritten = entry.lastWriteTime;
			de.attributes = entry.attributes;
			de.volumeSerial = volumeSerial;
			de.id = entry.index;
			de.size = entry.size;
			iteratorFunc(de);
			pos += entry.entrySize;
		}

		(void)logger;
		outResult = true;
		return true;
	}
}

#endif // PLATFORM_WINDOWS
