// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTraceChannel.h"
#include "UbaFile.h"
#include "UbaFileMapping.h"
#include "UbaTrace.h"

#if PLATFORM_WINDOWS
#include <tlhelp32.h>
#include <psapi.h>
#else
#include <sys/file.h>
#endif

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	TraceChannel::TraceChannel(Logger& logger) : m_logger(logger)
	{
	}

#if !UBA_USE_TRACE_CHANNEL_FILE
	static constexpr u32 TraceChannelMagic = 0x32435455; // 'UTC2'
	static constexpr u32 TraceChannelVersion = 1;

	static u64 HashTraceName(const tchar* name)
	{
		u64 hash = 0xcbf29ce484222325ull;
		for (const tchar* it = name; *it; ++it)
		{
			hash ^= u64(*it);
			hash *= 0x100000001b3ull;
		}
		return hash ? hash : 1;
	}

	static u64 GetProcessCreateTime(HANDLE process)
	{
		FILETIME createTime, exitTime, kernelTime, userTime;
		if (!GetProcessTimes(process, &createTime, &exitTime, &kernelTime, &userTime))
			return 0;
		return u64(ToLargeInteger(createTime.dwHighDateTime, createTime.dwLowDateTime).QuadPart);
	}

	static bool IsTraceOwnerAlive(u64 pid, u64 createTime)
	{
		HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, u32(pid));
		if (p == NULL)
			return false;
		auto g = MakeGuard([p]() { CloseHandle(p); });
		if (GetProcessCreateTime(p) != createTime)
			return false;
		// An exited process stays openable (with its original create time) for as long as anyone holds a handle
		// to it, e.g. a parent that has not reaped it yet. Producers that are killed or exit without destroying
		// their session never remove their entry, so without this check it stays listed until that handle closes.
		DWORD exitCode;
		return GetExitCodeProcess(p, &exitCode) && exitCode == STILL_ACTIVE;
	}
#endif

	bool TraceChannel::Init(const tchar* channelName)
	{
	#if UBA_USE_TRACE_CHANNEL_FILE
		StringBuffer<> fileName;

		#if PLATFORM_WINDOWS
		fileName.Append(TCV("d:\\temp\\"));
		#else
		// The channel is how producers and visualizers on one machine find each
		// other, so its location must not depend on the caller's environment.
		// TMPDIR is per process here: soong, UBA's own detoured children and a
		// desktop launcher all differ, which used to leave a visualizer opened
		// from the dock listening on an empty /tmp channel while the build
		// published elsewhere. Only an explicit UBA-specific override moves it.
		const char* channelDir = getenv("UBA_TRACE_CHANNEL_DIR");
		if (!channelDir || channelDir[0] == '\0')
			channelDir = "/tmp";
		fileName.Append(channelDir);
		#endif

		m_channelFile = fileName.EnsureEndsWithSlash().Append(TCV("UbaTrace_")).Append(channelName).ToString();
		m_listenerFile = StringBuffer<>().Append(m_channelFile.c_str()).Append(TCV(".listener")).ToString();

	#else
		m_channelName = channelName;
		StringBuffer<245> channelMutex;
		channelMutex.Append(TCV("Uba")).Append(channelName).Append(TCV("Channel"));

		// Note, section name must be prefixed; the old code used the raw channel name ("Default")
		// which collides with unrelated applications' mappings in the session namespace.
		StringBuffer<256> sectionName;
		sectionName.Append(TCV("UbaTraceChannel_")).Append(channelName);
		m_memHandle = FileMapping_Create(m_logger, PAGE_READWRITE, MemSize, sectionName.data, TC("TraceChannel"));
		if (!m_memHandle.IsValid())
		{
			m_logger.Error(TC("Failed to create file mapping %s for trace channel (%s)"), sectionName.data, LastErrorToText().data);
			return false;
		}

		auto mhg = MakeGuard([&]() { FileMapping_Close(m_logger, m_memHandle, TC("TraceChannel")); m_memHandle = {}; });

		m_mem = FileMapping_Map(m_logger, m_memHandle, FILE_MAP_WRITE, 0, MemSize);
		if (!m_mem)
		{
			m_logger.Error(TC("Failed to map file mapping for uba trace channel"));
			return false;
		}

		auto mg = MakeGuard([&]() { FileMapping_Unmap(m_logger, m_mem, MemSize, channelMutex.data); m_mem = nullptr; });

		channelMutex.Append(channelName).Append(TCV("Mutex"));
		m_mutex = CreateMutexW(false, channelMutex.data);
		if (m_mutex == InvalidMutexHandle)
			return false;

		WaitForSingleObject((HANDLE)m_mutex, INFINITE);
		ChannelHeader& header = GetHeader();
		if (header.magic != TraceChannelMagic)
		{
			memset(m_mem, 0, MemSize);
			header = { TraceChannelMagic, TraceChannelVersion, SlotCount, 0 };
		}
		ReleaseMutex(m_mutex);

		mg.Cancel();
		mhg.Cancel();
	#endif
		return true;
	}

	void TraceChannel::Deinit()
	{
		#if UBA_USE_TRACE_CHANNEL_FILE
		#else
		if (m_mem)
			FileMapping_Unmap(m_logger, m_mem, MemSize, TC("TraceChannel"));
		if (m_memHandle.IsValid())
			FileMapping_Close(m_logger, m_memHandle, TC("TraceChannel"));
		if (m_mutex != InvalidMutexHandle)
			CloseMutex(m_mutex);
		if (m_listenerMutex != InvalidMutexHandle)
			CloseMutex(m_listenerMutex);
		m_mem = nullptr;
		m_memHandle = {};
		m_mutex = InvalidMutexHandle;
		m_listenerMutex = InvalidMutexHandle;
		#endif
	}

	TraceChannel::~TraceChannel()
	{
		Deinit();
	}

