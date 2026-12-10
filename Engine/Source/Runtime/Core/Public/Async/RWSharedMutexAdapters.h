// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE
{
	template<typename RWMutexType>
	struct TSharedToRWMutexAdapter : RWMutexType
	{
		UE_REWRITE void LockShared()
		{
			RWMutexType::ReadLock();
		}

		UE_REWRITE void UnlockShared()
		{
			RWMutexType::ReadUnlock();
		}

		UE_REWRITE void Lock()
		{
			RWMutexType::WriteLock();
		}

		UE_REWRITE void Unlock()
		{
			RWMutexType::WriteUnlock();
		}

		UE_REWRITE bool TryLockShared()
		{
			return RWMutexType::TryReadLock();
		}

		UE_REWRITE bool TryLock()
		{
			return RWMutexType::TryWriteLock();
		}

		// We don't want to expose the inherited RW lock methods so we
		// remove them from the public API of the adapter struct.
		void ReadLock() = delete;
		void ReadUnlock() = delete;
		void WriteLock() = delete;
		void WriteUnlock() = delete;
		bool TryReadLock() = delete;
		bool TryWriteLock() = delete;
	};

	template<typename SharedMutexType>
	struct TRWToSharedMutexAdapter : SharedMutexType
	{
		UE_REWRITE void ReadLock()
		{
			SharedMutexType::LockShared();
		}

		UE_REWRITE void ReadUnlock()
		{
			SharedMutexType::UnlockShared();
		}

		UE_REWRITE void WriteLock()
		{
			SharedMutexType::Lock();
		}

		UE_REWRITE void WriteUnlock()
		{
			SharedMutexType::Unlock();
		}

		UE_REWRITE bool TryReadLock()
		{
			return SharedMutexType::TryLockShared();
		}

		UE_REWRITE bool TryWriteLock()
		{
			return SharedMutexType::TryLock();
		}

		// We don't want to expose the inherited shared lock methods so we
		// remove them from the public API of the adapter struct.
		void LockShared() = delete;
		void UnlockShared() = delete;
		void Lock() = delete;
		void Unlock() = delete;
		bool TryLockShared() = delete;
		bool TryLock() = delete;
	};
}
