// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// LD_PRELOAD shim for wineserver on hosts with more than 64 logical processors.
//
// wineserver keeps thread affinity as a 64-bit mask whose default is all ones, and it
// applies that mask with sched_setaffinity() for every new thread and for the first
// thread of every child process (server/thread.c, set_thread_affinity). On a machine
// with more than 64 logical CPUs the "no restriction" default therefore becomes
// "CPUs 0-63": every Wine thread, and every process UBA spawns through Wine, ends up
// confined to the first 64 CPUs. On SMT parts those are the physical cores without
// their siblings.
//
// Preloaded into wineserver only:
//     LD_PRELOAD=/path/UbaWineServerAffinity.so wineserver -p
// it rewrites a request for exactly CPUs 0-63 into "all online CPUs". Under Wine that
// mask can only ever mean "everything", since Wine cannot express a 65th CPU, so the
// rewrite is safe for any caller. Every other mask is passed through unchanged.

#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <sched.h>
#include <stddef.h>
#include <unistd.h>

typedef int (*sched_setaffinity_fn)(pid_t, size_t, const cpu_set_t*);

static int IsExactlyFirst64(size_t cpusetsize, const cpu_set_t* mask)
{
	for (size_t i = 0; i < 64; ++i)
		if (!CPU_ISSET_S(i, cpusetsize, mask))
			return 0;
	for (size_t i = 64; i < cpusetsize * 8; ++i)
		if (CPU_ISSET_S(i, cpusetsize, mask))
			return 0;
	return 1;
}

int sched_setaffinity(pid_t pid, size_t cpusetsize, const cpu_set_t* mask)
{
	static sched_setaffinity_fn real;
	static long cpuCount;
	if (!real)
	{
		real = (sched_setaffinity_fn)dlsym(RTLD_NEXT, "sched_setaffinity");
		cpuCount = sysconf(_SC_NPROCESSORS_ONLN);
	}
	if (!real)
	{
		errno = ENOSYS;
		return -1;
	}

	if (cpuCount > 64 && mask && cpusetsize >= 8 && IsExactlyFirst64(cpusetsize, mask))
	{
		size_t fullSize = CPU_ALLOC_SIZE(cpuCount);
		cpu_set_t* full = CPU_ALLOC(cpuCount);
		if (!full)
			return real(pid, cpusetsize, mask);
		CPU_ZERO_S(fullSize, full);
		for (long i = 0; i < cpuCount; ++i)
			CPU_SET_S(i, fullSize, full);
		int ret = real(pid, fullSize, full);
		CPU_FREE(full);
		return ret;
	}

	return real(pid, cpusetsize, mask);
}
