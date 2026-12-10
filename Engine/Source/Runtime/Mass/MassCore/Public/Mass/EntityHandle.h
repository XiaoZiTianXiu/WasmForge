// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntityHandle.generated.h"

/**
 * A handle to a Mass entity. An entity is used in conjunction with the FMassEntityManager
 * for the current world and can contain lightweight fragments.
 */
USTRUCT(BlueprintType)
struct alignas(8) FMassEntityHandle
{
	GENERATED_BODY()

	FMassEntityHandle() = default;
	FMassEntityHandle(const int32 InIndex, const int32 InSerialNumber)
		: Index(InIndex), SerialNumber(InSerialNumber)
	{
	}

	UPROPERTY(VisibleAnywhere, Category = "Mass|Debug", Transient)
	int32 Index = 0;

	UPROPERTY(VisibleAnywhere, Category = "Mass|Debug", Transient)
	int32 SerialNumber = 0;

	bool operator==(const FMassEntityHandle Other) const
	{
		return Index == Other.Index && SerialNumber == Other.SerialNumber;
	}

	bool operator!=(const FMassEntityHandle Other) const
	{
		return !operator==(Other);
	}

	/** Has meaning only for sorting purposes */
	bool operator<(const FMassEntityHandle Other) const
	{
		return Index < Other.Index;
	}

	/** Note that this function is merely checking if Index and SerialNumber are set. There's no way to validate if
	 *  these indicate a valid entity in an EntitySubsystem without asking the system. */
	bool IsSet() const
	{
		return Index != 0 && SerialNumber != 0;
	}

	inline bool IsValid() const
	{
		return IsSet();
	}

	void Reset()
	{
		Index = SerialNumber = 0;
	}

	/**
	 * Allows the entity handle to be shared anonymously as a single uint64.
	 *
	 * Bit layout: low 32 bits = Index, high 32 bits = SerialNumber.
	 * This contract is now expressed directly in code (no reinterpret_cast / endian
	 * dependence) so any future change to the on-disk packing scheme is a localised
	 * edit to this function and FromNumber().
	 */
	uint64 AsNumber() const
	{
		return (static_cast<uint64>(static_cast<uint32>(SerialNumber)) << 32) | static_cast<uint32>(Index);
	}
	/** Reconstruct the entity handle from a uint64 produced by AsNumber(). See AsNumber() for the bit-layout contract. */
	static FMassEntityHandle FromNumber(uint64 Value)
	{
		return FMassEntityHandle(
			static_cast<int32>(static_cast<uint32>(Value & 0xFFFFFFFFu)),
			static_cast<int32>(static_cast<uint32>(Value >> 32))
		);
	}

	friend uint32 GetTypeHash(const FMassEntityHandle Entity)
	{
		return HashCombine(Entity.Index, Entity.SerialNumber);
	}

	friend FString LexToString(const FMassEntityHandle Entity)
	{
		return Entity.DebugGetDescription();
	}

	FString DebugGetDescription() const
	{
		return FString::Printf(TEXT("i: %d sn: %d"), Index, SerialNumber);
	}
};

static_assert(sizeof(FMassEntityHandle) == sizeof(uint64), "Expected FMassEntityHandle to be convertible to a 64-bit integer value, so size needs to be 8 bytes.");
static_assert(alignof(FMassEntityHandle) == sizeof(uint64), "Expected FMassEntityHandle to be convertible to a 64-bit integer value, so alignment needs to be 8 bytes.");