#if UBA_USE_TRACE_CHANNEL_FILE
	template<typename Function>
	bool UpdateTraceFile(Logger& logger, StringView channelFile, const tchar* traceName, const tchar* ifMatching, const Function& onPotentialValidTrace)
	{
		u8 writeBuffer[4096];
		BinaryWriter writer(writeBuffer, 0, sizeof(writeBuffer));
		bool modified = false;

#if PLATFORM_WINDOWS
		DWORD currentProcessId = GetCurrentProcessId();
		FILETIME createTime, exitTime, kernelTime, userTime;
		if (!GetProcessTimes(GetCurrentProcess(), &createTime, &exitTime, &kernelTime, &userTime))
			return logger.Error(TC("Failed to get current process process times"));
		u64 currentProcessCreateTime = ToLargeInteger(createTime.dwHighDateTime, createTime.dwLowDateTime).QuadPart;
#else
		pid_t currentProcessId = getpid();
		u64 currentProcessCreateTime = 0;
#endif

		if (*traceName)
		{
			writer.Write7BitEncoded(currentProcessId);
			writer.Write7BitEncoded(currentProcessCreateTime);
			writer.WriteString(traceName);
			modified = true;
		}

		u32 createDisp = CREATE_NEW;
		u32 retryCount = 0;
		while (true)
		{
			FileHandle file = CreateFileW(channelFile.data, GENERIC_READ|GENERIC_WRITE, 0, createDisp, DefaultAttributes());
			if (file == InvalidFileHandle)
			{
				if (createDisp == CREATE_NEW && GetLastError() == ERROR_FILE_EXISTS)
				{
					createDisp = OPEN_EXISTING;
					continue;
				}
				if (retryCount > 10)
					return logger.Warning(TC("Failed to create/open trace channel file %s. No trace will be available (%s)"), channelFile.data, LastErrorToText().data);
				++retryCount;
				Sleep(100);
				continue;
			}
			auto g = MakeGuard([&]() { CloseFile(channelFile.data, file); });

#if !PLATFORM_WINDOWS
			// Windows serializes this read-modify-write through the exclusive share
			// mode and the open retry above. POSIX ignores share modes, so without a
			// lock two producers publishing at once, or a producer and a listener
			// pruning a dead entry, overwrite each other and a live trace vanishes
			// from the channel. The lock is released with the descriptor.
			while (flock(int(u64(file)), LOCK_EX) != 0)
				if (errno != EINTR)
					return logger.Error(TC("Failed to lock trace channel file %s (%s)"), channelFile.data, LastErrorToText().data);
#endif

			u64 fileSize = 0;
			if (!GetFileSizeEx(fileSize, file))
				return logger.Error(TC("Failed to get file size for %s"), channelFile.data);

			u8 readBuffer[4096];
			if (fileSize > sizeof(readBuffer))
				return logger.Error(TC("TraceChannel file %s too big"), channelFile.data);

			if (!ReadFile(logger, channelFile.data, file, readBuffer, fileSize))
				return false;

			BinaryReader reader(readBuffer, 0, fileSize);
			while (reader.GetLeft())
			{
				auto mg = MakeGuard([&]() { modified = true; });
				u64 processId;
				u64 processCreateTime;
				StringBuffer<> trace;

				if (!reader.TryRead7BitEncoded(processId))
					break;
				if (!reader.TryRead7BitEncoded(processCreateTime))
					break;
				if (!reader.TryReadString(trace))
					break;

				if (processId == currentProcessId)
				{
					if (ifMatching && trace.Equals(ifMatching))
					{
						if (!*traceName)
							continue;
						if (!trace.Equals(traceName))
							mg.Execute();
						trace.Clear().Append(traceName);
					}
				}
				else
				{
#if PLATFORM_WINDOWS
					HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, TRUE, u32(processId));
					if (p == NULL)
						continue;
					auto pg = MakeGuard([p](){ CloseHandle(p); });
					if (!GetProcessTimes(p, &createTime, &exitTime, &kernelTime, &userTime))
						continue;
					u64 processCreateTime2 = ToLargeInteger(createTime.dwHighDateTime, createTime.dwLowDateTime).QuadPart;
					if (processCreateTime != processCreateTime2)
						continue;
#else
					if (kill(processId, 0) != 0)
						continue;
#endif
				}

				mg.Cancel();

				writer.Write7BitEncoded(processId);
				writer.Write7BitEncoded(processCreateTime);
				writer.WriteString(trace);

				onPotentialValidTrace(trace);
			}

			if (!modified)
				return true;

			u32 newFileSize = u32(writer.GetPosition());

			if (!SetFilePointer(logger, channelFile.data, file, 0))
				return false;

			if (!WriteFile(logger, channelFile.data, file, writeBuffer, newFileSize))
				return false;

			if (!SetEndOfFile(logger, channelFile.data, file, newFileSize))
				return false;

			return true;
		}
	}
