// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Windows/WindowsPlatformTLS.h"

#if WITH_EXTENDED_TLS

#include "Logging/StructuredLog.h"
#include "CoreGlobals.h"
#include "Templates/UnrealTemplate.h"

#include <AtomicQueue.h>

namespace WindowsPlatformTLS_Private
{
	// called on thread exit if the thread has ever set TLS value
	// TlsValue: a value set to PrimarySlot
	void OnThreadExit(void* TlsValue)
	{
		check(GetPrimarySlot() < GenericPlatformTLS_Private::MaxSlots);

#if DO_CHECK
		void* TlsValueLocal = Windows::FlsGetValue(GetPrimarySlot());
		checkf(TlsValue == TlsValueLocal, TEXT("%p - %p"), TlsValue, TlsValueLocal);
#endif

		Windows::FlsSetValue(GetPrimarySlot(), nullptr); // clear the value otherwise this function will be called again

		if (TlsValue)
		{
			FGenericPlatformTLS::GetSingleton().FreeThreadStorage((void**)TlsValue);
		}
	}

	void** AllocThreadStorage()
	{
		void** ThreadStorage = FGenericPlatformTLS::GetSingleton().AllocThreadStorage();
		Windows::FlsSetValue(GetPrimarySlot(), ThreadStorage);
		return ThreadStorage;
	}
	
	uint32 GetPrimarySlot()
	{
		static uint32 Key = [] {
			return Windows::FlsAlloc(&OnThreadExit);
		}();

		return Key;
	}
}

uint32 FWindowsPlatformTLS::AllocTlsSlot()
{
	uint32 Result;
	if (GetSingleton().TryAllocSlot(Result))
	{
		return Result;
	}
	UE_LOGFMT(LogCore, Fatal, "Maximum number of TlsSlots (PLATFORM_MAX_NUM_TLS_SLOTS == {MaxSlots}) exceeded when calling AllocTlsSlot.",
			  GenericPlatformTLS_Private::MaxSlots);
}

void FWindowsPlatformTLS::FreeTlsSlot(uint32 SlotIndex)
{
	checkf(SlotIndex < GenericPlatformTLS_Private::MaxSlots, TEXT("Invalid TLS slot index %u"), SlotIndex);

	GetSingleton().FreeSlot(SlotIndex);
}

#endif
