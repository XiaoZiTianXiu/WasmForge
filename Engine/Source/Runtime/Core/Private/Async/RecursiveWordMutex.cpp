// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/RecursiveWordMutex.h"
#include "HAL/PlatformTLS.h"

namespace UE
{

bool FRecursiveWordMutex::IsLockedByCurrentThread() const
{
	const uint32 CurrentThreadId = FPlatformTLS::GetCurrentThreadId();
	return ThreadId.load(std::memory_order_relaxed) == CurrentThreadId;
}

bool FRecursiveWordMutex::TryLock()
{
	const uint32 CurrentThreadId = FPlatformTLS::GetCurrentThreadId();
	if (ThreadId.load(std::memory_order_relaxed) == CurrentThreadId)
	{
		++RecursionCount;
		return true;
	}
	else if (Mutex.TryLock())
	{
		ThreadId.store(CurrentThreadId, std::memory_order_relaxed);
		return true;
	}
	return false;
}

void FRecursiveWordMutex::Lock()
{
	const uint32 CurrentThreadId = FPlatformTLS::GetCurrentThreadId();
	if (ThreadId.load(std::memory_order_relaxed) == CurrentThreadId)
	{
		++RecursionCount;
	}
	else
	{
		Mutex.Lock();
		ThreadId.store(CurrentThreadId, std::memory_order_relaxed);
	}
}

void FRecursiveWordMutex::Unlock()
{
	if (RecursionCount > 0)
	{
		--RecursionCount;
	}
	else
	{
		ThreadId.store(0, std::memory_order_relaxed);
		Mutex.Unlock();
	}
}

} // UE
