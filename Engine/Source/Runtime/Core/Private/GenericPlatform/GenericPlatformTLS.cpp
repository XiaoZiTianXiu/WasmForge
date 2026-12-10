// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenericPlatform/GenericPlatformTLS.h"

#if WITH_EXTENDED_TLS
#include "CoreGlobals.h"
#include "Logging/StructuredLog.h"
#include "Misc/AssertionMacros.h"
#include "HAL/UnrealMemory.h"


void** FGenericPlatformTLS::FStorage::GetThreadStorage(uint32 ThreadIndex)
{
	check(ThreadIndex < GenericPlatformTLS_Private::MaxThreads);
	return Buffer[ThreadIndex];
}

uint32 FGenericPlatformTLS::FStorage::GetThreadIndex(void** ThreadStorage)
{
	uint32 ThreadIndex = uint32((ThreadStorage - *Buffer) / GenericPlatformTLS_Private::MaxSlots);
	check(ThreadIndex < GenericPlatformTLS_Private::MaxThreads);
	return ThreadIndex;
}

void FGenericPlatformTLS::FStorage::ResetSlot(uint32 SlotIndex)
{
	for (uint32 ThreadIndex = 0; ThreadIndex != GenericPlatformTLS_Private::MaxThreads; ++ThreadIndex)
	{
		Buffer[ThreadIndex][SlotIndex] = nullptr;
	}
}

void FGenericPlatformTLS::FStorage::ResetThread(uint32 ThreadIndex)
{
	FMemory::Memzero(Buffer[ThreadIndex], GenericPlatformTLS_Private::MaxSlots * sizeof(void*));
}

void** FGenericPlatformTLS::FSingleton::AllocThreadStorage()
{
	uint32 ThreadIndex;
	if (Threads.TryAlloc(ThreadIndex))
	{
		void** ThreadStorage = Storage.GetThreadStorage(ThreadIndex);
		Storage.ResetThread(ThreadIndex);
		return ThreadStorage;
	}
	// Note that when LowLevelMemTracker is enabled, any thread using Unreal's memory allocators call AllocTlsSlot,
	// so this is equivalent to too many threads created that use Unreal code.
	UE_LOGFMT(LogCore, Fatal,
		"Maximum number of Threads exceeded, for threads that use FPlatformTLS::AllocTlsSlot. (PLATFORM_MAX_NUM_THREADS_WITH_TLS_SLOTS == {MaxThreads}) exceeded when calling AllocThreadStorage.",
		GenericPlatformTLS_Private::MaxThreads);
}

void FGenericPlatformTLS::FSingleton::FreeThreadStorage(void** ThreadStorage)
{
	uint32 ThreadIndex = Storage.GetThreadIndex(ThreadStorage);
	Threads.Free(ThreadIndex);
}

uint32 FGenericPlatformTLS::FSingleton::AllocSlot()
{
	return Slots.Alloc();
}

uint32 FGenericPlatformTLS::FSingleton::TryAllocSlot(uint32& OutIndex)
{
	return Slots.TryAlloc(OutIndex);
}

void FGenericPlatformTLS::FSingleton::FreeSlot(uint32 SlotIndex)
{
	Storage.ResetSlot(SlotIndex);
	Slots.Free(SlotIndex);
}

#endif
