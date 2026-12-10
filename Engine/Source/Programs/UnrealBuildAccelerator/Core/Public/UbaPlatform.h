// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

#if PLATFORM_WINDOWS
	#define WINDOWS_LEAN_AND_MEAN
	#define NOMINMAX
	#include <ntstatus.h>
	#define WIN32_NO_STATUS
	#define _WINSOCK_DEPRECATED_NO_WARNINGS
	#include <ws2tcpip.h>
	#include <windows.h>

	#if defined( __clang_analyzer__ )
	#define ANALYSIS_NORETURN __attribute__((analyzer_noreturn))
	#elif defined(_MSC_VER)
	#define ANALYSIS_NORETURN __analysis_noreturn
	#else
	#define ANALYSIS_NORETURN // winegcc (UbaWine) builds PLATFORM_WINDOWS code with gcc, which has no SAL
	#endif
#elif UBA_STUB_BUILD
	// Freestanding stub: pure C headers only — anything pulling in <cmath>/<memory>/pthread/libstdc++ must stay behind `#if !UBA_STUB_BUILD`.
	// libc isn't linked; stub provides bodies via raw-syscall wrappers.
	#include <stddef.h>
	#include <stdarg.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <errno.h>
	#include <fcntl.h>
	#include <unistd.h>
	#include <limits.h>
	#include <sys/mman.h>
	#include <sys/stat.h>
	#include <sys/syscall.h>
	#include <time.h>
	#include <atomic>      // UbaSynchronization
	#include <functional>  // hash/equal_to (DirectoryTable)
	#include <utility>     // std::pair
	#define ANALYSIS_NORETURN
	// -ffreestanding strips these from stdlib; shared core references them on dead paths or via stub-local bodies — declare so .cpp compiles.
	// Some toolchains declare them anyway (and clang knows them as builtins), and then this declaration has to carry the same
	// exception specification as the one in stdlib.h or the stub's definitions won't match it
	#if defined(__GLIBC__)
	#define UBA_STUB_LIBC_NOEXCEPT noexcept
	#else
	#define UBA_STUB_LIBC_NOEXCEPT
	#endif
	extern "C" char* getenv(const char* name) UBA_STUB_LIBC_NOEXCEPT;
	extern "C" void* aligned_alloc(size_t alignment, size_t size) UBA_STUB_LIBC_NOEXCEPT;
	extern "C" void free(void* ptr) UBA_STUB_LIBC_NOEXCEPT;
#else
	#include <fcntl.h>
	#include <wchar.h>
	#include <stdio.h>
	#include <stdarg.h>
	#include <math.h>
	#include <string.h>
	#include <sys/mman.h>
	#include <sys/syscall.h>
	#include <sys/socket.h>
	#include <sys/stat.h>
	#include <sys/wait.h>
	#include <unistd.h>
	#include <spawn.h>
	#include <signal.h>

	#if PLATFORM_MAC
	#include <sys/random.h>
    #include <sys/posix_shm.h>
	#include  <mach-o/dyld.h>
	#else
	#include <linux/random.h>
	#include <time.h>
	#include <termios.h>
	#if __has_include(<stropts.h>)
	#include <stropts.h>
	#endif
	#include <sys/select.h>
	#include <sys/ioctl.h>
	#endif

	#define ANALYSIS_NORETURN // __attribute__((analyzer_noreturn))
#endif

#if PLATFORM_CPU_X86_FAMILY
	#include <immintrin.h>
#endif

#define UBA_EXPERIMENTAL 0

#if UBA_DEBUG && defined(_MSC_VER)
	#define UBA_FMT_CHECK(Format, ...) do { if (false) { wprintf(Format, ##__VA_ARGS__); } } while(false)
#else
	#define UBA_FMT_CHECK(Format, ...)
#endif

namespace uba
{
	class StringBufferBase;
	struct BinaryReader;
	struct BinaryWriter;

	#ifndef sizeof_array
	#define	sizeof_array(array) int(sizeof(array)/sizeof(array[0]))
	#endif

	#define UBA_SHIPPING_ASSERT(x) do { if (x) break; uba::UbaAssert(TC(""), __FILE__, __LINE__, #x, true, 543221, nullptr, 0); } while(false)
	#define UBA_SHIPPING_ASSERTF(x, fmt, ...) do { UBA_FMT_CHECK(fmt, ##__VA_ARGS__); if (x) break; uba::StringBuffer<> _buf; _buf.Appendf(fmt, ##__VA_ARGS__); uba::UbaAssert(_buf.data, __FILE__, __LINE__, #x, true, 543221, nullptr, 0); } while(false)

