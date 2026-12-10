// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/ManualPipe.h"

#include "Misc/ScopeExit.h"
#include "Tasks/TaskPrivate.h"

namespace UE::Tasks
{
	uint64 FManualPipe::PumpImpl(uint64 MaxTasks, UE::FTimeout Timeout)
	{
		// Single-consumer contract: TryLock fails iff another thread is already inside
		// the pump, or this thread re-entered Pump from inside a task body. checkf fires
		// fatally in dev. In shipping (checkf compiled out) we fall through to Lock() so
		// the pumps serialize instead of corrupting MpscQueue / TaskCount state.
		const bool bAcquiredImmediately = PumpLock.TryLock();
		checkf(bAcquiredImmediately,
			TEXT("FManualPipe '%s': concurrent or recursive Pump detected. FManualPipe is single-consumer."),
			DebugName);
		if (!bAcquiredImmediately)
		{
			PumpLock.Lock();
		}
		ON_SCOPE_EXIT { PumpLock.Unlock(); };

		uint64 Count = 0;
		Private::FTaskBase* Task = nullptr;
		// Timeout.IsExpired() short-circuits cheaply for FTimeout::Never() (see Timeout.h),
		// so the no-deadline pump path doesn't pay for FPlatformTime::Cycles64 per iteration.
		while (Count < MaxTasks && !Timeout.IsExpired() && ReadyQueue.Dequeue(Task))
		{
			// Run the task body on the calling thread, then release the internal scheduler
			// reference. This mirrors what FTaskBase::TryUnlock does for inline tasks: the
			// LowLevelTask was never actually picked up by the worker pool, so its Deleter
			// (which would normally release the internal ref) hasn't fired. Cancelling the
			// LowLevelTask here triggers the same release path.
			Task->TryExecuteTask();
			Task->ReleaseInternalReference();
			TaskCount.fetch_sub(1, std::memory_order_release);
			++Count;
		}
		return Count;
	}

	uint64 FManualPipe::PumpUntilIdle()
	{
		return PumpImpl(TNumericLimits<uint64>::Max(), UE::FTimeout::Never());
	}

	uint64 FManualPipe::Pump(int32 MaxTasks)
	{
		const uint64 Limit = (MaxTasks < 0) ? TNumericLimits<uint64>::Max() : static_cast<uint64>(MaxTasks);
		return PumpImpl(Limit, UE::FTimeout::Never());
	}

	uint64 FManualPipe::Pump(UE::FTimeout Timeout)
	{
		return PumpImpl(TNumericLimits<uint64>::Max(), Timeout);
	}
}
