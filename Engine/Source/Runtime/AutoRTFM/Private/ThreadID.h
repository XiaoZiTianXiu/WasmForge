// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if (defined(__AUTORTFM) && __AUTORTFM)

#include "AutoRTFM.h"

#include "BuildMacros.h"

#if AUTORTFM_PLATFORM_WINDOWS
#include <cstdint>
#else
#include <thread>
#endif

#include <atomic>

namespace AutoRTFM
{

// A unique identifier for a thread of execution.
// Constructed as FThreadID::Invalid.
struct AUTORTFM_OPEN FThreadID final
{
#if AUTORTFM_PLATFORM_WINDOWS
	using BackingType = uint32_t;
#else
	using BackingType = std::thread::id;
#endif

	// An invalid thread identifier.
	UE_AUTORTFM_API static const FThreadID Invalid;

	// Returns the currently executing thread's unique identifier.
	UE_AUTORTFM_API static FThreadID GetCurrent();

#if AUTORTFM_PLATFORM_WINDOWS
	FThreadID() : Value(0) {}
#else
	FThreadID() = default;
#endif

	FThreadID(BackingType ID) : Value(ID) {}
	FThreadID(FThreadID& Other) : Value(Other.Value.load(std::memory_order_relaxed)) {}
	FThreadID(FThreadID&& Other) : Value(Other.Value.load(std::memory_order_relaxed)) {}

	FThreadID& operator=(const FThreadID& Other)
	{
		Value.store(Other.Value.load(std::memory_order_relaxed), std::memory_order_relaxed);
		return *this;
	}

	inline bool operator==(const FThreadID& Other) const
	{
		return Value.load(std::memory_order_relaxed) == Other.Value.load(std::memory_order_relaxed);
	}

	inline bool operator!=(const FThreadID& Other) const
	{
		return Value.load(std::memory_order_relaxed) != Other.Value.load(std::memory_order_relaxed);
	}

	std::atomic<BackingType> Value;
};

}  // namespace AutoRTFM

#endif  // (defined(__AUTORTFM) && __AUTORTFM)
