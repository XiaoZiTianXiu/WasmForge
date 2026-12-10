// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaEnvironment.h"
#include "UbaFile.h"
#include "UbaPlatform.h"
#include "UbaStringBuffer.h"

#if PLATFORM_WINDOWS
#include <powerbase.h>
#pragma comment(lib, "Powrprof.lib")
#include <winternl.h>
#include <iphlpapi.h>
#pragma comment(lib, "Iphlpapi.lib")
#elif PLATFORM_LINUX
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <linux/ethtool.h>
#include <linux/sockios.h>
#include <net/if.h>
#elif PLATFORM_MAC
#include <mach/vm_statistics.h>
#include <mach/mach_types.h>
#include <mach/mach_init.h>
#include <mach/mach_host.h>
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <net/if.h>
#include <ifaddrs.h>
#include <sys/sockio.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#endif

#if PLATFORM_WINDOWS
typedef struct _PROCESSOR_POWER_INFORMATION {
    ULONG  Number;
    ULONG  MaxMhz;
    ULONG  CurrentMhz;
    ULONG  MhzLimit;
    ULONG  MaxIdleState;
    ULONG  CurrentIdleState;
} PROCESSOR_POWER_INFORMATION, *PPROCESSOR_POWER_INFORMATION;
#endif

namespace uba
{
	MutexHandle CreateMutexW(bool bInitialOwner, const tchar* lpName)
	{
		#if PLATFORM_WINDOWS
		return (MutexHandle)(u64)::CreateMutexW(NULL, bInitialOwner, lpName);
		#else
		// TODO: This is used to check for exclusivity and also for trace streams (only created by host and read by visualizer)
		SetLastError(ERROR_SUCCESS);
		return ((MutexHandle)(u64)1337); // Just some random value
		#endif
	}

	void ReleaseMutex(MutexHandle mutex)
	{
		if (mutex == InvalidMutexHandle)
			return;
		#if PLATFORM_WINDOWS
		::ReleaseMutex((HANDLE)mutex);
		#else
		#endif
	}

	void CloseMutex(MutexHandle mutex)
	{
		if (mutex == InvalidMutexHandle)
			return;
		#if PLATFORM_WINDOWS
		::CloseHandle((HANDLE)mutex);
		#else
		#endif
	}

	u32 GetEnvironmentVariableW(const tchar* name, tchar* buffer, u32 nSize)
	{
		#if PLATFORM_WINDOWS
		return ::GetEnvironmentVariableW(name, buffer, nSize);
		#else
		const char* env = getenv(name);
		if (!env)
		{
			SetLastError(203); // ERROR_ENVVAR_NOT_FOUND
			return 0;
		}

		auto envLen = strlen(env);
		if (nSize <= envLen)
			return envLen + 1;
		memcpy(buffer, env, envLen + 1);
		return envLen;
		#endif
	}

	bool SetEnvironmentVariableW(const tchar* name, const tchar* value)
	{
		#if PLATFORM_WINDOWS
		return ::SetEnvironmentVariableW(name, value);
		#else
		return setenv(name, value, 1) == 0;
		#endif
	}

	u32 ExpandEnvironmentStringsW(const tchar* lpSrc, tchar* lpDst, u32 nSize)
	{
		#if PLATFORM_WINDOWS
		return ::ExpandEnvironmentStringsW(lpSrc, lpDst, nSize);
		#else
		UBA_ASSERTF(false, TC("ExpandEnvironmentStringsW not implemented (%s)"), lpSrc);
		return 0;
		#endif
	}

	ProcHandle GetCurrentProcessHandle()
	{
		#if PLATFORM_WINDOWS
		return (ProcHandle)(u64)GetCurrentProcess();
		#else
		UBA_ASSERTF(false, TC("GetCurrentProcessHandle not implemented"));
		return (ProcHandle)0;
		#endif
	}

	u32 GetLogicalProcessorCount()
	{
		#if PLATFORM_WINDOWS
		return ::GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
		#else
		return (u32)sysconf(_SC_NPROCESSORS_ONLN);
		#endif
	}

	u32 GetProcessorGroupCount()
	{
		#if PLATFORM_WINDOWS
		static u32 s_processorGroupCount = u32(GetActiveProcessorGroupCount());
		if (s_processorGroupCount)
			return s_processorGroupCount;
		#endif
		return 1u;
	}

	void ElevateCurrentThreadPriority()
	{
		#if PLATFORM_WINDOWS
		//SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
		#elif PLATFORM_MAC
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
		#endif
	}

#if PLATFORM_WINDOWS
	struct SYSTEM_PAGEFILE_INFORMATION
	{
		ULONG NextEntryOffset;
		ULONG TotalSize;      // in pages
		ULONG TotalInUse;     // in pages
		ULONG PeakUsage;      // in pages
		UNICODE_STRING PageFileName;
	};

	static constexpr auto systemPageFileInformation = (SYSTEM_INFORMATION_CLASS)0x12;

	// A machine with no page file answers successfully with no entries, so the walk is bounded by the returned size
	bool GetPageFileInfo(u64& outTotal, u64& outInUse)
	{
		outTotal = 0;
		outInUse = 0;

		u8 queryBuffer[8*1024];
		ULONG returnedSize = 0;
		if (NtQuerySystemInformation(systemPageFileInformation, queryBuffer, sizeof(queryBuffer), &returnedSize) != STATUS_SUCCESS)
			return false;

		u8* entryIt = queryBuffer;
		u8* entryEnd = queryBuffer + Min(u64(returnedSize), u64(sizeof(queryBuffer)));
		while (entryIt + sizeof(SYSTEM_PAGEFILE_INFORMATION) <= entryEnd)
		{
			auto& info = *reinterpret_cast<SYSTEM_PAGEFILE_INFORMATION*>(entryIt);
			outTotal += u64(info.TotalSize)*4096;
			outInUse += u64(info.TotalInUse)*4096;
			if (info.NextEntryOffset == 0)
				break;
			entryIt += info.NextEntryOffset;
		}
		return true;
	}

