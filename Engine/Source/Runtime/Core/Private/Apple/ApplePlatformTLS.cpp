// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Apple/ApplePlatformTLS.h"

#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#elif PLATFORM_IOS
#include "IOS/IOSSystemIncludes.h"
#endif

#include "Logging/StructuredLog.h"
#include "CoreGlobals.h"

uint32 FApplePlatformTLS::GetCurrentThreadId()
{
	return (uint32)pthread_mach_thread_np(pthread_self());
}

#if WITH_EXTENDED_TLS

#include "Templates/UnrealTemplate.h"

#include <AtomicQueue.h>

namespace ApplePlatformTLS_Private
{
	void OnThreadExit(void* TlsValue)
	{
		if (TlsValue)
		{
			FGenericPlatformTLS::GetSingleton().FreeThreadStorage((void**)TlsValue);
		}
	}

	void** AllocThreadStorage()
	{
		void** ThreadStorage = FGenericPlatformTLS::GetSingleton().AllocThreadStorage();
		pthread_setspecific(GetPrimarySlot(), ThreadStorage);
		return ThreadStorage;
	}

	uint32 GetPrimarySlot()
	{
		static pthread_key_t Key = [] {
			pthread_key_t K;
			int Result = pthread_key_create(&K, &OnThreadExit);
			check(Result == 0);
			return K;
		}();
		return Key;
	}
}

uint32 FApplePlatformTLS::AllocTlsSlot()
{
	uint32 Result;
	if (GetSingleton().TryAllocSlot(Result))
	{
		return Result;
	}
	UE_LOGFMT(LogCore, Fatal, "Maximum number of TlsSlots (PLATFORM_MAX_NUM_TLS_SLOTS == {MaxSlots}) exceeded when calling AllocTlsSlot.",
			  GenericPlatformTLS_Private::MaxSlots);
}

void FApplePlatformTLS::FreeTlsSlot(uint32 SlotIndex)
{
	checkf(SlotIndex < GenericPlatformTLS_Private::MaxSlots, TEXT("Invalid TLS slot index %u"), SlotIndex);

	GetSingleton().FreeSlot(SlotIndex);
}

#endif
