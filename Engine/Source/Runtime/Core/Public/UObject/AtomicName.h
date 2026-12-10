// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

#include <atomic>

/**
 * An atomically published FName, preserving both display casing and the numeric suffix.
 * Load acquires and Store releases a single lock-free 64-bit value. Neither operation
 * inserts name-pool entries or takes a lock, including when numbers are outlined.
 * Like other atomics, construction/destruction must not overlap accesses to this object.
 */
class FAtomicName
{
public:
	/** Constant-initialized to NAME_None without accessing the name pool. */
	constexpr FAtomicName() = default;

	explicit FAtomicName(FName InitialValue)
		: Value(Pack(InitialValue))
	{
	}

	FAtomicName(const FAtomicName&) = delete;
	FAtomicName& operator=(const FAtomicName&) = delete;

	/** Returns a complete snapshot by value. Multiple loads need not return the same name. */
	[[nodiscard]] FName Load() const
	{
		const uint64 Snapshot = Value.load(std::memory_order_acquire);
		const FNameEntryId DisplayId = FNameEntryId::FromUnstableInt(uint32(Snapshot));
		FName Result;
#if WITH_CASE_PRESERVING_NAME
		Result.DisplayIndex = DisplayId;
#endif
#if UE_FNAME_OUTLINE_NUMBER
		// These are the original, potentially numbered entries. Do not resolve and re-intern them.
#if WITH_CASE_PRESERVING_NAME
		Result.ComparisonIndex = FNameEntryId::FromUnstableInt(uint32(Snapshot >> 32));
#else
		Result.ComparisonIndex = DisplayId;
#endif
#else
		// Display entries retain their immutable comparison ID. Avoid the pool entirely for None.
		Result.ComparisonIndex = DisplayId ? FName::GetComparisonIdFromDisplayId(DisplayId) : DisplayId;
		Result.Number = uint32(Snapshot >> 32);
#endif
		return Result;
	}

	/** Publishes a name whose pool entries have already been constructed. */
	void Store(FName NewValue)
	{
		Value.store(Pack(NewValue), std::memory_order_release);
	}

private:
	static uint64 Pack(FName Name)
	{
		uint64 Packed = Name.GetDisplayIndexInternal().ToUnstableInt();
#if UE_FNAME_OUTLINE_NUMBER
#if WITH_CASE_PRESERVING_NAME
		Packed |= uint64(Name.GetComparisonIndexInternal().ToUnstableInt()) << 32;
#endif
#else
		Packed |= uint64(Name.Number) << 32;
#endif
		return Packed;
	}

	static_assert(std::atomic<uint64>::is_always_lock_free, "FAtomicName requires lock-free 64-bit atomics");
	std::atomic<uint64> Value{0};
};
