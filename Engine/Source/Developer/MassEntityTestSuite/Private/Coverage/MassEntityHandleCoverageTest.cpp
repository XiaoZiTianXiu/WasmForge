// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "Mass/EntityHandle.h"

#include <limits>

#define LOCTEXT_NAMESPACE "MassTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::Test::Coverage
{

// FMassEntityHandle - pure value-type edge cases.
//
// No EntityManager is needed for any of these - they exercise the public
// surface of FMassEntityHandle directly, so we derive from FAITestBase.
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

struct FEntityHandle_DefaultIsZero : FAITestBase
{
	virtual bool InstantTest() override
	{
		const FMassEntityHandle Handle;
		AITEST_EQUAL("Default Index is 0", Handle.Index, 0);
		AITEST_EQUAL("Default SerialNumber is 0", Handle.SerialNumber, 0);
		AITEST_FALSE("Default handle is not set", Handle.IsSet());
		AITEST_FALSE("Default handle is not valid", Handle.IsValid());
		AITEST_EQUAL("Default handle AsNumber is 0", Handle.AsNumber(), uint64(0));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_DefaultIsZero, "System.Mass.Coverage.EntityHandle.DefaultIsZero");

struct FEntityHandle_IsSetRequiresBothNonZero : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Surprising-but-intentional: IsSet returns true ONLY when *both*
		// Index and SerialNumber are non-zero. Pinning that contract.
		//
		// TODO(phase2): if the planned [reserved | generation | index]
		// repack makes generation 0 a normal value (e.g. wrapping
		// counters), the SerialNumber-must-be-non-zero clause needs to
		// be relaxed here.
		AITEST_FALSE("{0,0} is not set",  FMassEntityHandle(0, 0).IsSet());
		AITEST_FALSE("{1,0} is not set",  FMassEntityHandle(1, 0).IsSet());
		AITEST_FALSE("{0,1} is not set",  FMassEntityHandle(0, 1).IsSet());
		AITEST_TRUE ("{1,1} is set",      FMassEntityHandle(1, 1).IsSet());

		AITEST_FALSE("{0,0} is not valid", FMassEntityHandle(0, 0).IsValid());
		AITEST_FALSE("{1,0} is not valid", FMassEntityHandle(1, 0).IsValid());
		AITEST_FALSE("{0,1} is not valid", FMassEntityHandle(0, 1).IsValid());
		AITEST_TRUE ("{1,1} is valid",     FMassEntityHandle(1, 1).IsValid());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_IsSetRequiresBothNonZero, "System.Mass.Coverage.EntityHandle.IsSetRequiresBothNonZero");

struct FEntityHandle_ResetClearsBothFields : FAITestBase
{
	virtual bool InstantTest() override
	{
		FMassEntityHandle Handle(123, 456);
		AITEST_TRUE("Pre-reset handle is set", Handle.IsSet());
		Handle.Reset();
		AITEST_EQUAL("Reset clears Index", Handle.Index, 0);
		AITEST_EQUAL("Reset clears SerialNumber", Handle.SerialNumber, 0);
		AITEST_FALSE("Reset handle is not set", Handle.IsSet());
		// Single-word check - survives any future internal repack that
		// keeps AsNumber() as the canonical serialised form.
		AITEST_EQUAL("Reset handle AsNumber is 0", Handle.AsNumber(), uint64(0));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_ResetClearsBothFields, "System.Mass.Coverage.EntityHandle.ResetClearsBothFields");

struct FEntityHandle_AsNumberBitLayout : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Pin the bit-layout contract: low 32 = Index, high 32 = SerialNumber.
		AITEST_EQUAL(
			"Index in low 32"
			, FMassEntityHandle(0x01234567, 0x0).AsNumber()
			, uint64(0x0000'0000'0123'4567ULL));
		AITEST_EQUAL(
			"SerialNumber in high 32"
			, FMassEntityHandle(0x0, 0x01234567).AsNumber()
			, uint64(0x0123'4567'0000'0000ULL));
		AITEST_EQUAL(
			"Both halves combined"
			, FMassEntityHandle(0x01234567, 0x76543210).AsNumber()
			, uint64(0x7654'3210'0123'4567ULL));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_AsNumberBitLayout, "System.Mass.Coverage.EntityHandle.AsNumberBitLayout");

struct FEntityHandle_NegativeIndexNoLeak : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Regression for the sign-extension trap.
		AITEST_EQUAL(
			"Index=-1 lives only in low 32"
			, FMassEntityHandle(-1, 0).AsNumber()
			, uint64(0x0000'0000'FFFF'FFFFULL));
		AITEST_EQUAL(
			"Index=INT32_MIN lives only in low 32"
			, FMassEntityHandle(std::numeric_limits<int32>::min(), 0).AsNumber()
			, uint64(0x0000'0000'8000'0000ULL));
		AITEST_EQUAL(
			"SerialNumber=-1 lives only in high 32"
			, FMassEntityHandle(0, -1).AsNumber()
			, uint64(0xFFFF'FFFF'0000'0000ULL));
		AITEST_EQUAL(
			"SerialNumber=INT32_MIN lives only in high 32"
			, FMassEntityHandle(0, std::numeric_limits<int32>::min()).AsNumber()
			, uint64(0x8000'0000'0000'0000ULL));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_NegativeIndexNoLeak, "System.Mass.Coverage.EntityHandle.AsNumberNegativeIndexNoLeak");

struct FEntityHandle_FromNumberInverseOfAsNumber : FAITestBase
{
	virtual bool InstantTest() override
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

				AITEST_EQUAL(
					*FString::Printf(TEXT("Index round-trip for {%d, %d}"), Index, Serial)
					, Reconstructed.Index
					, Original.Index);
				AITEST_EQUAL(
					*FString::Printf(TEXT("SerialNumber round-trip for {%d, %d}"), Index, Serial)
					, Reconstructed.SerialNumber
					, Original.SerialNumber);
				AITEST_EQUAL(
					*FString::Printf(TEXT("operator== preserved for {%d, %d}"), Index, Serial)
					, Reconstructed
					, Original);
			}
		}
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_FromNumberInverseOfAsNumber, "System.Mass.Coverage.EntityHandle.FromNumberInverseOfAsNumber");

struct FEntityHandle_FromNumberOfZeroEqualsDefault : FAITestBase
{
	virtual bool InstantTest() override
	{
		const FMassEntityHandle FromZero = FMassEntityHandle::FromNumber(0);
		const FMassEntityHandle Default;
		AITEST_EQUAL("FromNumber(0) equals default-constructed handle", FromZero, Default);
		AITEST_FALSE("FromNumber(0) is not set", FromZero.IsSet());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_FromNumberOfZeroEqualsDefault, "System.Mass.Coverage.EntityHandle.FromNumberOfZeroEqualsDefault");

struct FEntityHandle_EqualityAndInequality : FAITestBase
{
	virtual bool InstantTest() override
	{
		const FMassEntityHandle A(1, 2);
		const FMassEntityHandle B(1, 2);
		const FMassEntityHandle C(1, 3);
		const FMassEntityHandle D(2, 2);

		AITEST_TRUE ("Same fields are equal",       A == B);
		AITEST_FALSE("Same fields are not unequal", A != B);
		AITEST_TRUE ("Different SerialNumber is unequal", A != C);
		AITEST_TRUE ("Different Index is unequal",        A != D);
		AITEST_FALSE("Different SerialNumber is not equal", A == C);
		AITEST_FALSE("Different Index is not equal",        A == D);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_EqualityAndInequality, "System.Mass.Coverage.EntityHandle.EqualityAndInequality");

struct FEntityHandle_OperatorLessThanCompareIndexOnly : FAITestBase
{
	virtual bool InstantTest() override
	{
		// Surprising-but-intentional: operator< only inspects Index.
		const FMassEntityHandle Same1(5, 100);
		const FMassEntityHandle Same2(5, 999);

		AITEST_FALSE("Same Index, Same1 < Same2 is false", Same1 < Same2);
		AITEST_FALSE("Same Index, Same2 < Same1 is false", Same2 < Same1);
		// ...even though they are *not* equal.
		AITEST_TRUE ("Same Index handles are still unequal", Same1 != Same2);

		const FMassEntityHandle Lower(4, 100);
		const FMassEntityHandle Higher(6, 100);
		AITEST_TRUE ("Lower Index is strictly less", Lower < Same1);
		AITEST_TRUE ("Higher Index follows",         Same1 < Higher);
		AITEST_FALSE("Higher is not less than Lower", Higher < Lower);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_OperatorLessThanCompareIndexOnly, "System.Mass.Coverage.EntityHandle.OperatorLessThanCompareIndexOnly");

struct FEntityHandle_TypeHashPreservedAcrossRoundTrip : FAITestBase
{
	virtual bool InstantTest() override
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
			AITEST_EQUAL(
				*FString::Printf(TEXT("TypeHash preserved for {%d, %d}"), Original.Index, Original.SerialNumber)
				, GetTypeHash(Reconstructed)
				, GetTypeHash(Original));
		}
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_TypeHashPreservedAcrossRoundTrip, "System.Mass.Coverage.EntityHandle.TypeHashPreservedAcrossRoundTrip");

struct FEntityHandle_TwoHandlesSameValueHaveSameHash : FAITestBase
{
	virtual bool InstantTest() override
	{
		const FMassEntityHandle A(7, 13);
		const FMassEntityHandle B(7, 13);
		AITEST_EQUAL("Same-valued handles compare equal", A, B);
		AITEST_EQUAL("Same-valued handles hash to the same bucket", GetTypeHash(A), GetTypeHash(B));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_TwoHandlesSameValueHaveSameHash, "System.Mass.Coverage.EntityHandle.TwoHandlesSameValueHaveSameHash");

struct FEntityHandle_SizeAndAlignment : FAITestBase
{
	virtual bool InstantTest() override
	{
		// The header has static_asserts for these - these runtime checks
		// give a navigable failure if anyone breaks the contract.
		AITEST_EQUAL("sizeof matches uint64", sizeof(FMassEntityHandle), sizeof(uint64));
		AITEST_EQUAL("alignof matches uint64", alignof(FMassEntityHandle), alignof(uint64));
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityHandle_SizeAndAlignment, "System.Mass.Coverage.EntityHandle.SizeAndAlignment");

} // namespace UE::Mass::Test::Coverage

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE

