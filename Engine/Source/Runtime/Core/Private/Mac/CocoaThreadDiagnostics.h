// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "HAL/PlatformTime.h"

#include <atomic>

namespace UE::Mac::Private
{

// These values are serialized in crash reports. Keep existing values stable.
enum class ECocoaThreadCallPhase : uint8
{
	None = 0,
	Scheduling = 1,
	Waking = 2,
	Pumping = 3,
	Waiting = 4,
	Completing = 5,
};

enum class ECocoaThreadWaitMode : uint8
{
	None = 0,
	Default = 1,
	Modal = 2,
	EventTracking = 3,
	UnrealNil = 4,
	UnrealShow = 5,
	UnrealResize = 6,
	UnrealFullscreen = 7,
	UnrealClose = 8,
	UnrealIME = 9,
	Other = 10,
};

// Signal handlers must not acquire locks when reading dispatch state.
static_assert(std::atomic<uint64>::is_always_lock_free);
inline thread_local std::atomic<uint64> GCocoaThreadCallState{0};
inline thread_local std::atomic<uint64> GCocoaThreadCallStartCycles{0};

/** Snapshot of this thread's innermost cross-thread Cocoa dispatch, not the destination thread's state. */
struct FCocoaThreadCallSnapshot
{
	uint64 Value = 0;
	uint64 StartCycles = 0;

	uint32 GetDepth() const
	{
		return uint32(Value >> 32);
	}

	ECocoaThreadCallPhase GetPhase() const
	{
		return ECocoaThreadCallPhase(Value & 0xff);
	}

	bool IsMainThreadTarget() const
	{
		return (Value & (uint64(1) << 8)) != 0;
	}

	bool IsSynchronous() const
	{
		return (Value & (uint64(1) << 9)) != 0;
	}

	ECocoaThreadWaitMode GetWaitMode() const
	{
		return ECocoaThreadWaitMode((Value >> 16) & 0xff);
	}

	/** Elapsed time since synchronous dispatch entry, or -1 if timing is unavailable. */
	double GetWaitSeconds(uint64 CurrentCycles) const
	{
		if (GetDepth() == 0 || !IsSynchronous() || StartCycles == 0 || CurrentCycles < StartCycles)
		{
			return -1.0;
		}
		return FPlatformTime::ToSeconds64(CurrentCycles - StartCycles);
	}
};

/** Read on the reporting thread before crash handling can reenter Cocoa dispatch. */
inline FCocoaThreadCallSnapshot CaptureCocoaThreadCallState()
{
	return {GCocoaThreadCallState.load(std::memory_order_relaxed), GCocoaThreadCallStartCycles.load(std::memory_order_relaxed)};
}

inline void PublishCocoaThreadCallState(uint64 State, uint64 StartCycles)
{
	// A signal interrupting this pair update may read either dispatch, but must not use the other's timestamp.
	GCocoaThreadCallStartCycles.store(0, std::memory_order_relaxed);
	std::atomic_signal_fence(std::memory_order_seq_cst);
	GCocoaThreadCallState.store(State, std::memory_order_relaxed);
	std::atomic_signal_fence(std::memory_order_seq_cst);
	GCocoaThreadCallStartCycles.store(StartCycles, std::memory_order_relaxed);
}

/** Restores the outer dispatch when pumping Cocoa events reenters MainThreadCall/GameThreadCall. */
class FCocoaThreadCallScope
{
public:
	FCocoaThreadCallScope(bool bMainThreadTarget, bool bWait, ECocoaThreadWaitMode WaitMode)
		: SavedState(CaptureCocoaThreadCallState())
		, State((uint64(SavedState.GetDepth() + 1) << 32)
			| (uint64(bMainThreadTarget) << 8)
			| (uint64(bWait) << 9)
			| (uint64(bWait ? WaitMode : ECocoaThreadWaitMode::None) << 16)
			| uint64(ECocoaThreadCallPhase::Scheduling))
	{
		PublishCocoaThreadCallState(State, bWait ? FPlatformTime::Cycles64() : 0);
	}

	~FCocoaThreadCallScope()
	{
		PublishCocoaThreadCallState(SavedState.Value, SavedState.StartCycles);
	}

	FCocoaThreadCallScope(const FCocoaThreadCallScope&) = delete;
	FCocoaThreadCallScope& operator=(const FCocoaThreadCallScope&) = delete;

	void SetPhase(ECocoaThreadCallPhase Phase)
	{
		State = (State & ~uint64(0xff)) | uint64(Phase);
		GCocoaThreadCallState.store(State, std::memory_order_relaxed);
	}

private:
	FCocoaThreadCallSnapshot SavedState;
	uint64 State;
};

}
