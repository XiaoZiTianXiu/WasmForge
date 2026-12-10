// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassEntityLLTFixture.h"
#include "Mass/EntityHandle.h"

#include "TestHarness.h"

#include <limits>

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::LLT
{

// FMassEntityHandle - pure value-type edge cases.
//
// No EntityManager is needed for any of these - they exercise the public
// surface of FMassEntityHandle directly.
//
// Focus areas:
//   * AsNumber()/FromNumber() bit-layout contract: low 32 = Index,
//     high 32 = SerialNumber. Phase-2 of the planned EntityHandle repack
//     will rely on these tests as a regression net.
//   * Sign-extension correctness when Index or SerialNumber is negative.
//     Without the explicit static_cast<uint32>(...) inside the shift,
//     a negative half would sign-extend across the full uint64 and
//     corrupt the other half.
//   * IsSet()/IsValid() partial-zero semantics - {1,0} and {0,1} are
//     intentionally NOT set; pinning that contract.
//   * operator< compares Index only - not a strict total order; pin the
//     contract so it doesn't drift silently.

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.DefaultIsZero", "[Mass][Coverage][EntityHandle]")
{
	const FMassEntityHandle Handle;
	INFO("Default Index is 0");
	CHECK(Handle.Index == 0);
	INFO("Default SerialNumber is 0");
	CHECK(Handle.SerialNumber == 0);
	INFO("Default handle is not set");
	CHECK_FALSE(Handle.IsSet());
	INFO("Default handle is not valid");
	CHECK_FALSE(Handle.IsValid());
	INFO("Default handle AsNumber is 0");
	CHECK(Handle.AsNumber() == uint64(0));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.IsSetRequiresBothNonZero", "[Mass][Coverage][EntityHandle]")
{
	// Surprising-but-intentional: IsSet returns true ONLY when *both*
	// Index and SerialNumber are non-zero. Pinning that contract.
	//
	// TODO(phase2): if the planned [reserved | generation | index]
	// repack makes generation 0 a normal value (e.g. wrapping
	// counters), the SerialNumber-must-be-non-zero clause needs to
	// be relaxed here.
	INFO("{0,0} is not set");
	CHECK_FALSE(FMassEntityHandle(0, 0).IsSet());
	INFO("{1,0} is not set");
	CHECK_FALSE(FMassEntityHandle(1, 0).IsSet());
	INFO("{0,1} is not set");
	CHECK_FALSE(FMassEntityHandle(0, 1).IsSet());
	INFO("{1,1} is set");
	CHECK(FMassEntityHandle(1, 1).IsSet());

	INFO("{0,0} is not valid");
	CHECK_FALSE(FMassEntityHandle(0, 0).IsValid());
	INFO("{1,0} is not valid");
	CHECK_FALSE(FMassEntityHandle(1, 0).IsValid());
	INFO("{0,1} is not valid");
	CHECK_FALSE(FMassEntityHandle(0, 1).IsValid());
	INFO("{1,1} is valid");
	CHECK(FMassEntityHandle(1, 1).IsValid());
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.ResetClearsBothFields", "[Mass][Coverage][EntityHandle]")
{
	FMassEntityHandle Handle(123, 456);
	INFO("Pre-reset handle is set");
	CHECK(Handle.IsSet());
	Handle.Reset();
	INFO("Reset clears Index");
	CHECK(Handle.Index == 0);
	INFO("Reset clears SerialNumber");
	CHECK(Handle.SerialNumber == 0);
	INFO("Reset handle is not set");
	CHECK_FALSE(Handle.IsSet());
	// Single-word check - survives any future internal repack that
	// keeps AsNumber() as the canonical serialised form.
	INFO("Reset handle AsNumber is 0");
	CHECK(Handle.AsNumber() == uint64(0));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.AsNumberBitLayout", "[Mass][Coverage][EntityHandle]")
{
	// Pin the bit-layout contract: low 32 = Index, high 32 = SerialNumber.
	INFO("Index in low 32");
	CHECK(FMassEntityHandle(0x01234567, 0x0).AsNumber() == uint64(0x0000'0000'0123'4567ULL));
	INFO("SerialNumber in high 32");
	CHECK(FMassEntityHandle(0x0, 0x01234567).AsNumber() == uint64(0x0123'4567'0000'0000ULL));
	INFO("Both halves combined");
	CHECK(FMassEntityHandle(0x01234567, 0x76543210).AsNumber() == uint64(0x7654'3210'0123'4567ULL));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.AsNumberNegativeIndexNoLeak", "[Mass][Coverage][EntityHandle]")
{
	// Regression for the sign-extension trap.
	INFO("Index=-1 lives only in low 32");
	CHECK(FMassEntityHandle(-1, 0).AsNumber() == uint64(0x0000'0000'FFFF'FFFFULL));
	INFO("Index=INT32_MIN lives only in low 32");
	CHECK(FMassEntityHandle(std::numeric_limits<int32>::min(), 0).AsNumber() == uint64(0x0000'0000'8000'0000ULL));
	INFO("SerialNumber=-1 lives only in high 32");
	CHECK(FMassEntityHandle(0, -1).AsNumber() == uint64(0xFFFF'FFFF'0000'0000ULL));
	INFO("SerialNumber=INT32_MIN lives only in high 32");
	CHECK(FMassEntityHandle(0, std::numeric_limits<int32>::min()).AsNumber() == uint64(0x8000'0000'0000'0000ULL));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.FromNumberInverseOfAsNumber", "[Mass][Coverage][EntityHandle]")
{
	// Round-trip every interesting boundary across both fields.
	const int32 Probes[] = {
		0
		, 1
		, -1
		, std::numeric_limits<int32>::max()
		, std::numeric_limits<int32>::min()
		, 0x12345678
		, static_cast<int32>(0x80000000u)
		, static_cast<int32>(0xFFFFFFFEu)
	};

	for (int32 Index : Probes)
	{
		for (int32 Serial : Probes)
		{
			const FMassEntityHandle Original(Index, Serial);
			const FMassEntityHandle Reconstructed = FMassEntityHandle::FromNumber(Original.AsNumber());

			INFO(*FString::Printf(TEXT("Index round-trip for {%d, %d}"), Index, Serial));
			CHECK(Reconstructed.Index == Original.Index);
			INFO(*FString::Printf(TEXT("SerialNumber round-trip for {%d, %d}"), Index, Serial));
			CHECK(Reconstructed.SerialNumber == Original.SerialNumber);
			INFO(*FString::Printf(TEXT("operator== preserved for {%d, %d}"), Index, Serial));
			CHECK(Reconstructed == Original);
		}
	}
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.FromNumberOfZeroEqualsDefault", "[Mass][Coverage][EntityHandle]")
{
	const FMassEntityHandle FromZero = FMassEntityHandle::FromNumber(0);
	const FMassEntityHandle Default;
	INFO("FromNumber(0) equals default-constructed handle");
	CHECK(FromZero == Default);
	INFO("FromNumber(0) is not set");
	CHECK_FALSE(FromZero.IsSet());
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.EqualityAndInequality", "[Mass][Coverage][EntityHandle]")
{
	const FMassEntityHandle A(1, 2);
	const FMassEntityHandle B(1, 2);
	const FMassEntityHandle C(1, 3);
	const FMassEntityHandle D(2, 2);

	INFO("Same fields are equal");
	CHECK(A == B);
	INFO("Same fields are not unequal");
	CHECK_FALSE(A != B);
	INFO("Different SerialNumber is unequal");
	CHECK(A != C);
	INFO("Different Index is unequal");
	CHECK(A != D);
	INFO("Different SerialNumber is not equal");
	CHECK_FALSE(A == C);
	INFO("Different Index is not equal");
	CHECK_FALSE(A == D);
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.OperatorLessThanCompareIndexOnly", "[Mass][Coverage][EntityHandle]")
{
	// Surprising-but-intentional: operator< only inspects Index.
	const FMassEntityHandle Same1(5, 100);
	const FMassEntityHandle Same2(5, 999);

	INFO("Same Index, Same1 < Same2 is false");
	CHECK_FALSE(Same1 < Same2);
	INFO("Same Index, Same2 < Same1 is false");
	CHECK_FALSE(Same2 < Same1);
	// ...even though they are *not* equal.
	INFO("Same Index handles are still unequal");
	CHECK(Same1 != Same2);

	const FMassEntityHandle Lower(4, 100);
	const FMassEntityHandle Higher(6, 100);
	INFO("Lower Index is strictly less");
	CHECK(Lower < Same1);
	INFO("Higher Index follows");
	CHECK(Same1 < Higher);
	INFO("Higher is not less than Lower");
	CHECK_FALSE(Higher < Lower);
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.TypeHashPreservedAcrossRoundTrip", "[Mass][Coverage][EntityHandle]")
{
	const FMassEntityHandle Handles[] = {
		FMassEntityHandle()
		, FMassEntityHandle(1, 1)
		, FMassEntityHandle(0x01234567, 0x76543210)
		, FMassEntityHandle(-1, -1)
		, FMassEntityHandle(std::numeric_limits<int32>::max(), std::numeric_limits<int32>::min())
	};

	for (const FMassEntityHandle& Original : Handles)
	{
		const FMassEntityHandle Reconstructed = FMassEntityHandle::FromNumber(Original.AsNumber());
		INFO(*FString::Printf(TEXT("TypeHash preserved for {%d, %d}"), Original.Index, Original.SerialNumber));
		CHECK(GetTypeHash(Reconstructed) == GetTypeHash(Original));
	}
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.TwoHandlesSameValueHaveSameHash", "[Mass][Coverage][EntityHandle]")
{
	const FMassEntityHandle A(7, 13);
	const FMassEntityHandle B(7, 13);
	INFO("Same-valued handles compare equal");
	CHECK(A == B);
	INFO("Same-valued handles hash to the same bucket");
	CHECK(GetTypeHash(A) == GetTypeHash(B));
}

TEST_CASE_METHOD(FMassLLTFixture, "Mass.Coverage.EntityHandle.SizeAndAlignment", "[Mass][Coverage][EntityHandle]")
{
	// The header has static_asserts for these - these runtime checks
	// give a navigable failure if anyone breaks the contract.
	INFO("sizeof matches uint64");
	CHECK(sizeof(FMassEntityHandle) == sizeof(uint64));
	INFO("alignof matches uint64");
	CHECK(alignof(FMassEntityHandle) == alignof(uint64));
}

} // namespace UE::Mass::LLT

UE_ENABLE_OPTIMIZATION_SHIP
