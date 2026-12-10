// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericPlatformProcess.h"
#include "HAL/LowLevelMemTracker.h"
#include "ProfilingDebugging/MemoryTrace.h"
#include "Windows/WindowsSystemIncludes.h"

/**
 * Windows implementation — extends FGenericMemoryHooks with the MSVC CRT
 * extensions (_msize/_recalloc/_expand and the _aligned_* /_aligned_offset_*
 * family) and the Win32 Heap functions. Used as the State argument to
 * FPlatformProcess::HookDllAllocators and as the value produced by
 * TAllocatorHooks<&State>::Value.
 */
struct FPlatformMemoryHooks : public FGenericMemoryHooks
{
	// MSVC CRT extensions (no portable equivalents — Linux/glibc has differently-named analogs).
	size_t (*msize_fn)                  (void*)                                 = nullptr;
	void*  (*recalloc_fn)               (void*, size_t, size_t)                 = nullptr;
	void*  (*expand_fn)                 (void*, size_t)                         = nullptr;
	void*  (*aligned_malloc_fn)         (size_t, size_t)                        = nullptr;
	void   (*aligned_free_fn)           (void*)                                 = nullptr;
	void*  (*aligned_realloc_fn)        (void*, size_t, size_t)                 = nullptr;
	size_t (*aligned_msize_fn)          (void*, size_t, size_t)                 = nullptr;
	void*  (*aligned_recalloc_fn)       (void*, size_t, size_t, size_t)         = nullptr;
	void*  (*aligned_offset_malloc_fn)  (size_t, size_t, size_t)                = nullptr;
	void*  (*aligned_offset_realloc_fn) (void*, size_t, size_t, size_t)         = nullptr;
	void*  (*aligned_offset_recalloc_fn)(void*, size_t, size_t, size_t, size_t) = nullptr;

	// Win32 Heap APIs.
	void* /* LPVOID */ (WINAPI* HeapAlloc_fn)  (void* /* HANDLE */, unsigned long /* DWORD */, SIZE_T)                     = nullptr;
	int32 /* BOOL */   (WINAPI* HeapFree_fn)   (void* /* HANDLE */, unsigned long /* DWORD */, void* /* LPVOID */)         = nullptr;
	void* /* LPVOID */ (WINAPI* HeapReAlloc_fn)(void* /* HANDLE */, unsigned long /* DWORD */, void* /* LPVOID */, SIZE_T) = nullptr;
	SIZE_T             (WINAPI* HeapSize_fn)   (void* /* HANDLE */, unsigned long /* DWORD */, const void* /* LPCVOID */)  = nullptr;
};

namespace UE::DllAllocHook
{
	/**
	 * Record an allocation in both the LLM tracker (drives the "Memory Tags"
	 * pane in Insights) and the MemoryTrace stream (drives "Investigations").
	 * The LLM_SCOPE_BYNAME push is what lets MemoryTrace pick up our tag for
	 * the trace event — Investigations reads the active scope, not the FName
	 * we pass to OnLowLevelAlloc.
	 */
	template <FPlatformMemoryHooks* S>
	FORCEINLINE void TrackAlloc(void* P, SIZE_T N, uint32 Alignment = 16)
	{
		if (!P)
		{
			return;
		}
		LLM_SCOPE_BYNAME(S->Tag);
		LLM_IF_ENABLED(FLowLevelMemTracker::Get().OnLowLevelAlloc(ELLMTracker::Default, P, N, S->Tag, ELLMAllocType::System));
		MemoryTrace_Alloc(reinterpret_cast<uint64>(P), N, Alignment, EMemoryTraceRootHeap::SystemMemory);
	}

	FORCEINLINE void TrackFree(void* P)
	{
		if (!P)
		{
			return;
		}
		LLM_IF_ENABLED(FLowLevelMemTracker::Get().OnLowLevelFree(ELLMTracker::Default, P, ELLMAllocType::System));
		MemoryTrace_Free(reinterpret_cast<uint64>(P), EMemoryTraceRootHeap::SystemMemory);
	}