	// Despite the name the primary path returns the current total size of the page files. Only the registry fallback predicts a maximum
	u64 GetMaxPageFileSize(Logger& logger, MEMORYSTATUSEX& memStatus)
	{
		Vector<u8> queryBuffer(64*1024);
		ULONG returnedSize;
		if (NtQuerySystemInformation(systemPageFileInformation, queryBuffer.data(), (u32)queryBuffer.size(), &returnedSize) == STATUS_SUCCESS)
		{
			u64 totalSize = 0;
			u8* entryIt = queryBuffer.data();
			while (true)
			{
				auto& info = *reinterpret_cast<SYSTEM_PAGEFILE_INFORMATION*>(entryIt);
				totalSize += u64(info.TotalSize)*4096;
				if (info.NextEntryOffset == 0)
					break;
				entryIt += info.NextEntryOffset;
			}
			return totalSize;
		}

		// Old fallback path.. doesn't really work well with system managed page files because they take into account lots of things
		// There is some binary blob inside the registry that contains some sort of history etc.

		tchar systemDrive = 'c';
		{
			tchar temp[32];
			if (GetEnvironmentVariableW(TC("SystemDrive"), temp, 32))
				systemDrive = ToLower(temp[0]);
		}

		u64 maxPageSize = 0;
		wchar_t str[1024];
		DWORD strBytes = sizeof(str);
		LSTATUS res = RegGetValueW(HKEY_LOCAL_MACHINE, TC("SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management"), TC("PagingFiles"), RRF_RT_REG_MULTI_SZ, NULL, str, &strBytes);
		if (res == ERROR_SUCCESS)
		{
			DWORD pagefileOnOsVolume = 0;
			DWORD pagefileOnOsVolumeSize = 4;
			RegGetValueW(HKEY_LOCAL_MACHINE, TC("SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management"), TC("PagefileOnOsVolume"), RRF_RT_DWORD, NULL, &pagefileOnOsVolume, &pagefileOnOsVolumeSize);

			wchar_t* line = str;
			for (; size_t lineLen = wcslen(line); line += lineLen + 1)
			{
				if (lineLen < 3)
					continue;

				u64 maxSizeMb = 0;

				StringBuffer<8> drive;
				drive.Append(line, 3); // Get drive root path

				if (drive[0] == '?') // Drive '?' can exist when "Automatically manage paging file size for all drives".. 
				{
					// We can use ExistingPageFiles registry key to figure out which drive...
					// This key can contain multiple page files normally.. have no idea if it can contain multiple when drive is '?'.. but for now, just use the first
					wchar_t str2[1024];
					DWORD str2Bytes = sizeof(str2);
					res = RegGetValueW(HKEY_LOCAL_MACHINE, TC("SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management"), TC("ExistingPageFiles"), RRF_RT_REG_MULTI_SZ, NULL, str2, &str2Bytes);
					if (res != ERROR_SUCCESS)
						continue;

					auto colon = wcschr(str2, ':'); // Path is something like \??\C:\pagefile.sys or similar.. let's search for : and use character in front of it.
					if (colon == nullptr || colon == str2)
						continue;

					drive[0] = colon[-1];

					if (pagefileOnOsVolume && ToLower(drive[0]) != systemDrive)
						continue;
				}
				else if (!pagefileOnOsVolume || ToLower(drive[0]) == systemDrive)
				{
					const wchar_t* maxSizeStr = wcsrchr(line, ' ');
						
					if (!maxSizeStr || !StringBuffer<32>(maxSizeStr + 1).Parse(maxSizeMb))
					{
						logger.Warning(TC("Unrecognized page file information format (please report): %s"), line);
						continue;
					}

					if (maxSizeMb) // Custom set page file size
					{
						maxPageSize += maxSizeMb * 1024 * 1024;
						continue;
					}
				}
				else
				{
					logger.Warning(TC("Page file is set on drive %c: but registry key value PagefileOnOsVolume is set to 1. Fix registry"), drive[0]);
				}

				// Max possible system-managed page file
				u64 maxSize = Max(u64(memStatus.ullTotalPhys) * 3, 4ull * 1024 * 1024 * 1024);

				// There seems to be something inside windows that limits the system managed pagefile..
				// .. machines with 256gb ram and 2tb os drives still hit oom at ~326gb
				maxSize = Min(maxSize, 64ull * 1024 * 1024 * 1024);

				// Check if disk is limiting factor of system-managed page file
				// Page file can be max 1/8 of volume size and ofc not more than free space
				ULARGE_INTEGER totalNumberOfBytes;
				ULARGE_INTEGER totalNumberOfFreeBytes;
				if (!GetDiskFreeSpaceExW(drive.data, NULL, &totalNumberOfBytes, &totalNumberOfFreeBytes))
					return logger.Error(TC("GetDiskFreeSpaceExW failed to get information about %s (%s)"), drive.data, LastErrorToText().data);

				u64 maxDiskPageFileSize = Min(totalNumberOfBytes.QuadPart / 8, totalNumberOfFreeBytes.QuadPart);
				maxPageSize += Min(maxDiskPageFileSize, maxSize);
			}
		}
		return maxPageSize;
	}
#endif

	u64 GetDiskFreeBytes(const tchar* dir)
	{
#if PLATFORM_WINDOWS
		ULARGE_INTEGER available;
		if (GetDiskFreeSpaceExW(dir, &available, nullptr, nullptr))
			return available.QuadPart;
#else
		struct statvfs vfsStat;
		if (statvfs(dir, &vfsStat) == 0)
			return u64(vfsStat.f_bsize) * vfsStat.f_bavail;
#endif
		return 0;
	}

