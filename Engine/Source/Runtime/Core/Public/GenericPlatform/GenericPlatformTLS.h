// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"


// Custom cross-platform dynamic TLS implementation because we hit OS TLS slot limit on many platforms.
// Compile-time defined num slot and num thread limits.
// Allocating and freeing slots can be contended, getting and setting a slot value is fast but has an additional indirection compared with OS TLS.
// Memory footprint is (roughly): MaxSlots * 4B + MaxThreads * 4B + MaxSlots * MaxThreads * 8B

#if WITH_EXTENDED_TLS
#include "AtomicQueue.h"

namespace GenericPlatformTLS_Private
{
	inline constexpr uint32 MaxSlots = PLATFORM_MAX_NUM_TLS_SLOTS; // how many slots are available
	inline constexpr uint32 MaxThreads = PLATFORM_MAX_NUM_THREADS_WITH_TLS_SLOTS; // how many threads can use TLS
}
#endif

/**
 * It should be possible to provide a generic implementation as long as a threadID is provided. We don't do that yet.
 */
struct FGenericPlatformTLS
{
	static const uint32 InvalidTlsSlot = 0xFFFFFFFF;

	/**
	 * Return false if this is an invalid TLS slot
	 * @param SlotIndex the TLS index to check
	 * @return true if this looks like a valid slot
	 */
	static UE_FORCEINLINE_HINT bool IsValidTlsSlot(uint32 SlotIndex)
	{
		return SlotIndex != InvalidTlsSlot;
	}
	
#if WITH_EXTENDED_TLS
	// lock-free container for indices in the range [0..Size)
	template<uint32 Size>
	class TIndices
	{
	public:
		TIndices()
		{
			// initially all indices are available
			for (uint32 i = 0; i != Size; ++i)
			{
				// `0` is a special value for AtomicQueue, shift away from it
				Queue.push(i + 1);
			}
		}

		uint32 Alloc()
		{
			return Queue.pop() - 1;
		}
		
		bool TryAlloc(uint32& OutIndex)
		{
			if (!Queue.try_pop(OutIndex))
			{
				return false;
			}
			OutIndex -= 1;
			return true;
		}

		void Free(uint32 Value)
		{
			Queue.push(Value + 1);
		}

	private:
		atomic_queue::AtomicQueue<uint32, Size> Queue;
	};

	class FStorage
	{
	public:
		void** GetThreadStorage(uint32 ThreadIndex);
		uint32 GetThreadIndex(void** ThreadStorage);

		void ResetSlot(uint32 SlotIndex);
		void ResetThread(uint32 ThreadIndex);

	private:
		void* Buffer[GenericPlatformTLS_Private::MaxThreads][GenericPlatformTLS_Private::MaxSlots]; // compile-time zero initialized
	};

	class FSingleton
	{
	public:
		void** AllocThreadStorage();

		void FreeThreadStorage(void** ThreadStorage);

		uint32 AllocSlot();
		
		uint32 TryAllocSlot(uint32& OutIndex);
		
		void FreeSlot(uint32 SlotIndex);

		TIndices<GenericPlatformTLS_Private::MaxSlots> Slots;
		TIndices<GenericPlatformTLS_Private::MaxThreads> Threads;
		FStorage Storage;
	};

	static FSingleton& GetSingleton()
	{
		static FSingleton Singleton;
		return Singleton;
	}
#endif

#if 0 // provided for reference
	/**
	 * Returns the currently executing thread's id
	 */
	static UE_FORCEINLINE_HINT uint32 GetCurrentThreadId(void)
	{
	}

	/**
	 * Allocates a thread local store slot
	 */
	static UE_FORCEINLINE_HINT uint32 AllocTlsSlot(void)
	{
	}

	/**
	 * Sets a value in the specified TLS slot
	 *
	 * @param SlotIndex the TLS index to store it in
	 * @param Value the value to store in the slot
	 */
	static UE_FORCEINLINE_HINT void SetTlsValue(uint32 SlotIndex,void* Value)
	{
	}

	/**
	 * Reads the value stored at the specified TLS slot
	 *
	 * @return the value stored in the slot
	 */
	static UE_FORCEINLINE_HINT void* GetTlsValue(uint32 SlotIndex)
	{
	}

	/**
	 * Frees a previously allocated TLS slot
	 *
	 * @param SlotIndex the TLS index to store it in
	 */
	static UE_FORCEINLINE_HINT void FreeTlsSlot(uint32 SlotIndex)
	{
	}
#endif
};
