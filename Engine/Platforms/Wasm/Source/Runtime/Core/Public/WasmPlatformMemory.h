// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Memory on Wasm. FMallocAnsi over the link's malloc (emmalloc by default); stats from the wasm heap: its ceiling (the link's
// maximum, or a smaller page-fixed memory) and what the module has claimed (the heap's size, or sbrk's top in a page-fixed
// memory); GetMemoryUsedFast is sbrk's top; no virtual memory (BinnedAllocFromOS is an aligned malloc, so the binned
// allocators are not used).

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformMemory.h"

struct FPlatformMemoryStats : public FGenericPlatformMemoryStats
{
};

struct FWasmPlatformMemory : public FGenericPlatformMemory
{
	static CORE_API void Init();
	static CORE_API class FMalloc* BaseAllocator();
	static CORE_API FPlatformMemoryStats GetStats();
	/** sbrk's top: static data, the browser main thread's stack and what the allocator has taken (equal to the claimed size
	 *  GetStats reports only in a page-fixed memory). Lock-free, with no free-list walk, so per-frame readers can call it (the
	 *  Fast contract; the generic version calls GetStats, which walks emmalloc's free lists under its lock). On this platform
	 *  stat unit's Mem row is its only visible reader. Against GetStats().UsedPhysical: when the link's -sMALLOC is exactly
	 *  emmalloc (the default; GetStats reads emmalloc's counters only then) that is the allocator's in-use bytes, and this
	 *  figure sits above it by the free blocks, the static data and the stack; for any other -sMALLOC it is the claimed
	 *  size (the heap's size, at or above this figure, or this figure itself in a page-fixed memory). It does not decrease,
	 *  because nothing in this link calls malloc_trim or emmalloc_trim. stat unitmax and the CSV's PhysicalUsedMB show
	 *  UsedPhysical. */
	static CORE_API uint64 GetMemoryUsedFast();
	static CORE_API const FPlatformMemoryConstants& GetConstants();
	static CORE_API bool PageProtect(void* const Ptr, const SIZE_T Size, const bool bCanRead, const bool bCanWrite);
	static CORE_API void* BinnedAllocFromOS(SIZE_T Size);
	static CORE_API void BinnedFreeToOS(void* Ptr, SIZE_T Size);
	/**
	 * Ends the program with an out-of-memory error; never returns and never waits. Replaces the generic version, which reports
	 * once inside a function-local static's initializer: on the web the first caller leaves that initializer through a
	 * JavaScript exception (the fatal error's abort), so the static's guard stays pending and every later caller waited on it
	 * forever; when that was the browser main thread the page froze without its error card (UE-412389).
	 * The first caller (an atomic flag) sets the OOM statics and, off the browser main thread, reports as the generic version
	 * does: the log's panic mode, the backup pool, the memory stats, the out-of-memory delegate, then the fatal error "Ran out
	 * of memory allocating ...". On the browser main thread, which must not wait for another thread (the log, the allocator's
	 * stats and the delegates can), it ends the page at once with that error. Any later caller, on any thread (the first one's
	 * own report running out of memory too included), ends the page at once with the first caller's error once that caller has
	 * stored it (a bounded spin covers the few instructions between its claim and its stores); a later caller that finds the
	 * first one stopped inside that window ends the page with its own error rather than wait.
	 * Any thread may call it, the browser main thread included (the WebGPU RHI's out-of-memory stop).
	 */
	[[noreturn]] static CORE_API void OnOutOfMemory(uint64 Size, uint32 Alignment);

	/** The backup pool the generic out-of-memory handler frees before its fatal error, so that the crash context for the page's
	 *  crash report (WasmPlatformCrashContext.cpp) can still be serialized: 2 MiB, taken at Init */
	static uint32 GetBackMemoryPoolSize()
	{
		return 2 * 1024 * 1024;
	}
	/**
	 * The same stop for an out-of-memory error with no allocation size: the graphics device reported it (the WebGPU RHI's
	 * uncaptured out-of-memory error). It ends the page with "Ran out of memory: the graphics device reported it is out of
	 * memory (no allocation size)." instead of a size of 0; the first-caller rule and the report are OnOutOfMemory's, and a
	 * later caller of either prints the first error, this cause included.
	 */
	[[noreturn]] static CORE_API void OnGraphicsOutOfMemory();

private:
	/** OnOutOfMemory and OnGraphicsOutOfMemory: Cause is null for a sized error, else a static literal that is the whole message */
	[[noreturn]] static void EndWithOutOfMemory(uint64 Size, uint32 Alignment, const char* Cause);

public:

	/**
	 * WebAssembly has no virtual memory: a "reservation" is one aligned malloc of the whole size, and commit and decommit do
	 * nothing. Only the few users that need the type unconditionally (FVirtualStackAllocator) see it:
	 * PLATFORM_HAS_FPlatformVirtualMemoryBlock stays 0, so the binned and linear allocators use their malloc fallbacks.
	 */
	class FPlatformVirtualMemoryBlock : public FBasicVirtualMemoryBlock
	{
	public:
		FPlatformVirtualMemoryBlock() {}
		FPlatformVirtualMemoryBlock(void* InPtr, uint32 InVMSizeDivVirtualSizeAlignment)
			: FBasicVirtualMemoryBlock(InPtr, InVMSizeDivVirtualSizeAlignment)
		{
		}
		FPlatformVirtualMemoryBlock(const FPlatformVirtualMemoryBlock& Other) = default;
		FPlatformVirtualMemoryBlock& operator=(const FPlatformVirtualMemoryBlock& Other) = default;

		void Commit(size_t InOffset, size_t InSize) {}
		void Decommit(size_t InOffset, size_t InSize) {}
		CORE_API void FreeVirtual();
		void CommitByPtr(void* InPtr, size_t InSize) {}
		void DecommitByPtr(void* InPtr, size_t InSize) {}
		void Commit() {}
		void Decommit() {}
		size_t GetActualSize() const { return size_t(VMSizeDivVirtualSizeAlignment) * GetVirtualSizeAlignment(); }

		static CORE_API FPlatformVirtualMemoryBlock AllocateVirtual(size_t Size, size_t InAlignment = FPlatformVirtualMemoryBlock::GetVirtualSizeAlignment());
		static size_t GetCommitAlignment() { return 65536; }
		static size_t GetVirtualSizeAlignment() { return 65536; }
	};
};

typedef FWasmPlatformMemory FPlatformMemory;