	#if UBA_DEBUG
	#define UBA_ASSERTS_ENABLED 1
	#else
	#define UBA_ASSERTS_ENABLED 0
	#endif

	#if UBA_ASSERTS_ENABLED
	#define UBA_ASSERT(x) UBA_SHIPPING_ASSERT(x)
	#define UBA_ASSERTF(x, fmt, ...) UBA_SHIPPING_ASSERTF(x, fmt, ##__VA_ARGS__)
	#define UBA_ASSERT_MESSAGEBOX 0
	#define UBA_FOR_ASSERT(...) __VA_ARGS__
	inline constexpr bool IsDebug = true;
	#else
	#define UBA_ASSERT(x) do { } while(false)
	#define UBA_ASSERTF(x, ...) do { } while(false)
	#define UBA_ASSERT_MESSAGEBOX 0
	#define UBA_FOR_ASSERT(...)
	inline constexpr bool IsDebug = false;
	#endif

	#define UBA_NOT_IMPLEMENTED(x) UBA_ASSERTF(false, TC("%s not implemented!"), #x);

	u32 GetCallstack(void** outCallstack, u32 callstackCapacity, u32 skipCallstack, void* contextPtr);
	bool WriteCallstackInfo(BinaryWriter& out, u32 skipCallstack, void* context);
	bool WriteCallstackInfo(BinaryWriter& out, void** callstack, u32 callstackCount);
	void WriteAssertInfo(StringBufferBase& out, const tchar* text, const char* file, u32 line, const char* expr, void* context = nullptr);
	ANALYSIS_NORETURN void UbaAssert(const tchar* text, const char* file, u32 line, const char* expr, bool allowTerminate, u32 terminateCode, void* context, u32 skipCallstackCount);
	ANALYSIS_NORETURN void FatalError(u32 code, const tchar* format, ...);
	using CustomAssertHandler = void(const tchar* text, u32 textLen, void* userData);
	void SetCustomAssertHandler(CustomAssertHandler* handler, void* userData);
	bool CreateGuid(Guid& out);
	const char* GetWineVersion();
	bool IsRunningWine();
	bool IsRunningDarling();
	bool IsRunningArm();
	bool IsEscapePressed();

	void Sleep(u32 milliseconds);

	inline void YieldInSpinWait()
	{
	#if PLATFORM_CPU_X86_FAMILY
		_mm_pause();
	#elif PLATFORM_CPU_ARM_FAMILY
		#if !defined(__clang__)
		__yield();
		#else
		__builtin_arm_yield();
		#endif
	#else
		#error YieldInSpinWait() is not implemented on this architecture.
	#endif
	}

	u32 GetUserDefaultUILanguage();
	u32 GetLastError();
	void SetLastError(u32 error);
	bool GetComputerNameW(StringBufferBase& out);
	bool GetOsVersion(StringBufferBase& outPretty, u32& outValue);
	u32 GetCurrentProcessId();

	void AddExceptionHandler();
	void InitMemory();
	bool SetMemoryWorkingSet(u64 minWorkingSet);
	bool UseSemaphoreForLocalEvents();
	bool UseSemaphoreForSharedEvents();

