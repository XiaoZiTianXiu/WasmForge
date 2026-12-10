// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassEntityLLTFixture.h"
#include "Mass/EntityHandle.h"

#include "TestHarness.h"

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

namespace UE::Mass::LLT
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

TEST_CASE_METHOD(FMassLLTFixture, "Mass.EntityHandle.AsNumber_BitLayout", "[Mass][EntityHandle]")
{
	// Distinct, non-zero halves so any drop or swap of Index/SerialNumber
	// produces a different uint64.
	const FMassEntityHandle Handle(static_cast<int32>(0xCAFEBABE), static_cast<int32>(0xDEADBEEF));
	const uint64 Number = Handle.AsNumber();

	INFO("Low 32 bits of AsNumber() must equal Index");
	CHECK(static_cast<uint32>(Number & 0xFFFFFFFFu) == static_cast<uint32>(0xCAFEBABE));
	INFO("High 32 bits of AsNumber() must equal SerialNumber");
	CHECK(static_cast<uint32>(Number >> 32) == static_cast<uint32>(0xDEADBEEF));
	INFO("AsNumber() must match the documented bit layout (Hi=SerialNumber, Lo=Index)");
	CHECK(Number == MakeExpectedNumber(static_cast<int32>(0xCAFEBABE), static_cast<int32>(0xDEADBEEF)));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.EntityHandle.FromNumber_BitLayout", "[Mass][EntityHandle]")
{
	const uint64 Packed = MakeExpectedNumber(0x12345678, static_cast<int32>(0xFEDCBA98));
	const FMassEntityHandle Handle = FMassEntityHandle::FromNumber(Packed);

	INFO("FromNumber() must extract Index from low 32 bits");
	CHECK(Handle.Index == static_cast<int32>(0x12345678));
	INFO("FromNumber() must extract SerialNumber from high 32 bits");
	CHECK(Handle.SerialNumber == static_cast<int32>(0xFEDCBA98));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.EntityHandle.RoundTrip", "[Mass][EntityHandle]")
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
		INFO("FromNumber(AsNumber(h)) must restore Index");
		CHECK(Restored.Index == Original.Index);
		INFO("FromNumber(AsNumber(h)) must restore SerialNumber");
		CHECK(Restored.SerialNumber == Original.SerialNumber);
		// Inverse direction: AsNumber(FromNumber(v)) must preserve the uint64 verbatim.
		// Catches a buggy FromNumber that silently zeroes one half (which the struct-side
		// equality check above would still accept, since the loss would be symmetric).
		INFO("AsNumber(FromNumber(n)) must preserve the uint64");
		CHECK(Restored.AsNumber() == Number);
	}
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.EntityHandle.AsNumber_PreservesSerialNumber", "[Mass][EntityHandle]")
{
	// Targeted regression: if the SerialNumber half is silently dropped, AsNumber()
	// returns just static_cast<uint32>(Index) for these inputs. Any non-zero high
	// 32 bits in the result proves SerialNumber survived the pack.
	const FMassEntityHandle Handle(0, static_cast<int32>(0xDEADBEEF));
	const uint64 Number = Handle.AsNumber();

	INFO("AsNumber() must not drop SerialNumber when Index is zero");
	CHECK(Number != static_cast<uint64>(0));
	INFO("With Index=0 the entire packed value must be SerialNumber in the high 32 bits");
	CHECK(Number == (static_cast<uint64>(0xDEADBEEFull) << 32));
}

} // namespace UE::Mass::LLT

UE_ENABLE_OPTIMIZATION_SHIP