#endif

#if !UBA_USE_TRACE_CHANNEL_FILE
	bool TraceChannel::ReadLegacy(StringBufferBase& outTraceName)
	{
		HANDLE handle = OpenFileMappingW(FILE_MAP_READ, FALSE, m_channelName.c_str());
		if (!handle)
			return false;
		auto hg = MakeGuard([handle]() { CloseHandle(handle); });
		void* mem = MapViewOfFile(handle, FILE_MAP_READ, 0, 0, 256);
		if (!mem)
			return false;
		auto mg = MakeGuard([mem]() { UnmapViewOfFile(mem); });

		// Old sections are 256 bytes; require a terminated string inside that window since
		// the raw name can collide with an unrelated application's mapping.
		const tchar* str = (const tchar*)mem;
		constexpr u32 maxChars = 256 / sizeof(tchar);
		u32 len = 0;
		while (len < maxChars && str[len])
			++len;
		if (!len || len == maxChars)
			return false;
		outTraceName.Append(StringView(str, len));
		return true;
	}

	u32 TraceChannel::PruneAndCompact()
	{
		u32 writeIndex = 0;
		for (u32 i = 0; i != SlotCount; ++i)
		{
			tchar* name = GetSlot(i);
			if (!*name)
				continue;
			ChannelEntryMeta meta = GetMetas()[i];
			if (meta.nameHash != HashTraceName(name) || !IsTraceOwnerAlive(meta.pid, meta.createTime))
				continue;
			if (writeIndex != i)
				TStrcpy_s(GetSlot(writeIndex), SlotTchars, name);
			GetMetas()[writeIndex] = meta;
			++writeIndex;
		}
		for (u32 i = writeIndex; i != SlotCount; ++i)
		{
			*GetSlot(i) = 0;
			GetMetas()[i] = {};
		}
		return writeIndex;
	}