	inline constexpr u64 PageSize = 64 * 1024;

#if PLATFORM_WINDOWS
	inline constexpr bool CaseInsensitiveFs = true;
	inline constexpr tchar PathSeparator = '\\';
	inline constexpr tchar NonPathSeparator = '/';
	inline constexpr u32 MaxPath = 1024;
	inline DWORD ToLow(u64 v) { LARGE_INTEGER li; li.QuadPart = (LONGLONG)v; return li.LowPart; }
	inline LONG ToHigh(u64 v) { LARGE_INTEGER li; li.QuadPart = (LONGLONG)v; return li.HighPart; }
	inline LARGE_INTEGER ToLargeInteger(u64 v) { LARGE_INTEGER li; li.QuadPart = (LONGLONG)v; return li; }
	inline LARGE_INTEGER ToLargeInteger(u32 high, u32 low) { LARGE_INTEGER li; li.HighPart = (LONG)high; li.LowPart = low; return li; }
	inline bool IsDirectory(u32 attributes) { return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0; }
	inline bool IsSymlink(u32 attributes) { return false; };
	inline bool IsExecutable(u32 attributes) { return false; }
	#if defined(_MSC_VER)
	inline tchar* TStrdup(const tchar* s) { return _wcsdup(s); }
	#else
	// winegcc (UbaWine) builds PLATFORM_WINDOWS code against glibc headers without <wchar.h>, so no _wcsdup/wcsdup/wcslen here
	inline tchar* TStrdup(const tchar* s) { size_t len = 0; while (s[len]) ++len; auto d = (tchar*)malloc((len + 1) * sizeof(tchar)); if (d) memcpy(d, s, (len + 1) * sizeof(tchar)); return d; }
	#endif
	#define TStrlen(s) u32(wcslen(s))
	#define TStrchr(a, b) wcschr(a, b)
	#define TStrrchr(a, b) wcsrchr(a, b)
	#define TStrstr(a, b) wcsstr(a, b)
	#define TStrcmp(a, b) wcscmp(a, b)
	#define TSprintf_s swprintf_s
	#define Tvsprintf_s(...) vswprintf_s(__VA_ARGS__)
	#define TStrcpy_s wcscpy_s
	#define TStrcat_s wcscat_s
	#define TFputs fputws
	#define UBA_NOINLINE __declspec(noinline)
	#if UBA_DEBUG
	extern thread_local bool g_expectingAccessViolation;
	#endif
#else
	inline constexpr tchar PathSeparator = '/';
	inline constexpr tchar NonPathSeparator = '\\';
	inline constexpr u32 MaxPath = IsLinux ? 2048 : 1024; // AOSP and similar deep-symlink builds need more headroom; we assert at this limit.
	#define TStrlen(s) u32(strlen(s))
	#define TStrchr(a, b) strchr(a, b)
	#define TStrrchr(a, b) strrchr(a, b)
	#define TStrstr(a, b) strstr(a, b)
	#define TStrcmp(a, b) strcmp(a, b)
	#define TSprintf_s(...) snprintf(__VA_ARGS__)
	#define Tvsprintf_s(a, b, c, d) vsnprintf(a, b, c, d)
	#define TStrcpy_s(a, b, c) strcpy_s(a, b, c)
	#define TStrcat_s(a, b, c) strcat_s(a, b, c)
	#define TFputs fputs
	#define localtime_s(a,b) localtime_r(b,a)
	void strcpy_s(tchar* dest, u64 destCapacity, const tchar* source);
	void strcat_s(tchar* dest, u64 destCapacity, const tchar* source);
	bool GetPhysicallyInstalledSystemMemory(u64& outKb);
	inline u64 FromTimeSpec(const timespec& ts) { return u64(ts.tv_sec) * 10'000'000ull + u64(ts.tv_nsec/100); }
	inline timespec ToTimeSpec(u64 time) { timespec ts; ts.tv_sec = time / 10'000'000ull; ts.tv_nsec = (time - (u64(ts.tv_sec) * 10'000'000ull)) * 100; return ts; }
	inline bool IsDirectory(u32 attributes) { return S_ISDIR(attributes); }
	inline bool IsSymlink(u32 attributes) { return S_ISLNK(attributes); };
	inline bool IsExecutable(u32 attributes) { return (attributes & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0; }
	inline tchar* TStrdup(const tchar* s) { return strdup(s); }
	#if PLATFORM_LINUX
	inline constexpr bool CaseInsensitiveFs = false;
	#define st_atimespec st_atim
	#define st_mtimespec st_mtim
	#define st_ctimespec st_ctim
	#else
	inline constexpr bool CaseInsensitiveFs = false; // This can be true since mac can allow insensitive file system.
	#endif
	#define UBA_NOINLINE __attribute__((noinline))
    #define ERROR_SUCCESS 0
	#define DUPLICATE_SAME_ACCESS 0
#endif // PLATFORM_WINDOWS

	// The architecture this binary was built for. IsRunningArm() reports the machine's, but only on windows.
	// Not IsArmBinary, which is windows-only and would report x64 on arm macs and linux.
	inline constexpr bool IsHostArm = PLATFORM_CPU_ARM_FAMILY != 0;

	inline constexpr ProcessorArchitecture LastProcessorArchitecture = ProcessorArchitecture::Arm64;

	inline constexpr OperatingSystem HostOperatingSystem = IsWindows ? OperatingSystem::Windows : (IsLinux ? OperatingSystem::Linux : OperatingSystem::Mac);
	inline constexpr ProcessorArchitecture HostProcessorArchitecture = IsHostArm ? ProcessorArchitecture::Arm64 : ProcessorArchitecture::X64;

	// Unknown values become Any, which Matches treats as a wildcard, so callers must resolve Any before matching
	inline constexpr OperatingSystem ToOperatingSystem(u8 value) { return value <= u8(LastOperatingSystem) ? OperatingSystem(value) : OperatingSystem::Any; }
	inline constexpr ProcessorArchitecture ToProcessorArchitecture(u8 value) { return value <= u8(LastProcessorArchitecture) ? ProcessorArchitecture(value) : ProcessorArchitecture::Any; }

	inline constexpr bool Matches(OperatingSystem a, OperatingSystem b) { return a == OperatingSystem::Any || b == OperatingSystem::Any || a == b; }
	inline constexpr bool Matches(ProcessorArchitecture a, ProcessorArchitecture b) { return a == ProcessorArchitecture::Any || b == ProcessorArchitecture::Any || a == b; }

	// Mach-O is universal, so a Mac helper launches the host's own paths whatever its architecture
	inline constexpr bool CanRunHostBinaries(OperatingSystem os, ProcessorArchitecture arch)
	{
		return os == HostOperatingSystem && (arch == HostProcessorArchitecture || IsMac);
	}

	inline constexpr const tchar* LexToString(OperatingSystem os)
	{
		switch (os)
		{
		case OperatingSystem::Windows: return TC("Windows");
		case OperatingSystem::Linux: return TC("Linux");
		case OperatingSystem::Mac: return TC("Mac");
		default: return TC("Any");
		}
	}

	inline constexpr const tchar* LexToString(ProcessorArchitecture arch)
	{
		switch (arch)
		{
		case ProcessorArchitecture::X64: return TC("x64");
		case ProcessorArchitecture::Arm64: return TC("arm64");
		default: return TC("Any");
		}
	}

	inline constexpr u32 CrossCapabilityArchCount = u32(LastProcessorArchitecture);
	inline constexpr u32 CrossCapabilityBitCount = u32(LastOperatingSystem) * CrossCapabilityArchCount;
	static_assert(CrossCapabilityBitCount <= sizeof(CrossCapabilities) * 8, "CrossCapabilities is too narrow for the OperatingSystem/ProcessorArchitecture enums");
	inline constexpr CrossCapabilities AllCrossCapabilities = CrossCapabilities((1u << CrossCapabilityBitCount) - 1);

	// Any is a concrete "no kind" here rather than the wildcard Matches treats it as, so it yields no bit at all
	inline constexpr CrossCapabilities MakeCrossCapability(OperatingSystem os, ProcessorArchitecture arch)
	{
		if (os == OperatingSystem::Any || arch == ProcessorArchitecture::Any)
			return 0;
		return CrossCapabilities(1u << ((u32(os) - 1) * CrossCapabilityArchCount + (u32(arch) - 1)));
	}
	inline constexpr bool HasCrossCapability(CrossCapabilities caps, OperatingSystem os, ProcessorArchitecture arch)
	{
		CrossCapabilities bit = MakeCrossCapability(os, arch);
		return bit != 0 && (caps & bit) != 0;
	}

	// Every kind CanRunHostBinaries accepts, which on a mac is both architectures rather than just the host's
	inline constexpr CrossCapabilities MakeHostCrossCapabilities()
	{
		CrossCapabilities caps = 0;
		for (u32 arch = 1; arch <= u32(LastProcessorArchitecture); ++arch)
			if (CanRunHostBinaries(HostOperatingSystem, ProcessorArchitecture(arch)))
				caps |= MakeCrossCapability(HostOperatingSystem, ProcessorArchitecture(arch));
		return caps;
	}
	inline constexpr CrossCapabilities HostCrossCapabilities = MakeHostCrossCapabilities();

	// Both predicates scan every os, so a set differing on both axes at once reports true for both. That is
	// deliberate: such a helper only polls the both-axes queue, and a one-axis answer would strand the set.
	inline constexpr bool HasCrossArchitectureCapability(CrossCapabilities caps)
	{
		for (u32 os = 1; os <= u32(LastOperatingSystem); ++os)
			for (u32 arch = 1; arch <= u32(LastProcessorArchitecture); ++arch)
			{
				// Same test the helper is classified by in PopProcessNoLock, or the two disagree about a universal Mac helper
				if (ProcessorArchitecture(arch) == HostProcessorArchitecture || CanRunHostBinaries(OperatingSystem(os), ProcessorArchitecture(arch)))
					continue;
				if (HasCrossCapability(caps, OperatingSystem(os), ProcessorArchitecture(arch)))
					return true;
			}
		return false;
	}
	inline constexpr bool HasCrossPlatformCapability(CrossCapabilities caps)
	{
		for (u32 os = 1; os <= u32(LastOperatingSystem); ++os)
			for (u32 arch = 1; arch <= u32(LastProcessorArchitecture); ++arch)
				if (OperatingSystem(os) != HostOperatingSystem && HasCrossCapability(caps, OperatingSystem(os), ProcessorArchitecture(arch)))
					return true;
		return false;
	}
}