	/**
	 * Record a realloc. Uses MemoryTrace_ReallocFree / MemoryTrace_ReallocAlloc
	 * to preserve the lifetime link between old and new allocations in
	 * Investigations (rather than two unrelated Free + Alloc events).
	 */
	template <FPlatformMemoryHooks* S>
	FORCEINLINE void TrackRealloc(void* OldP, void* NewP, SIZE_T NewSize, uint32 Alignment = 16)
	{
		if (NewP)
		{
			if (OldP)
			{
				LLM_IF_ENABLED(FLowLevelMemTracker::Get().OnLowLevelFree(ELLMTracker::Default, OldP, ELLMAllocType::System));
				MemoryTrace_ReallocFree(reinterpret_cast<uint64>(OldP), EMemoryTraceRootHeap::SystemMemory);
			}
			LLM_SCOPE_BYNAME(S->Tag);
			LLM_IF_ENABLED(FLowLevelMemTracker::Get().OnLowLevelAlloc(ELLMTracker::Default, NewP, NewSize, S->Tag, ELLMAllocType::System));
			MemoryTrace_ReallocAlloc(reinterpret_cast<uint64>(NewP), NewSize, Alignment, EMemoryTraceRootHeap::SystemMemory);
		}
		else if (OldP && NewSize == 0)
		{
			TrackFree(OldP);
		}
		// else: realloc failed (OldP still live). No events.
	}