#endif

	bool TraceChannel::Write(const tchar* traceName, const tchar* ifMatching)
	{
		#if UBA_USE_TRACE_CHANNEL_FILE
		return UpdateTraceFile(m_logger, m_channelFile, traceName, ifMatching, [](StringView trace) {});
		#else
		WaitForSingleObject((HANDLE)m_mutex, INFINITE);
		auto g = MakeGuard([this]() { ReleaseMutex(m_mutex); });

		u32 count = PruneAndCompact();

		if (ifMatching)
		{
			for (u32 i = 0; i != count; ++i)
			{
				if (!Equals(GetSlot(i), ifMatching))
					continue;
				if (*traceName)
				{
					TStrcpy_s(GetSlot(i), SlotTchars, traceName);
					GetMetas()[i].nameHash = HashTraceName(traceName);
				}
				else // Empty name means remove; compact the tail up
				{
					for (u32 j = i + 1; j != count; ++j)
					{
						TStrcpy_s(GetSlot(j - 1), SlotTchars, GetSlot(j));
						GetMetas()[j - 1] = GetMetas()[j];
					}
					*GetSlot(count - 1) = 0;
					GetMetas()[count - 1] = {};
				}
				break;
			}
			return true;
		}

		if (!*traceName)
			return true;

		// Push existing entries down and write self first. A previous entry with the same
		// name is overwritten by the shift; when full the oldest entry falls off.
		u32 shiftEnd = count;
		for (u32 i = 0; i != count; ++i)
			if (Equals(GetSlot(i), traceName))
			{
				shiftEnd = i;
				break;
			}
		if (shiftEnd == SlotCount)
			shiftEnd = SlotCount - 1;
		for (u32 i = shiftEnd; i != 0; --i)
		{
			TStrcpy_s(GetSlot(i), SlotTchars, GetSlot(i - 1));
			GetMetas()[i] = GetMetas()[i - 1];
		}
		TStrcpy_s(GetSlot(0), SlotTchars, traceName);
		GetMetas()[0] = { GetCurrentProcessId(), GetProcessCreateTime(GetCurrentProcess()), HashTraceName(traceName) };
		return true;
		#endif
	}

	bool TraceChannel::Read(StringBufferBase& outTraceName)
	{
		#if UBA_USE_TRACE_CHANNEL_FILE
		struct stat info;
		if (stat(m_channelFile.c_str(), &info) == -1)
			return false;
		if (info.st_mtimespec.tv_nsec == m_lastModified.tv_nsec && info.st_mtimespec.tv_sec == m_lastModified.tv_sec)
			return true;
		m_lastModified = info.st_mtimespec;

		return UpdateTraceFile(m_logger, m_channelFile, TC(""), TC(""), [&](StringView trace)
			{
				if (!outTraceName.count)
					outTraceName.Append(trace);
			});
		#else
		WaitForSingleObject((HANDLE)m_mutex, INFINITE);
		auto g = MakeGuard([this]() { ReleaseMutex(m_mutex); });
		PruneAndCompact();
		outTraceName.Append(GetSlot(0));
		if (!outTraceName.count)
			ReadLegacy(outTraceName);
		return true;
		#endif
	}

	bool TraceChannel::ReadAll(Vector<TString>& outTraceNames)
	{
		#if UBA_USE_TRACE_CHANNEL_FILE
		return UpdateTraceFile(m_logger, m_channelFile, TC(""), TC(""), [&](StringView trace)
			{
				outTraceNames.push_back(TString(trace.data, trace.count));
			});
		#else
		WaitForSingleObject((HANDLE)m_mutex, INFINITE);
		auto g = MakeGuard([this]() { ReleaseMutex(m_mutex); });
		u32 count = PruneAndCompact();
		for (u32 i = 0; i != count; ++i)
			outTraceNames.push_back(TString(GetSlot(i)));

		StringBuffer<256> legacy;
		if (ReadLegacy(legacy))
		{
			bool duplicate = false;
			for (auto& trace : outTraceNames)
				if (legacy.Equals(trace.c_str()))
				{
					duplicate = true;
					break;
				}
			if (!duplicate)
				outTraceNames.push_back(TString(legacy.data));
		}
		return true;
		#endif
	}

	bool TraceChannel::IsInitialized()
	{
#if UBA_USE_TRACE_CHANNEL_FILE
		return !m_channelFile.empty();
#else
		return m_mutex != InvalidMutexHandle;
#endif
	}

	bool TraceChannel::StartListening()
	{
#if UBA_USE_TRACE_CHANNEL_FILE
		if (m_listenerFile.empty())
			return false;
		FileHandle file = CreateFileW(m_listenerFile.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, DefaultAttributes());
		if (file == InvalidFileHandle)
			return m_logger.Warning(TC("Failed to create listener pidfile %s (%s)"), m_listenerFile.c_str(), LastErrorToText().data);
		auto g = MakeGuard([&]() { CloseFile(m_listenerFile.c_str(), file); });
#if PLATFORM_WINDOWS
		u32 pid = (u32)GetCurrentProcessId();
#else
		u32 pid = (u32)getpid();
#endif
		return WriteFile(m_logger, m_listenerFile.c_str(), file, &pid, sizeof(pid));
#else
		if (m_channelName.empty())
			return false;
		StringBuffer<256> name;
		name.Append(TCV("Uba")).Append(m_channelName.c_str()).Append(TCV("Listener"));
		m_listenerMutex = CreateMutexW(false, name.data);
		return m_listenerMutex != InvalidMutexHandle;
#endif
	}

	bool TraceChannel::IsListenerActive()
	{
#if UBA_USE_TRACE_CHANNEL_FILE
		if (m_listenerFile.empty())
			return false;
		FileHandle file = CreateFileW(m_listenerFile.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING, DefaultAttributes());
		if (file == InvalidFileHandle)
			return false;
		auto g = MakeGuard([&]() { CloseFile(m_listenerFile.c_str(), file); });
		u32 pid = 0;
		if (!ReadFile(m_logger, m_listenerFile.c_str(), file, &pid, sizeof(pid)))
			return false;
		if (pid == 0)
			return false;
#if PLATFORM_WINDOWS
		HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
		if (h == NULL)
			return false;
		CloseHandle(h);
		return true;
#else
		// kill(pid, 0) sends no signal; it just probes whether the pid resolves to a live process.
		return kill((pid_t)pid, 0) == 0;
#endif
#else
		if (m_channelName.empty())
			return false;
		StringBuffer<256> name;
		name.Append(TCV("Uba")).Append(m_channelName.c_str()).Append(TCV("Listener"));
		HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, name.data);
		if (h == NULL)
			return false;
		CloseHandle(h);
		return true;