	u32 GetNicThrottleCounters(NicThrottleCounter* out, u32 capacity)
	{
#if PLATFORM_LINUX
		u32 count = 0;
		int fd = socket(AF_INET, SOCK_DGRAM, 0);
		if (fd == -1)
			return 0;
		auto fdGuard = MakeGuard([&]() { close(fd); });
		DIR* dir = opendir("/sys/class/net");
		if (!dir)
			return 0;
		auto dirGuard = MakeGuard([&]() { closedir(dir); });
		while (dirent* entry = readdir(dir))
		{
			if (count == capacity)
				break;
			const char* ifname = entry->d_name;
			if (*ifname == '.' || strcmp(ifname, "lo") == 0)
				continue;

			ifreq ifr = {};
			strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
			ethtool_drvinfo drvinfo = {};
			drvinfo.cmd = ETHTOOL_GDRVINFO;
			ifr.ifr_data = (char*)&drvinfo;
			if (ioctl(fd, SIOCETHTOOL, &ifr) != 0 || !drvinfo.n_stats || drvinfo.n_stats > 4096)
				continue;
			u32 statCount = drvinfo.n_stats;

			Vector<u8> stringsMem(sizeof(ethtool_gstrings) + statCount * ETH_GSTRING_LEN);
			auto& strings = *(ethtool_gstrings*)stringsMem.data();
			strings.cmd = ETHTOOL_GSTRINGS;
			strings.string_set = ETH_SS_STATS;
			strings.len = statCount;
			ifr.ifr_data = (char*)&strings;
			if (ioctl(fd, SIOCETHTOOL, &ifr) != 0)
				continue;

			Vector<u8> statsMem(sizeof(ethtool_stats) + statCount * sizeof(u64));
			auto& stats = *(ethtool_stats*)statsMem.data();
			stats.cmd = ETHTOOL_GSTATS;
			stats.n_stats = statCount;
			ifr.ifr_data = (char*)&stats;
			if (ioctl(fd, SIOCETHTOOL, &ifr) != 0)
				continue;

			for (u32 i = 0; i != statCount && count != capacity; ++i)
			{
				char statName[ETH_GSTRING_LEN + 1] = { 0 };
				memcpy(statName, strings.data + i * ETH_GSTRING_LEN, ETH_GSTRING_LEN);
				if (!strstr(statName, "allowance_exceeded")) // Throttle counters (aws ena). Extend the match list when other nic drivers grow equivalents
					continue;
				NicThrottleCounter& counter = out[count++];
				strncpy(counter.interfaceName, ifname, sizeof(counter.interfaceName) - 1);
				counter.interfaceName[sizeof(counter.interfaceName) - 1] = 0;
				strncpy(counter.name, statName, sizeof(counter.name) - 1);
				counter.name[sizeof(counter.name) - 1] = 0;
				counter.value = ((u64*)stats.data)[i];
			}
		}
		return count;
#else
		(void)out; (void)capacity;
		return 0;
#endif
	}

	bool GetMemoryMapCounts(u64& outCount, u64& outMax)
	{
#if PLATFORM_LINUX
		int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
		if (fd == -1)
			return false;
		u64 count = 0;
		char buffer[16384];
		while (true)
		{
			ssize_t len = read(fd, buffer, sizeof(buffer));
			if (len <= 0)
				break;
			for (ssize_t i = 0; i != len; ++i)
				count += buffer[i] == '\n';
		}
		close(fd);
		outCount = count;
		outMax = 0;
		fd = open("/proc/sys/vm/max_map_count", O_RDONLY | O_CLOEXEC);
		if (fd != -1)
		{
			char buf[32] = { 0 };
			if (read(fd, buf, sizeof(buf) - 1) > 0)
				outMax = strtoull(buf, nullptr, 10);
			close(fd);
		}
		return true;
#else
		(void)outCount; (void)outMax;
		return false;
#endif
	}

	bool GetTcpTimestampsEnabled(bool& outEnabled) // PAWS depends on tcp timestamps being on
	{
#if PLATFORM_LINUX
		int fd = open("/proc/sys/net/ipv4/tcp_timestamps", O_RDONLY | O_CLOEXEC);
		if (fd == -1)
			return false;
		char c = 0;
		int res = read(fd, &c, 1);
		close(fd);
		if (res != 1)
			return false;
		outEnabled = (c == '1');
		return true;
#elif PLATFORM_MAC
		int val = 0;
		size_t size = sizeof(val);
		if (sysctlbyname("net.inet.tcp.rfc1323", &val, &size, nullptr, 0) != 0)
			return false;
		outEnabled = val != 0;
		return true;
#elif PLATFORM_WINDOWS
		// Win10/Server2016+ store the timestamp policy (disabled/enabled/allowed) in the new tcp config, not the
		// legacy Tcp1323Opts registry value, and expose no clean runtime api. Don't guess - report undeterminable
		// so the global row is omitted. The per-client TS column shows the actually-negotiated state instead.
		(void)outEnabled;
		return false;
#else
		(void)outEnabled;
		return false;
#endif
	}