	// --- malloc family (fields inherited from FGenericMemoryHooks) ---------
	template <FPlatformMemoryHooks* S>
	void* Hook_malloc(size_t N)
	{
		void* P = S->malloc_fn(N);
		TrackAlloc<S>(P, N);
		return P;
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_calloc(size_t C, size_t Sz)
	{
		void* P = S->calloc_fn(C, Sz);
		TrackAlloc<S>(P, C * Sz);
		return P;
	}

	template <FPlatformMemoryHooks* S>
	void Hook_free(void* P)
	{
		TrackFree(P);
		S->free_fn(P);
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_realloc(void* P, size_t N)
	{
		void* Q = S->realloc_fn(P, N);
		TrackRealloc<S>(P, Q, N);
		return Q;
	}

	template <FPlatformMemoryHooks* S>
	size_t Hook_msize(void* P)
	{
		return S->msize_fn(P);
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_recalloc(void* P, size_t C, size_t Sz)
	{
		void* Q = S->recalloc_fn(P, C, Sz);
		TrackRealloc<S>(P, Q, C * Sz);
		return Q;
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_expand(void* P, size_t N)
	{
		void* Q = S->expand_fn(P, N);
		if (Q)
		{
			// _expand never relocates — Q == P on success. Update size only.
			TrackRealloc<S>(P, Q, N);
		}
		return Q;
	}

	// --- aligned family ----------------------------------------------------
	template <FPlatformMemoryHooks* S>
	void* Hook_aligned_malloc(size_t N, size_t A)
	{
		void* P = S->aligned_malloc_fn(N, A);
		TrackAlloc<S>(P, N, static_cast<uint32>(A));
		return P;
	}

	template <FPlatformMemoryHooks* S>
	void Hook_aligned_free(void* P)
	{
		TrackFree(P);
		S->aligned_free_fn(P);
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_aligned_realloc(void* P, size_t N, size_t A)
	{
		void* Q = S->aligned_realloc_fn(P, N, A);
		TrackRealloc<S>(P, Q, N, static_cast<uint32>(A));
		return Q;
	}

	template <FPlatformMemoryHooks* S>
	size_t Hook_aligned_msize(void* P, size_t A, size_t O)
	{
		return S->aligned_msize_fn(P, A, O);
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_aligned_recalloc(void* P, size_t C, size_t Sz, size_t A)
	{
		void* Q = S->aligned_recalloc_fn(P, C, Sz, A);
		TrackRealloc<S>(P, Q, C * Sz, static_cast<uint32>(A));
		return Q;
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_aligned_offset_malloc(size_t N, size_t A, size_t O)
	{
		void* P = S->aligned_offset_malloc_fn(N, A, O);
		TrackAlloc<S>(P, N, static_cast<uint32>(A));
		return P;
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_aligned_offset_realloc(void* P, size_t N, size_t A, size_t O)
	{
		void* Q = S->aligned_offset_realloc_fn(P, N, A, O);
		TrackRealloc<S>(P, Q, N, static_cast<uint32>(A));
		return Q;
	}

	template <FPlatformMemoryHooks* S>
	void* Hook_aligned_offset_recalloc(void* P, size_t C, size_t Sz, size_t A, size_t O)
	{
		void* Q = S->aligned_offset_recalloc_fn(P, C, Sz, A, O);
		TrackRealloc<S>(P, Q, C * Sz, static_cast<uint32>(A));
		return Q;
	}

	// --- Win32 Heap (fields added by FPlatformMemoryHooks on Windows) ------
	template <FPlatformMemoryHooks* S>
	void* /* LPVOID */ WINAPI Hook_HeapAlloc(void* /* HANDLE */ H, unsigned long /* DWORD */ F, SIZE_T N)
	{
		void* /* LPVOID */ P = S->HeapAlloc_fn(H, F, N);
		TrackAlloc<S>(P, N);
		return P;
	}

	template <FPlatformMemoryHooks* S>
	int32 /* BOOL */ WINAPI Hook_HeapFree(void* /* HANDLE */ H, unsigned long /* DWORD */ F, void* /* LPVOID */ P)
	{
		TrackFree(P);
		return S->HeapFree_fn(H, F, P);
	}

	template <FPlatformMemoryHooks* S>
	void* /* LPVOID */ WINAPI Hook_HeapReAlloc(void* /* HANDLE */ H, unsigned long /* DWORD */ F, void* /* LPVOID */ P, SIZE_T N)
	{
		void* /* LPVOID */ Q = S->HeapReAlloc_fn(H, F, P, N);
		TrackRealloc<S>(P, Q, N);
		return Q;
	}

	template <FPlatformMemoryHooks* S>
	SIZE_T WINAPI Hook_HeapSize(void* /* HANDLE */ H, unsigned long /* DWORD */ F, const void* /* LPCVOID */ P)
	{
		return S->HeapSize_fn(H, F, P);
	}
} // namespace UE::DllAllocHook

/**
 * Convenience helper. Instantiates all 19 thunk templates against one state
 * pointer and aggregates them into a FPlatformMemoryHooks value populated
 * with thunk addresses (Tag default-initialised to NAME_None). The caller
 * seeds their state with this value before calling HookDllAllocators:
 *
 *     static FPlatformMemoryHooks GState = TAllocatorHooks<&GState>::Value;
 *     FPlatformProcess::HookDllAllocators(Handle, LLM_TAG_NAME(MyTag), GState);
 */
template <FPlatformMemoryHooks* StatePtr>
struct TAllocatorHooks
{
	inline static const FPlatformMemoryHooks Value = {
		{
			// FGenericMemoryHooks base subobject: Tag + portable C-standard thunks
			NAME_None,
			&UE::DllAllocHook::Hook_malloc<StatePtr>,
			&UE::DllAllocHook::Hook_calloc<StatePtr>,
			&UE::DllAllocHook::Hook_realloc<StatePtr>,
			&UE::DllAllocHook::Hook_free<StatePtr>,
		},
		// MSVC CRT extension thunks
		&UE::DllAllocHook::Hook_msize<StatePtr>,
		&UE::DllAllocHook::Hook_recalloc<StatePtr>,
		&UE::DllAllocHook::Hook_expand<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_malloc<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_free<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_realloc<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_msize<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_recalloc<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_offset_malloc<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_offset_realloc<StatePtr>,
		&UE::DllAllocHook::Hook_aligned_offset_recalloc<StatePtr>,
		// Win32 Heap thunks
		&UE::DllAllocHook::Hook_HeapAlloc<StatePtr>,
		&UE::DllAllocHook::Hook_HeapFree<StatePtr>,
		&UE::DllAllocHook::Hook_HeapReAlloc<StatePtr>,
		&UE::DllAllocHook::Hook_HeapSize<StatePtr>,
	};
};
