// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// TLS through pthread keys; thread ids from Emscripten's pthread_self (the thread's control block address in the wasm
// heap, unique per live thread).

#pragma once

#include "CoreTypes.h"
#include "WasmSystemIncludes.h" // IWYU pragma: export
#include "Misc/AssertionMacros.h"
#include "GenericPlatform/GenericPlatformTLS.h"

struct FWASMTLS : public FGenericPlatformTLS
{
	static inline uint32 GetCurrentThreadId(void)
	{
		return static_cast<uint32>(pthread_self());
	}

	static void ClearThreadIdTLS(void)
	{
	}

	static uint32 AllocTlsSlot(void)
	{
		pthread_key_t Key = 0;
		if (pthread_key_create(&Key, nullptr) != 0)
		{
			return static_cast<uint32>(INDEX_NONE);
		}
		if (static_cast<uint32>(Key) == static_cast<uint32>(INDEX_NONE))
		{
			pthread_key_t NewKey = 0;
			const int SecondKeyAllocResult = pthread_key_create(&NewKey, nullptr);
			pthread_key_delete(Key);
			if (SecondKeyAllocResult != 0)
			{
				return static_cast<uint32>(INDEX_NONE);
			}
			Key = NewKey;
		}
		return static_cast<uint32>(Key);
	}

	static UE_FORCEINLINE_HINT void SetTlsValue(uint32 SlotIndex, void* Value)
	{
		pthread_setspecific(static_cast<pthread_key_t>(SlotIndex), Value);
	}

	static UE_FORCEINLINE_HINT void* GetTlsValue(uint32 SlotIndex)
	{
		return pthread_getspecific(static_cast<pthread_key_t>(SlotIndex));
	}

	static UE_FORCEINLINE_HINT void FreeTlsSlot(uint32 SlotIndex)
	{
		pthread_key_delete(static_cast<pthread_key_t>(SlotIndex));
	}
};

typedef FWASMTLS FPlatformTLS;