	u32 GetMaxNicMtu() // largest MTU across non-loopback interfaces; >=9000 means jumbo is enabled on the nic
	{
#if PLATFORM_LINUX
		DIR* dir = opendir("/sys/class/net");
		if (!dir)
			return 0;
		auto dirGuard = MakeGuard([&]() { closedir(dir); });
		u32 maxMtu = 0;
		while (dirent* entry = readdir(dir))
		{
			const char* ifname = entry->d_name;
			if (*ifname == '.' || strcmp(ifname, "lo") == 0)
				continue;
			char path[300];
			snprintf(path, sizeof(path), "/sys/class/net/%s/mtu", ifname);
			int fd = open(path, O_RDONLY | O_CLOEXEC);
			if (fd == -1)
				continue;
			char buf[16] = { 0 };
			int res = read(fd, buf, sizeof(buf) - 1);
			close(fd);
			if (res > 0)
				maxMtu = Max(maxMtu, u32(strtoul(buf, nullptr, 10)));
		}
		return maxMtu;
#elif PLATFORM_MAC
		struct ifaddrs* addrs = nullptr;
		if (getifaddrs(&addrs) != 0)
			return 0;
		auto g = MakeGuard([&]() { freeifaddrs(addrs); });
		int fd = socket(AF_INET, SOCK_DGRAM, 0);
		if (fd == -1)
			return 0;
		auto fdGuard = MakeGuard([&]() { close(fd); });
		u32 maxMtu = 0;
		for (ifaddrs* ifa = addrs; ifa; ifa = ifa->ifa_next)
		{
			if (!ifa->ifa_name || strcmp(ifa->ifa_name, "lo0") == 0)
				continue;
			ifreq ifr = {};
			strncpy(ifr.ifr_name, ifa->ifa_name, IFNAMSIZ - 1);
			if (ioctl(fd, SIOCGIFMTU, &ifr) == 0)
				maxMtu = Max(maxMtu, u32(ifr.ifr_mtu));
		}
		return maxMtu;
#elif PLATFORM_WINDOWS
		ULONG size = 0;
		if (GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, nullptr, &size) != ERROR_BUFFER_OVERFLOW)
			return 0;
		Vector<u8> mem(size);
		auto* adapters = (IP_ADAPTER_ADDRESSES*)mem.data();
		if (GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, adapters, &size) != ERROR_SUCCESS)
			return 0;
		u32 maxMtu = 0;
		for (auto* a = adapters; a; a = a->Next)
		{
			if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->OperStatus != IfOperStatusUp)
				continue;
			if (a->Mtu != (ULONG)-1)
				maxMtu = Max(maxMtu, u32(a->Mtu));
		}
		return maxMtu;
#else
		return 0;
#endif
	}

	void GetMachineId(StringBufferBase& out)
	{
		bool success = false;
		tchar str[256];

#if PLATFORM_WINDOWS
		DWORD strBytes = sizeof(str);
		success = RegGetValueW(HKEY_LOCAL_MACHINE, TC("SOFTWARE\\Microsoft\\Cryptography"), TC("MachineGuid"), RRF_RT_REG_SZ, NULL, str, &strBytes) == ERROR_SUCCESS;
		if (success)
			out.Append(str);
#elif PLATFORM_LINUX
		if (FILE* id = fopen("/etc/machine-id", "r"))
		{
			success = fgets(str, sizeof_array(str), id) != nullptr;
			fclose(id);
			if (success)
				out.Append(str);
		}
#else
		(void)str;
		success = GetComputerNameW(out); // TODO: Revisit below
		//if (FILE* id = popen("ioreg -rd1 -c IOPlatformExpertDevice | awk -F\\\" '/IOPlatformUUID/ { print $4 }'", "r"))
		//{
		//	success = fgets(str, sizeof(str), id) != nullptr;
		//	fclose(id);
		//	if (success)
		//		out.Append(str, strcspn(str, "\n"));
		//}
#endif
		if (!success)
			out.Append(TCV("NoMachineId"));
	}

	bool GetMemoryInfo(Logger& logger, u64& outAvailable, u64& outTotal)
	{
#if PLATFORM_WINDOWS
		MEMORYSTATUSEX memStatus = { sizeof(memStatus) };
		if (!GlobalMemoryStatusEx(&memStatus))
		{
			outAvailable = 0;
			outTotal = 0;
			return logger.Error(TC("Failed to get global memory status (%s)"), LastErrorToText().data);
		}

		// Page file can grow and we want to use the absolute max size to figure out when we need to wait to start new processes
		static u64 maxPageSize = GetMaxPageFileSize(logger, memStatus);

		u64 currentPageSize = memStatus.ullTotalPageFile - memStatus.ullTotalPhys;
		if (currentPageSize < maxPageSize)
		{
			outTotal = memStatus.ullTotalPhys + maxPageSize;
			outAvailable = memStatus.ullAvailPageFile + (maxPageSize - currentPageSize);
		}
		else
		{
			outTotal = memStatus.ullTotalPageFile;
			outAvailable = memStatus.ullAvailPageFile;
		}
#elif PLATFORM_MAC
		u64 memKb;
		GetPhysicallyInstalledSystemMemory(memKb);
		outTotal = memKb*1024*1024;

		mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
		vm_statistics64_data_t vm_stat;
		if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&vm_stat, &count) == KERN_SUCCESS)
		{
			vm_size_t page_size;
			host_page_size(mach_host_self(), &page_size);
			uint64_t active      = vm_stat.active_count * page_size;
			uint64_t wired       = vm_stat.wire_count * page_size;
			uint64_t compressed  = vm_stat.compressor_page_count * page_size;
			uint64_t used = active + wired + compressed;
			outAvailable = outTotal - used;
		}
		else
		{
			outAvailable = outTotal;
		}
#else
		u64 memKb;
		GetPhysicallyInstalledSystemMemory(memKb);
		outTotal = memKb*1024*1024;
		outAvailable = outTotal;
