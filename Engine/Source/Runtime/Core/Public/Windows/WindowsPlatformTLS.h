// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformTLS.h"
#include "Windows/WindowsSystemIncludes.h"

#include "Misc/AssertionMacros.h"

#if WITH_EXTENDED_TLS

// Implements the dynamic TLS system outlined in GenericPlatformTLS for Windows
namespace WindowsPlatformTLS_Private
{
	// a single OS TLS slot that is used to store the thread storage
	CORE_API uint32 GetPrimarySlot();
	CORE_API void** AllocThreadStorage();
}

#endif

/**
 * Windows implementation of the TLS OS functions.
 */
struct FWindowsPlatformTLS
	: public FGenericPlatformTLS
{
	/**
	 * Returns the currently executing thread's identifier.
	 *
	 * @return The thread identifier.
	 */
	static UE_FORCEINLINE_HINT uint32 GetCurrentThreadId(void)
	{
		return Windows::GetCurrentThreadId();
	}

	/**
	 * Allocates a thread local store slot.
	 *
	 * @return The index of the allocated slot.
	 */
#if WITH_EXTENDED_TLS
	CORE_API static uint32 AllocTlsSlot();
#else
	UE_FORCEINLINE_HINT static uint32 AllocTlsSlot()
	{
		return Windows::TlsAlloc();
	}

#endif

	/**
	 * Frees a previously allocated TLS slot
	 *
	 * @param SlotIndex the TLS index to store it in
	 */
#if WITH_EXTENDED_TLS
	CORE_API static void FreeTlsSlot(uint32 SlotIndex);
#else
	UE_FORCEINLINE_HINT static void FreeTlsSlot(uint32 SlotIndex)
	{
		Windows::TlsFree(SlotIndex);
	}
#endif

	/**
	 * Sets a value in the specified TLS slot.
	 *
	 * @param SlotIndex the TLS index to store it in.
	 * @param Value the value to store in the slot.
	 */
	static inline void SetTlsValue(uint32 SlotIndex, void* Value)
	{
#if WITH_EXTENDED_TLS
		checkf(SlotIndex < GenericPlatformTLS_Private::MaxSlots, TEXT("Invalid slot index %u"), SlotIndex);

		using namespace WindowsPlatformTLS_Private;

		void** ThreadStorage = (void**)Windows::FlsGetValue(GetPrimarySlot());
		if (ThreadStorage == 0)
		{
			ThreadStorage = AllocThreadStorage();
		}
		ThreadStorage[SlotIndex] = Value;
#else
		Windows::TlsSetValue(SlotIndex, Value);
#endif
	}

	/**
	 * Reads the value stored at the specified TLS slot.
	 *
	 * @param SlotIndex The index of the slot to read.
	 * @return The value stored in the slot.
	 */
	static inline void* GetTlsValue(uint32 SlotIndex)
	{
#if WITH_EXTENDED_TLS
		checkf(SlotIndex < GenericPlatformTLS_Private::MaxSlots, TEXT("Invalid slot index %u"), SlotIndex);
	
		void** ThreadStorage = (void**)Windows::FlsGetValue(WindowsPlatformTLS_Private::GetPrimarySlot());
		return ThreadStorage ? ThreadStorage[SlotIndex] : nullptr;
#else
		return Windows::TlsGetValue(SlotIndex);
#endif
	}
};


typedef FWindowsPlatformTLS FPlatformTLS;
