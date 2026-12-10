// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "Mass/EntityHandle.h"

UE_DISABLE_OPTIMIZATION_SHIP

//----------------------------------------------------------------------//
// FMassEntityHandle::AsNumber() / FromNumber() bit-layout tests
//
// AsNumber() promises a documented contract: low 32 bits = Index, high 32
// bits = SerialNumber. These tests lock that contract in independently of
// the implementation strategy (shift packing, union, memcpy, ...). The
// assertions verify the exact uint64 pattern, not just round-trip equality:
// a buggy implementation that paired AsNumber with a matching-but-wrong
// FromNumber could still round-trip while violating the contract.
//----------------------------------------------------------------------//

namespace FMassEntityHandleTest
{

namespace
{
	// Reference packing: independent of FMassEntityHandle::AsNumber() so a bug
	// in AsNumber doesn't hide behind a matching bug in this expectation.
	uint64 MakeExpectedNumber(int32 Index, int32 SerialNumber)
	{
		const uint64 Lo = static_cast<uint64>(static_cast<uint32>(Index));
		const uint64 Hi = static_cast<uint64>(static_cast<uint32>(SerialNumber));
		return Lo | (Hi << 32);
	}
}

struct FEntityHandle_AsNumber_BitLayout : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Distinct, non-zero halves so any drop or swap of Index/SerialNumber
		// produces a different uint64.
		const FMassEntityHandle Handle(static_cast<int32>(0xCAFEBABE), static_cast<int32>(0xDEADBEEF));
		const uint64 Number = Handle.AsNumber();

		AITEST_EQUAL("Low 32 bits of AsNumber() must equal Index"
			, static_cast<uint32>(Number & 0xFFFFFFFFu), static_cast<uint32>(0xCAFEBABE));
		AITEST_EQUAL("High 32 bits of AsNumber() must equal SerialNumber"
			, static_cast<uint32>(Number >> 32), static_cast<uint32>(0xDEADBEEF));
		AITEST_EQUAL("AsNumber() must match the documented bit layout (Hi=SerialNumber, Lo=Index)"
			, Number, MakeExpectedNumber(static_cast<int32>(0xCAFEBABE), static_cast<int32>(0xDEADBEEF)));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_AsNumber_BitLayout, "System.Mass.EntityHandle.AsNumber_BitLayout");

struct FEntityHandle_FromNumber_BitLayout : FAITestBase
{
	virtual bool InstantTest() override
	{
		const uint64 Packed = MakeExpectedNumber(0x12345678, static_cast<int32>(0xFEDCBA98));
		const FMassEntityHandle Handle = FMassEntityHandle::FromNumber(Packed);

		AITEST_EQUAL("FromNumber() must extract Index from low 32 bits"
			, Handle.Index, static_cast<int32>(0x12345678));
		AITEST_EQUAL("FromNumber() must extract SerialNumber from high 32 bits"
			, Handle.SerialNumber, static_cast<int32>(0xFEDCBA98));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_FromNumber_BitLayout, "System.Mass.EntityHandle.FromNumber_BitLayout");

struct FEntityHandle_RoundTrip : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Multiple representative values: zero halves, all-ones, sign-bit set, asymmetric.
		const FMassEntityHandle Cases[] =
		{
			FMassEntityHandle(0, 0),
			FMassEntityHandle(1, 1),
			FMassEntityHandle(0x7FFFFFFF, 0x7FFFFFFF),
			FMassEntityHandle(static_cast<int32>(0x80000000), static_cast<int32>(0x80000000)),
			FMassEntityHandle(-1, -1),
			FMassEntityHandle(42, static_cast<int32>(0xDEADBEEF)),
			FMassEntityHandle(static_cast<int32>(0xCAFEBABE), 7),
		};

		for (const FMassEntityHandle& Original : Cases)
		{
			const uint64 Number = Original.AsNumber();
			const FMassEntityHandle Restored = FMassEntityHandle::FromNumber(Number);
			AITEST_EQUAL("FromNumber(AsNumber(h)) must restore Index", Restored.Index, Original.Index);
			AITEST_EQUAL("FromNumber(AsNumber(h)) must restore SerialNumber", Restored.SerialNumber, Original.SerialNumber);
			// Inverse direction: AsNumber(FromNumber(v)) must preserve the uint64 verbatim.
			// Catches a buggy FromNumber that silently zeroes one half (which the struct-side
			// equality check above would still accept, since the loss would be symmetric).
			AITEST_EQUAL("AsNumber(FromNumber(n)) must preserve the uint64", Restored.AsNumber(), Number);
		}

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_RoundTrip, "System.Mass.EntityHandle.RoundTrip");

struct FEntityHandle_AsNumber_PreservesSerialNumber : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Targeted regression: if the SerialNumber half is silently dropped, AsNumber()
		// returns just static_cast<uint32>(Index) for these inputs. Any non-zero high
		// 32 bits in the result proves SerialNumber survived the pack.
		const FMassEntityHandle Handle(0, static_cast<int32>(0xDEADBEEF));
		const uint64 Number = Handle.AsNumber();

		AITEST_NOT_EQUAL("AsNumber() must not drop SerialNumber when Index is zero", Number, static_cast<uint64>(0));
		AITEST_EQUAL("With Index=0 the entire packed value must be SerialNumber in the high 32 bits"
			, Number, static_cast<uint64>(0xDEADBEEFull) << 32);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_AsNumber_PreservesSerialNumber, "System.Mass.EntityHandle.AsNumber_PreservesSerialNumber");

} // namespace FMassEntityHandleTest

UE_ENABLE_OPTIMIZATION_SHIP