#endif
		return true;
	}

	bool GetMemoryInfo2(Logger& logger, MemoryInfo& out)
	{
#if PLATFORM_WINDOWS
		MEMORYSTATUSEX memStatus = { sizeof(memStatus) };
		if (!GlobalMemoryStatusEx(&memStatus))
		{
			out = {};
			return logger.Error(TC("Failed to get global memory status (%s)"), LastErrorToText().data);
		}

		out.physicalTotal = memStatus.ullTotalPhys;
		out.physicalAvailable = memStatus.ullAvailPhys;
		out.commitLimit = memStatus.ullTotalPageFile; // Physical plus the page files as sized right now, which is what the os will commit
		out.commitAvailable = memStatus.ullAvailPageFile;
		out.commitCharge = memStatus.ullTotalPageFile - memStatus.ullAvailPageFile;
		GetPageFileInfo(out.pageFileTotal, out.pageFileInUse);
#elif PLATFORM_MAC
		u64 memMb;
		GetPhysicallyInstalledSystemMemory(memMb);
		out.physicalTotal = memMb*1024*1024;
		out.physicalAvailable = out.physicalTotal;

		mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
		vm_statistics64_data_t vmStat;
		if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&vmStat, &count) == KERN_SUCCESS)
		{
			vm_size_t pageSize;
			host_page_size(mach_host_self(), &pageSize);
			u64 used = u64(vmStat.active_count) * pageSize + u64(vmStat.wire_count) * pageSize + u64(vmStat.compressor_page_count) * pageSize;
			out.physicalAvailable = out.physicalTotal - Min(used, out.physicalTotal);
		}

		out.commitLimit = out.physicalTotal;
		out.commitCharge = out.physicalTotal - out.physicalAvailable;
		out.pageFileTotal = 0;
		out.pageFileInUse = 0;

		xsw_usage swapUsage;
		size_t swapUsageSize = sizeof(swapUsage);
		if (sysctlbyname("vm.swapusage", &swapUsage, &swapUsageSize, nullptr, 0) == 0)
		{
			out.commitLimit += swapUsage.xsu_total;
			out.commitCharge += swapUsage.xsu_used;
			out.pageFileTotal = swapUsage.xsu_total;
			out.pageFileInUse = swapUsage.xsu_used;
		}

		out.commitAvailable = out.commitLimit - Min(out.commitCharge, out.commitLimit);
#else
		u64 memMb;
		GetPhysicallyInstalledSystemMemory(memMb);
		u64 installed = memMb*1024*1024;
		// Neither physical use nor swap is measured here, so both stay zero rather than reading as a machine that is entirely free
		out.physicalTotal = 0;
		out.physicalAvailable = 0;
		out.commitLimit = installed;
		out.commitAvailable = installed;
		out.commitCharge = 0;
#endif
		return true;
	}

	bool TryParseMemThresholdMode(MemThresholdMode& out, const tchar* str)
	{
		if (Equals(str, TC("Legacy")))
			out = MemThresholdMode::Legacy;
		else if (Equals(str, TC("Split")))
			out = MemThresholdMode::Split;
		else if (Equals(str, TC("Headroom")))
			out = MemThresholdMode::Headroom;
		else
			return false;
		return true;
	}

	// Below this a reported clock is a wine default or an abstract cppc perf number rather than a real frequency
	constexpr u32 MinPlausibleCpuMHz = 500;

	// A /proc/cpuinfo model name can run to the length of the line buffer, and callers keep appending to the same session info string
	constexpr u32 MaxCpuNameLength = 64;

#if PLATFORM_MAC
	// Apple silicon exposes no frequency sysctl, so these are the published p-core maximum clocks, matched on the brand string and tilde-marked like the arm cores are elsewhere.
	// First match wins, so a variant that clocks differently from its base has to be listed ahead of it
	struct AppleSoc { const tchar* namePrefix; u32 nominalMHz; };
	constexpr AppleSoc KnownAppleSocs[] =
	{
		{ TC("Apple M4 Pro"), 4500 },
		{ TC("Apple M4 Max"), 4500 },
		{ TC("Apple M4"), 4400 },
		{ TC("Apple M3"), 4050 },
		{ TC("Apple M2 Pro"), 3700 },
		{ TC("Apple M2 Max"), 3700 },
		{ TC("Apple M2 Ultra"), 3700 },
		{ TC("Apple M2"), 3500 },
		{ TC("Apple M1"), 3200 },
	};

	u32 GetAppleNominalMHz(const StringBufferBase& name)
	{
		for (const AppleSoc& soc : KnownAppleSocs)
			if (StartsWith(name.data, soc.namePrefix))
				return soc.nominalMHz;
		return 0;
	}

	const tchar* GetArmCoreName(u32&) { return nullptr; } // Macos exposes no MIDR, and the brand string names apple silicon anyway
