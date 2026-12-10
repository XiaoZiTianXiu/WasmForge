// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================================
	ApplePlatformTLS.h: Apple platform TLS (Thread local storage and thread ID) functions
==============================================================================================*/

#pragma once
#include "GenericPlatform/GenericPlatformTLS.h"
#include "CoreTypes.h"

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8

#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#elif PLATFORM_IOS
#include "IOS/IOSSystemIncludes.h"
#endif

#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8



#include "Misc/AssertionMacros.h"

#if WITH_EXTENDED_TLS
// Implements the dynamic TLS system outlined in GenericPlatformTLS for Mac
namespace ApplePlatformTLS_Private
{
	// a single OS TLS slot that is used to store the thread storage
	CORE_API uint32 GetPrimarySlot();
	CORE_API void** AllocThreadStorage();
}
#endif

/**
* Apple implementation of the TLS OS functions
**/
struct CORE_API FApplePlatformTLS : public FGenericPlatformTLS
{
	/**
	 * Returns the currently executing thread's id
	 */
	static uint32 GetCurrentThreadId(void);

	/**
	 * Allocates a thread local store slot
	 */
#if WITH_EXTENDED_TLS
	static uint32 AllocTlsSlot(void);
#else
	UE_FORCEINLINE_HINT static uint32 AllocTlsSlot(void)
	{
		pthread_key_t SlotKey = 0;
		if (pthread_key_create(&SlotKey, NULL) != 0)
		{
			SlotKey = InvalidTlsSlot;
		}
		return SlotKey;
	}
#endif

	/**
	 * Sets a value in the specified TLS slot
	 *
	 * @param SlotIndex the TLS index to store it in
	 * @param Value the value to store in the slot
	 */
	static inline void SetTlsValue(uint32 SlotIndex, void* Value)
	{
#if WITH_EXTENDED_TLS
		using namespace ApplePlatformTLS_Private;

		checkf(SlotIndex < GenericPlatformTLS_Private::MaxSlots, TEXT("Invalid slot index %u"), SlotIndex);

		void** ThreadStorage = (void**)pthread_getspecific(GetPrimarySlot());
		if (ThreadStorage == nullptr)
		{
			ThreadStorage = AllocThreadStorage();
		}
		ThreadStorage[SlotIndex] = Value;
#else
		pthread_setspecific((pthread_key_t)SlotIndex, Value);
#endif
	}

	/**
	 * Reads the value stored at the specified TLS slot
	 *
	 * @return the value stored in the slot
	 */
	static inline void* GetTlsValue(uint32 SlotIndex)
	{
#if WITH_EXTENDED_TLS
		checkf(SlotIndex < GenericPlatformTLS_Private::MaxSlots, TEXT("Invalid slot index %u"), SlotIndex);

		void** ThreadStorage = (void**)pthread_getspecific(ApplePlatformTLS_Private::GetPrimarySlot());
		return ThreadStorage ? ThreadStorage[SlotIndex] : nullptr;
#else
		return pthread_getspecific((pthread_key_t)SlotIndex);
#endif
	}

	/**
	 * Frees a previously allocated TLS slot
	 *
	 * @param SlotIndex the TLS index to store it in
	 */
#if WITH_EXTENDED_TLS
	static void FreeTlsSlot(uint32 SlotIndex);
#else
	UE_FORCEINLINE_HINT static void FreeTlsSlot(uint32 SlotIndex)
	{
		pthread_key_delete((pthread_key_t)SlotIndex);
	}
#endif
};

typedef FApplePlatformTLS FPlatformTLS;
