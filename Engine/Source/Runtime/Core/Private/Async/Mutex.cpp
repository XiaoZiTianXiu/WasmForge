// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/Mutex.h"

#include "Async/IntrusiveMutex.h"

namespace UE
{

struct FMutex::FParams
{
	constexpr static uint8 IsLockedFlag = FMutex::IsLockedFlag;
	constexpr static uint8 MayHaveWaitingLockFlag = FMutex::MayHaveWaitingLockFlag;
};

FORCENOINLINE void FMutex::LockSlow()
{
	TIntrusiveMutex<FParams>::LockLoop(State);
}

FORCENOINLINE void FMutex::WakeWaitingThread()
{
	TIntrusiveMutex<FParams>::WakeWaitingThread(State);
}

} // UE