#endif
	}

	static OwnerInfo InternalGetOwnerInfo()
	{
		static tchar buffer[260];
		*buffer = 0;

		OwnerInfo info { buffer, 0 };

		StringBuffer<32> ownerPidStr;
		ownerPidStr.count = GetEnvironmentVariableW(TC("UBA_OWNER_PID"), ownerPidStr.data, ownerPidStr.capacity);
		if (ownerPidStr.count)
		{
			GetEnvironmentVariableW(TC("UBA_OWNER_ID"), buffer, sizeof_array(buffer));
			ownerPidStr.Parse(info.pid);
			return info;
		}

		#if PLATFORM_WINDOWS
		HANDLE snapshotHandle = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (snapshotHandle == INVALID_HANDLE_VALUE)
			return info;

		PROCESSENTRY32 pe = { 0 };
		pe.dwSize = sizeof(PROCESSENTRY32);
		UnorderedMap<u32, u32> pidToParent;
		if (Process32First(snapshotHandle, &pe))
		{
			do
			{
				pidToParent[pe.th32ProcessID] = pe.th32ParentProcessID;
			}
			while (Process32Next(snapshotHandle, &pe));
		}
		CloseHandle(snapshotHandle);

		u32 pid = ::GetCurrentProcessId();
		while (true)
		{
			auto findIt = pidToParent.find(pid);
			if (findIt == pidToParent.end())
				break;
			pid = findIt->second;
			pidToParent.erase(findIt);

			HANDLE parentHandle = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
			if (parentHandle == NULL)
				break;
			tchar moduleName[260];
			DWORD len = GetModuleFileNameExW(parentHandle, 0, moduleName, MAX_PATH);
			CloseHandle(parentHandle);
			if (!len)
				break;
			if (!Contains(moduleName, L"devenv.exe"))
				continue;
			TStrcpy_s(buffer, MAX_PATH, L"vs");
			info.pid = pid;
			break;
		}
		#endif

		return info;
	}

	const OwnerInfo& GetOwnerInfo()
	{
		static OwnerInfo info = InternalGetOwnerInfo();
		return info;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}