// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Built with the actual freestanding stub objects by UBA_STUB_TEST=1 DetoursStatic/Build.sh.
// No libc: using the regular UbaTest runtime would test its GetLastError implementation.
#if defined(UBA_STUB_BUILD) && UBA_STUB_BUILD && defined(__x86_64__)
#include "UbaFileMapping.h"
#include "UbaPlatform.h"
#include "UbaLinuxRawSyscall.h"
#include <asm/unistd.h>
#include <errno.h>

using namespace uba;

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (false)

extern "C" int UbaStaticStubTestMain()
{
	constexpr u64 pageSize = 4096;
	constexpr u64 size = 3 * pageSize;
	long fd = RawSyscall3(__NR_memfd_create, (long)"stub-last-error", 0, 0);
	CHECK(fd >= 0);
	CHECK(RawSyscall3(__NR_ftruncate, fd, size, 0) == 0);
	long address = RawSyscall6(__NR_mmap, 0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(address > 0);
	auto* occupied = (u8*)address;
	for (u64 i = 0; i != size; ++i)
		occupied[i] = 0x5a;

	FileMappingHandle handle(FileMappingMemfdFlag | (u64(RawSyscall0(__NR_getpid)) << 32) | 1);
	for (u32 page = 0; page != 3; ++page)
	{
		handle.shmFd = (int)RawSyscall1(__NR_dup, fd);
		CHECK(handle.shmFd >= 0);
		// Exercise the same fixed-address mapping path as the directory snapshot.
		CHECK(!FileMapping_MapFromHost2(handle, pageSize, 0, MemoryMapType_CopyOnWrite,
			occupied + page * pageSize, "SnapshotCollision"));
		CHECK(GetLastError() == EEXIST);
		CHECK(RawSyscall1(__NR_close, handle.shmFd) == -EBADF); // The mapping call consumes the duplicate.
		for (u64 i = 0; i != size; ++i)
			CHECK(occupied[i] == 0x5a);
	}

	// A failed snapshot must still allow an ordinary mapping of the same backing.
	handle.shmFd = (int)RawSyscall1(__NR_dup, fd);
	CHECK(handle.shmFd >= 0);
	u8* mapped = FileMapping_MapFromHost2(handle, pageSize, 0, MemoryMapType_CopyOnWrite, nullptr, "Fallback");
	CHECK(mapped && mapped[0] == 0);
	mapped[0] = 0x7b;
	CHECK(RawSyscall3(__NR_munmap, (long)mapped, pageSize, 0) == 0);
	handle.shmFd = (int)RawSyscall1(__NR_dup, fd);
	CHECK(handle.shmFd >= 0);
	mapped = FileMapping_MapFromHost2(handle, pageSize, 0, MemoryMapType_ReadOnly, nullptr, "Backing");
	CHECK(mapped && mapped[0] == 0);
	CHECK(RawSyscall3(__NR_munmap, (long)mapped, pageSize, 0) == 0);

	// A child must acquire its own TLS header rather than use the inherited owner's error.
	SetLastError(EACCES);
	long child = RawSyscall0(__NR_fork);
	CHECK(child >= 0);
	if (!child)
	{
		CHECK(GetLastError() == 0);
		SetLastError(ENOENT);
		CHECK(GetLastError() == ENOENT);
		return 0;
	}
	int status = -1;
	CHECK(RawSyscall6(__NR_wait4, child, (long)&status, 0, 0, 0, 0) == child);
	CHECK(status == 0 && GetLastError() == EACCES);
	CHECK(RawSyscall3(__NR_munmap, address, size, 0) == 0);
	CHECK(RawSyscall1(__NR_close, fd) == 0);
	return 0;
}

__asm__(".global UbaStaticStubTestStart\n"
	"UbaStaticStubTestStart:\n"
	"andq $-16, %rsp\n"
	"call UbaStaticStubTestMain\n"
	"movl %eax, %edi\n"
	"movl $231, %eax\n" // exit_group
	"syscall\n"
	"ud2\n");
#endif