#else
	// Under wine these paths are reachable through the Z: mapping of /
	u32 ReadLinuxFile(const tchar* fileName, char* buffer, u32 bufferLen)
	{
	#if PLATFORM_WINDOWS
		HANDLE fileHandle = ::CreateFileW(fileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (fileHandle == INVALID_HANDLE_VALUE)
			return 0;
		DWORD len = 0;
		bool success = ::ReadFile(fileHandle, buffer, bufferLen, &len, NULL) != 0;
		CloseHandle(fileHandle);
		return success ? len : 0;
	#else
		int fd = open(fileName, O_RDONLY | O_CLOEXEC);
		if (fd == -1)
			return 0;
		ssize_t len = read(fd, buffer, bufferLen);
		close(fd);
		return len > 0 ? u32(len) : 0;
	#endif
	}

	StringBufferBase& AppendSysfsPath(StringBufferBase& out, StringView path)
	{
	#if PLATFORM_WINDOWS
		out.Append(TCV("Z:")); // Wine exposes / as the Z: drive
	#endif
		return out.Append(path);
	}

	u32 ReadSysfsValue(StringView path)
	{
		StringBuffer<256> fileName;
		char buffer[32];
		u32 bytesRead = ReadLinuxFile(AppendSysfsPath(fileName, path).data, buffer, sizeof(buffer));
		u64 value = 0;
		for (u32 i = 0; i != bytesRead && buffer[i] >= '0' && buffer[i] <= '9'; ++i)
			value = value * 10 + u64(buffer[i] - '0');
		return u32(value);
	}

	// Fallback clock sources for arm64, where neither the windows power apis nor /proc/cpuinfo report a frequency. Both can still be absent or bogus, so the result is validated by the caller
	u32 GetCpuMaxMHzFromSysfs()
	{
		if (u32 nominalMHz = ReadSysfsValue(TCV("/sys/devices/system/cpu/cpu0/acpi_cppc/nominal_freq")))
			if (nominalMHz >= MinPlausibleCpuMHz)
				return nominalMHz;
		return ReadSysfsValue(TCV("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq")) / 1000;
	}

	// MIDR_EL1 carries no frequency, so these are the nominal clocks of the aws instances the cores ship in. Shown with a tilde since they are a lookup rather than a reading, and left at zero for cores with no such anchor
	struct ArmCore { u32 implementerAndPart; const tchar* name; u32 nominalMHz; };
	constexpr ArmCore KnownArmCores[] =
	{
		{ 0x41d0c, TC("Neoverse-N1"), 2500 }, // Graviton2
		{ 0x41d40, TC("Neoverse-V1"), 2600 }, // Graviton3
		{ 0x41d4f, TC("Neoverse-V2"), 2800 }, // Graviton4
		{ 0x41d49, TC("Neoverse-N2"), 0 },
	};

	const tchar* GetArmCoreName(u32& outNominalMHz)
	{
		outNominalMHz = 0;
		StringBuffer<256> fileName;
		char buffer[32];
		u32 bytesRead = ReadLinuxFile(AppendSysfsPath(fileName, TCV("/sys/devices/system/cpu/cpu0/regs/identification/midr_el1")).data, buffer, sizeof(buffer));
		u64 midr = 0;
		for (u32 i = (bytesRead > 2 && buffer[0] == '0' && buffer[1] == 'x') ? 2 : 0; i != bytesRead; ++i)
		{
			char c = buffer[i];
			u64 digit;
			if (c >= '0' && c <= '9')
				digit = u64(c - '0');
			else if (c >= 'a' && c <= 'f')
				digit = u64(c - 'a') + 10;
			else if (c >= 'A' && c <= 'F')
				digit = u64(c - 'A') + 10;
			else
				break;
			midr = midr * 16 + digit;
		}
		if (!midr)
			return nullptr;
		u32 implementerAndPart = u32(((midr >> 24) & 0xff) << 12 | ((midr >> 4) & 0xfff));
		for (const ArmCore& core : KnownArmCores)
			if (core.implementerAndPart == implementerAndPart)
			{
				outNominalMHz = core.nominalMHz;
				return core.name;
			}
		return nullptr;
	}
#endif

	// Cpuid brand strings are fixed width, so both the registry value and the mac sysctl arrive padded with spaces
	void AppendCpuName(StringBufferBase& out, const tchar* str)
	{
		while (*str == ' ' || *str == '\t')
			++str;
		u32 len = u32(TStrlen(str));
		while (len && (str[len - 1] == ' ' || str[len - 1] == '\t' || str[len - 1] == '\r' || str[len - 1] == '\n'))
			--len;
		out.Append(str, len < MaxCpuNameLength ? len : MaxCpuNameLength);
	}

	// Arm64 linux has no name to report, and neither does wine on arm64, where the registry value has no source to come from
	bool GetCpuName(StringBufferBase& out)
	{
	#if PLATFORM_WINDOWS
		tchar name[128];
		DWORD valueSize = sizeof(name);
		const tchar* key = TC("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
		if (RegGetValueW(HKEY_LOCAL_MACHINE, key, TC("ProcessorNameString"), RRF_RT_REG_SZ, NULL, name, &valueSize) != ERROR_SUCCESS)
			return false;
		AppendCpuName(out, name);
	#elif PLATFORM_MAC
		char brand[128];
		size_t size = sizeof(brand);
		if (sysctlbyname("machdep.cpu.brand_string", brand, &size, NULL, 0) != 0)
			return false;
		AppendCpuName(out, brand);
	#else
		FILE* fp = fopen("/proc/cpuinfo", "r");
		if (!fp)
			return false;
		char line[256];
		while (fgets(line, sizeof(line), fp))
		{
			if (strncmp(line, "model name", 10) != 0)
				continue;
			if (const char* value = strchr(line, ':'))
			{
				AppendCpuName(out, value + 1);
				break;
			}
		}
		fclose(fp);
	#endif
		return out.count != 0;
	}

	// The nominal clock comes back through here because only the processor identity implies one
	void AppendCpuIdentity(StringBufferBase& cpuStr, bool isArm, u32& outNominalMHz)
	{
		outNominalMHz = 0;
		const tchar* coreName = isArm ? GetArmCoreName(outNominalMHz) : nullptr;
		StringBuffer<128> name;
		if (GetCpuName(name))
		{
		#if PLATFORM_MAC
			if (!outNominalMHz)
				outNominalMHz = GetAppleNominalMHz(name);
		#endif
			cpuStr.Append('[').Append(name).Append(']');
		}
		else if (coreName)
		{
			cpuStr.Append('[').Append(coreName).Append(']');
		}
	}

	// Used where no source reports a real clock. A nominal clock is tilde-marked since it comes from the processor identity rather than a reading
	void AppendUnknownCpuClock(StringBufferBase& cpuStr, u32 nominalMHz)
	{
		if (nominalMHz)
			cpuStr.Appendf(TC(" @ ~%.1fGHz"), float(nominalMHz) / 1000.0f);
		else
			cpuStr.Append(TCV(" @ ?GHz"));
	}

	void GetSystemInfo(Logger& logger, StringBufferBase& out)
	{
		u32 cpuCount = GetLogicalProcessorCount();
		u32 cpuGroupCount = GetProcessorGroupCount();

		u32 nominalMHz = 0;
		StringBuffer<192> cpuStr(TC("CPU"));
		AppendCpuIdentity(cpuStr, IsRunningArm(), nominalMHz);
		cpuStr.Append(':');
		if (cpuGroupCount != 1)
			cpuStr.AppendValue(cpuGroupCount).Append('x');
		cpuStr.AppendValue(cpuCount/cpuGroupCount);

		u64 totalMemoryInKilobytes = 0;

#if PLATFORM_WINDOWS
		GetPhysicallyInstalledSystemMemory(&totalMemoryInKilobytes);

		{
			u32 maxMHz = 0;

			// Under wine on arm64 neither source below has a real clock to report and both land on a plausible looking placeholder, wine's 1000mhz default, so go straight to what the linux kernel exposes
			if (IsRunningArm() && IsRunningWine())
			{
				maxMHz = GetCpuMaxMHzFromSysfs();
			}
			else
			{
				DWORD valueSize = 4;
				const tchar* key = TC("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
				LSTATUS res = RegGetValueW(HKEY_LOCAL_MACHINE, key, TC("~MHz"), RRF_RT_REG_DWORD, NULL, &maxMHz, &valueSize);
				if (res != ERROR_SUCCESS)
				{
					// This will not always be the same and since we use the system info as part of key for client uniqueness it is annoying to get multiple sessions for same instance
					Vector<PROCESSOR_POWER_INFORMATION> procInfos;
					procInfos.resize(cpuCount);
					if (CallNtPowerInformation(ProcessorInformation, NULL, 0, procInfos.data(), cpuCount*sizeof(PROCESSOR_POWER_INFORMATION)) == STATUS_SUCCESS)
						maxMHz = procInfos[0].MaxMhz;
				}

				if (maxMHz < MinPlausibleCpuMHz && IsRunningWine())
					maxMHz = GetCpuMaxMHzFromSysfs();
			}

			if (maxMHz >= MinPlausibleCpuMHz)
				cpuStr.Appendf(TC(" @ %.1fGHz"), float(maxMHz) / 1000.0f);
			else
				AppendUnknownCpuClock(cpuStr, nominalMHz);
		}

#else
		u64 throwAway;
		GetMemoryInfo(logger, throwAway, totalMemoryInKilobytes);
		totalMemoryInKilobytes /= 1024;
		double processorMhz = 0.0;
	#if PLATFORM_LINUX
		if (FILE *fp = fopen("/proc/cpuinfo", "r"))
		{
			char line[256];
			while (processorMhz == 0.0 && fgets(line, sizeof(line), fp))
				if (strncmp(line, "cpu MHz", 7) == 0)
					sscanf(line, "cpu MHz : %lf", &processorMhz);
			fclose(fp);
		}

		// arm64 has no "cpu MHz" line in /proc/cpuinfo
		if (processorMhz < double(MinPlausibleCpuMHz))
			processorMhz = double(GetCpuMaxMHzFromSysfs());

		if (processorMhz >= double(MinPlausibleCpuMHz))
			cpuStr.Appendf(" @ %.1fGHz", processorMhz/1000.0);
		else
			AppendUnknownCpuClock(cpuStr, nominalMHz);
	#else
		u64 hz = 0;
		size_t hzSize = sizeof(hz);
		if (sysctlbyname("hw.cpufrequency_max", &hz, &hzSize, NULL, 0) != 0) // Intel only, apple silicon has neither of these
		{
			hzSize = sizeof(hz);
			if (sysctlbyname("hw.cpufrequency", &hz, &hzSize, NULL, 0) != 0)
				hz = 0;
		}
		processorMhz = double(hz / 1000000);
		if (processorMhz >= double(MinPlausibleCpuMHz))
			cpuStr.Appendf(" @ %.1fGHz", processorMhz/1000.0);
		else
			AppendUnknownCpuClock(cpuStr, nominalMHz);
	#endif
#endif

		cpuStr.Append(TCV(" Arch:")).Append(IsRunningArm() ? TCV("arm64") : TCV("x64"));

		out.Appendf(TC("%s Mem:%ugb"), cpuStr.data, u32(totalMemoryInKilobytes/(1024*1024)));

		#if PLATFORM_WINDOWS
		if (!IsRunningWine())
		{
			DWORD value = 0;
			DWORD valueSize = 4;
			const tchar* fsKey = TC("SYSTEM\\CurrentControlSet\\Control\\FileSystem");
			LSTATUS res = RegGetValueW(HKEY_LOCAL_MACHINE, fsKey, TC("NtfsDisableLastAccessUpdate"), RRF_RT_REG_DWORD, NULL, &value, &valueSize);
			if (res != ERROR_SUCCESS)
			{
				logger.Detail(TC("Failed to retreive ntfs registry key (%i)"), res);
			}
			else
			{
				u32 lastAccessSettingsValue = value & 0xf;
				if (lastAccessSettingsValue == 0 || lastAccessSettingsValue == 2)
					out.Append(TCV(" NtfsLastAccessEnabled"));
			}
			value = 0;
			res = RegGetValueW(HKEY_LOCAL_MACHINE, fsKey, TC("NtfsDisable8dot3NameCreation"), RRF_RT_REG_DWORD, NULL, &value, &valueSize);
			if (res == ERROR_SUCCESS)
				if (value == 0)
					out.Append(TCV(" NtfsShortNamesEnabled"));
		}
		else
		{
			//StringBuffer<> testDir;
			//testDir.Append(m_rootDir).Append(TCV("UbaTestShortNames"));
			//::RemoveDirectory(testDir.data);
			//wchar_t shortName[1024];
			//if (::CreateDirectoryW(testDir.data, NULL))
			//	if (GetShortPathName(testDir.data, shortName, 1024) != 0 && !Contains(shortName, TC("UbaTestShortNames")))
			//		out.Append(TCV(" NtfsShortNamesEnabled"));
		}
		#endif
	}

	bool GetCpuTime(u64& outTotalTime, u64& outIdleTime, u64* outIoWait)
	{
		outTotalTime = 0;
		outIdleTime = 0;
		if (outIoWait)
			*outIoWait = ~0ull;
#if PLATFORM_WINDOWS

		GROUP_AFFINITY originalAffinity {};
		GROUP_AFFINITY newAffinity{};
		static u16 groupCount = GetActiveProcessorGroupCount();
		if (groupCount <= 1)
		{
			u64 idleTime, kernelTime, userTime;
			if (!GetSystemTimes((FILETIME*)&idleTime, (FILETIME*)&kernelTime, (FILETIME*)&userTime))
				return false;
			outIdleTime += idleTime;
			outTotalTime += kernelTime + userTime;
		}
		else
		{
			for (u16 group=0; group!=groupCount; ++group)
			{
				newAffinity.Mask = ~0ull;
				newAffinity.Group = group;
				if (!SetThreadGroupAffinity(GetCurrentThread(), &newAffinity, group == 0 ? &originalAffinity : NULL))
					return false;
				u64 idleTime, kernelTime, userTime;
				if (!GetSystemTimes((FILETIME*)&idleTime, (FILETIME*)&kernelTime, (FILETIME*)&userTime))
					return false;
				outIdleTime += idleTime;
				outTotalTime += kernelTime + userTime;
			}
			if (!SetThreadGroupAffinity(GetCurrentThread(), &originalAffinity, nullptr))
				return false;
		}

#elif PLATFORM_LINUX
		int fd = open("/proc/stat", O_RDONLY | O_CLOEXEC);
		if (fd == -1)
			return false;
		char buffer[512];
		int size = read(fd, buffer, sizeof_array(buffer) - 1);
		close(fd);
		if (size == -1)
			return false;
		buffer[size] = 0;
		char* endl = strchr(buffer, '\n');
		if (!endl)
			return false;
		u64 values[16] = { 0 };
		u32 valueCount = 0;
		*endl = 0;
		char* parsePos = buffer;

		// cpu
		parsePos = strchr(parsePos, ' ');
		if (!parsePos)
			return false;

		while (true)
		{
			// remove spaces
			while (*parsePos && (*parsePos < '0' || *parsePos > '9'))
				++parsePos;
			if (!*parsePos)
				break;
			char* numberStart = parsePos;
			while (*parsePos && *parsePos >= '0' && *parsePos <= '9')
				++parsePos;
			bool isLast = *parsePos == 0;
			*parsePos = 0;
			++parsePos;
			values[valueCount++] = strtoull(numberStart, nullptr, 10);
			if (isLast)
				break;
		}

		// user: normal processes executing in user mode
		// nice: niced processes executing in user mode
		// system: processes executing in kernel mode
		// idle: twiddling thumbs
		// iowait: waiting for I/O to complete
		// irq: servicing interrupts
		// softirq: servicing softirqs
		// steal
		if (valueCount <= 6)
			return false;
		u64 work = values[0] + values[1] + values[2];
		outIdleTime = values[3] + values[4] + values[5] + values[6] + values[7];
		outTotalTime = work + outIdleTime;
		if (outIoWait)
			*outIoWait = values[4];

#else // PLATFORM_MAC
		mach_msg_type_number_t  CpuMsgCount = 0;
		processor_flavor_t CpuInfoType = PROCESSOR_CPU_LOAD_INFO;;
		natural_t CpuCount = 0;
		processor_cpu_load_info_t CpuData;
		host_t host = mach_host_self();
		u64 work = 0;
		int res = host_processor_info(host, CpuInfoType, &CpuCount, (processor_info_array_t *)&CpuData, &CpuMsgCount);
		if(res != KERN_SUCCESS)
			return false;//m_logger.Error(TC("Kernel error: %s"), mach_error_string(res));
		for(int i = 0; i < (int)CpuCount; i++)
		{
			work += CpuData[i].cpu_ticks[CPU_STATE_SYSTEM];
			work += CpuData[i].cpu_ticks[CPU_STATE_USER];
			work += CpuData[i].cpu_ticks[CPU_STATE_NICE];
			outIdleTime += CpuData[i].cpu_ticks[CPU_STATE_IDLE];
		}
		outTotalTime = work + outIdleTime;
#endif
		return true;
	}

	bool g_memoryLockEnabled;

	void SetMemoryWorkingSet(Logger& logger, u64 minWorkingSet)
	{
		if (!SetMemoryWorkingSet(minWorkingSet))
		{
			LogEntryType type = LogEntryType_Detail;
			#if UBA_DEBUG
			type = LogEntryType_Error;
			#endif
			logger.Logf(type, TC("Failed to set memory working set (%s)"), LastErrorToText().data);
			return;
		}

		logger.Detail(TC("MemoryWorkingSet min set to %s"), BytesToText(minWorkingSet).str);
		g_memoryLockEnabled = true;
	}

	void LockMemory(Logger& logger, void* dest, u64 size, const tchar* hint)
	{
		if (!g_memoryLockEnabled)
			return;

		#if PLATFORM_WINDOWS
		if (!VirtualLock(dest, size))
		{
			g_memoryLockEnabled = false;
			LogEntryType type = LogEntryType_Detail;
			#if UBA_DEBUG
			type = LogEntryType_Error;
			#endif
			logger.Logf(type, TC("LockMemory of %s failed for %s (%s)"), BytesToText(size).str, hint, LastErrorToText().data);
		}
		#endif
	}

	#if PLATFORM_WINDOWS
	StringView GetUbaWineModulePath()
	{
		static StringView sv = []()
			{
				static StringBuffer<> dllPath;
				LoggerWithWriter logger(g_consoleLogWriter);
				if (GetDirectoryOfCurrentModule(logger, dllPath))
					dllPath.EnsureEndsWithSlash();
				dllPath.Append(TCV("UbaWine.dll.so"));
				return StringView(dllPath);
			}();
		return sv;
	}
	void* GetUbaWineModule()
	{
		static HMODULE ubaWineModule = []()
			{
				StringView sv = GetUbaWineModulePath();
				HMODULE res = LoadLibraryW(sv.data);
				if (!res)
					LoggerWithWriter(g_consoleLogWriter).Info(TC("Failed to load UbaWine module from %s"), sv.data);
				return res;
			}();
		return ubaWineModule;
	}
	#endif
}
