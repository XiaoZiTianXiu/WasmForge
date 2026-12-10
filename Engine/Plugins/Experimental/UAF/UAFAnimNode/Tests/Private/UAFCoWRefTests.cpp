// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAF/UAFCoWRef.h"

#include <catch2/catch_test_macros.hpp>
#include <type_traits>

namespace
{
	// A minimal value type used throughout CoW ref tests.
	struct FCoWTestValue
	{
		int32 Value = 0;
	};

	// Tallies how many times a tracked value was copied and destroyed.
	struct FCoWCounters
	{
		int32 NumCopyConstructions = 0;
		int32 NumDestructions = 0;
	};

	// A value type that reports copies and destructions, used to prove whether a deep copy occurred.
	struct FCoWTrackedValue
	{
		FCoWTrackedValue(FCoWCounters* InCounters, int32 InValue)
			: Counters(InCounters)
			, Value(InValue)
		{
		}

		FCoWTrackedValue(const FCoWTrackedValue& Other)
			: Counters(Other.Counters)
			, Value(Other.Value)
		{
			// Guarded like the destructor is, so that copying a moved-from husk stays well defined
			if (Counters != nullptr)
			{
				Counters->NumCopyConstructions++;
			}
		}

		FCoWTrackedValue(FCoWTrackedValue&& Other)
			: Counters(Other.Counters)
			, Value(Other.Value)
		{
			// A moved-from husk no longer tallies anything so that moves remain invisible to the counters
			Other.Counters = nullptr;
		}

		~FCoWTrackedValue()
		{
			if (Counters != nullptr)
			{
				Counters->NumDestructions++;
			}
		}

		FCoWCounters* Counters = nullptr;
		int32 Value = 0;
	};

	// A value type that poisons itself when destroyed and tracks how many instances are alive.
	// Reading an instance after its destruction yields the poison rather than the value it held.
	struct FCoWPoisonedValue
	{
		static constexpr int32 Poison = 0x0BADF00D;

		// Shared rather than held by pointer so that reading a destroyed instance never follows a stale pointer.
		static inline int32 NumAlive = 0;

		explicit FCoWPoisonedValue(int32 InValue)
			: Value(InValue)
		{
			NumAlive++;
		}

		FCoWPoisonedValue(const FCoWPoisonedValue& Other)
			: Value(Other.Value)
		{
			NumAlive++;
		}

		FCoWPoisonedValue(FCoWPoisonedValue&& Other)
			: Value(Other.Value)
		{
			NumAlive++;
		}

		~FCoWPoisonedValue()
		{
			// Written through volatile so the optimizer cannot discard a store into an object being destroyed
			*static_cast<volatile int32*>(&Value) = Poison;
			NumAlive--;
		}

		int32 Value = 0;
	};

	// Detects whether a mutable accessor is callable on a given value category. Naming a deleted function
	// inside decltype is a substitution failure, so the deleted rvalue overloads select the false case.
	template<typename RefType, typename = void>
	struct TCoWRefHasGetMutable : std::false_type {};

	template<typename RefType>
	struct TCoWRefHasGetMutable<RefType, std::void_t<decltype(std::declval<RefType>().GetMutable())>> : std::true_type {};

	template<typename RefType, typename = void>
	struct TCoWRefHasTryGetMutable : std::false_type {};

	template<typename RefType>
	struct TCoWRefHasTryGetMutable<RefType, std::void_t<decltype(std::declval<RefType>().TryGetMutable())>> : std::true_type {};

	using FTestCoWRef = UE::UAF::TUAFCoWRef<FCoWTestValue>;

	// Write access is available on lvalues but deleted on rvalues, so a write through a temporary cannot
	// be silently discarded along with the memory that temporary owns
	static_assert(TCoWRefHasGetMutable<FTestCoWRef&>::value, "GetMutable() must be callable on an lvalue CoW ref");
	static_assert(!TCoWRefHasGetMutable<FTestCoWRef&&>::value, "GetMutable() must be deleted on an rvalue CoW ref");
	static_assert(TCoWRefHasTryGetMutable<FTestCoWRef&>::value, "TryGetMutable() must be callable on an lvalue CoW ref");
	static_assert(!TCoWRefHasTryGetMutable<FTestCoWRef&&>::value, "TryGetMutable() must be deleted on an rvalue CoW ref");
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::MakeFrom
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MakeFromIsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{42});

	CHECK(Ref.IsMutable());
}

TEST_CASE("TUAFCoWRef.MakeFromIsUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{42});

	CHECK(Ref.IsUnique());
}

TEST_CASE("TUAFCoWRef.MakeFromPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{99});

	CHECK_EQUAL(Ref.Get().Value, 99);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::MakeMutable
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MakeMutableIsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{10};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeMutable(&OriginalValue);

	CHECK(Ref.IsMutable());
}

TEST_CASE("TUAFCoWRef.MakeMutableIsNotUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{10};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeMutable(&OriginalValue);

	CHECK(!Ref.IsUnique());
}

TEST_CASE("TUAFCoWRef.MakeMutablePreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{77};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeMutable(&OriginalValue);

	CHECK_EQUAL(Ref.Get().Value, 77);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::MakeImmutable
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MakeImmutableIsNotMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{5};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);

	CHECK(!Ref.IsMutable());
}

TEST_CASE("TUAFCoWRef.MakeImmutableIsNotUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{5};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);

	CHECK(!Ref.IsUnique());
}

TEST_CASE("TUAFCoWRef.MakeImmutablePreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{33};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);

	CHECK_EQUAL(Ref.Get().Value, 33);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::MakeImmutable -- CoW ref overload
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MakeImmutableFromCoWRefIsNotMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{12});
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(Source);

	CHECK(!Ref.IsMutable());
}

TEST_CASE("TUAFCoWRef.MakeImmutableFromCoWRefIsNotUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{12});
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(Source);

	CHECK(!Ref.IsUnique());
}

TEST_CASE("TUAFCoWRef.MakeImmutableFromCoWRefPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{44});
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(Source);

	CHECK_EQUAL(Ref.Get().Value, 44);
}

TEST_CASE("TUAFCoWRef.MakeImmutableFromCoWRefAliasesSourceStorage", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(Source);

	// The immutable ref is a non-owning view into the source's storage, mutating the source should be observable through the immutable ref.
	Source.GetMutable().Value = 321;

	CHECK_EQUAL(Ref.Get().Value, 321);
}

TEST_CASE("TUAFCoWRef.MakeImmutableFromImmutableCoWRef", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{7};
	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(Source);

	CHECK(!Ref.IsMutable());
	CHECK(!Ref.IsUnique());
	CHECK_EQUAL(Ref.Get().Value, 7);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef -- copy construction
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.CopyCtorIsNotMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Copy(Source);

	CHECK(!Copy.IsMutable());
}

TEST_CASE("TUAFCoWRef.CopyCtorIsNotUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Copy(Source);

	CHECK(!Copy.IsUnique());
}

TEST_CASE("TUAFCoWRef.CopyCtorPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{55});
	TUAFCoWRef<FCoWTestValue> Copy(Source);

	CHECK_EQUAL(Copy.Get().Value, 55);
}

TEST_CASE("TUAFCoWRef.CopyCtorAliasesSourceStorage", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{10});
	TUAFCoWRef<FCoWTestValue> Copy(Source);

	// Both references point at the same value, mutating the source is observable through the copy
	CHECK_EQUAL(&Copy.Get(), &Source.Get());

	Source.GetMutable().Value = 999;

	CHECK_EQUAL(Copy.Get().Value, 999);
}

TEST_CASE("TUAFCoWRef.CopyCtorDoesNotCopyValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters Counters;
	TUAFCoWRef<FCoWTrackedValue> Source = TUAFCoWRef<FCoWTrackedValue>::MakeFrom(FCoWTrackedValue(&Counters, 1));

	{
		TUAFCoWRef<FCoWTrackedValue> Copy(Source);

		CHECK_EQUAL(Counters.NumCopyConstructions, 0);
	}

	// Destroying a shallow copy must leave the shared value alive since the copy never owned it
	CHECK_EQUAL(Counters.NumDestructions, 0);
	CHECK_EQUAL(Source.Get().Value, 1);
}

TEST_CASE("TUAFCoWRef.CopyCtorGetMutablePerformsCopyOnWrite", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{10});
	TUAFCoWRef<FCoWTestValue> Copy(Source);

	Copy.GetMutable().Value = 999;

	CHECK(Copy.IsMutable());
	CHECK(Copy.IsUnique());
	CHECK_EQUAL(Source.Get().Value, 10);
	CHECK_EQUAL(Copy.Get().Value, 999);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::MakeCopy
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MakeCopyIsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Copy = TUAFCoWRef<FCoWTestValue>::MakeCopy(Source);

	CHECK(Copy.IsMutable());
}

TEST_CASE("TUAFCoWRef.MakeCopyIsUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Copy = TUAFCoWRef<FCoWTestValue>::MakeCopy(Source);

	CHECK(Copy.IsUnique());
}

TEST_CASE("TUAFCoWRef.MakeCopyPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{55});
	TUAFCoWRef<FCoWTestValue> Copy = TUAFCoWRef<FCoWTestValue>::MakeCopy(Source);

	CHECK_EQUAL(Copy.Get().Value, 55);
}

TEST_CASE("TUAFCoWRef.MakeCopyIsIndependentFromSource", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{10});
	TUAFCoWRef<FCoWTestValue> Copy = TUAFCoWRef<FCoWTestValue>::MakeCopy(Source);

	CHECK(&Copy.Get() != &Source.Get());

	Copy.GetMutable().Value = 999;

	CHECK_EQUAL(Source.Get().Value, 10);
	CHECK_EQUAL(Copy.Get().Value, 999);
}

TEST_CASE("TUAFCoWRef.MakeCopyFromImmutableSourceIsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{7};
	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);
	TUAFCoWRef<FCoWTestValue> Copy = TUAFCoWRef<FCoWTestValue>::MakeCopy(Source);

	Copy.GetMutable().Value = 999;

	CHECK(Copy.IsMutable());
	CHECK(Copy.IsUnique());
	CHECK_EQUAL(OriginalValue.Value, 7);
	CHECK_EQUAL(Copy.Get().Value, 999);
}

TEST_CASE("TUAFCoWRef.MakeCopyCopiesValueOnce", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters Counters;
	TUAFCoWRef<FCoWTrackedValue> Source = TUAFCoWRef<FCoWTrackedValue>::MakeFrom(FCoWTrackedValue(&Counters, 1));

	{
		TUAFCoWRef<FCoWTrackedValue> Copy = TUAFCoWRef<FCoWTrackedValue>::MakeCopy(Source);

		CHECK_EQUAL(Counters.NumCopyConstructions, 1);
	}

	// The copy owned its value, destroying it must destroy that value and leave the source untouched
	CHECK_EQUAL(Counters.NumDestructions, 1);
	CHECK_EQUAL(Source.Get().Value, 1);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef -- move construction
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MoveCtorTransfersOwnership", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{7});
	TUAFCoWRef<FCoWTestValue> Moved(MoveTemp(Source));

	CHECK(Moved.IsUnique());
}

TEST_CASE("TUAFCoWRef.MoveCtorPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{88});
	TUAFCoWRef<FCoWTestValue> Moved(MoveTemp(Source));

	CHECK_EQUAL(Moved.Get().Value, 88);
}

TEST_CASE("TUAFCoWRef.MoveCtorPreservesMutability", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{3});
	TUAFCoWRef<FCoWTestValue> Moved(MoveTemp(Source));

	CHECK(Moved.IsMutable());
}

// ---------------------------------------------------------------------------
// TUAFCoWRef -- copy assignment
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.CopyAssignIsNotMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Target = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{2});
	Target = Source;

	CHECK(!Target.IsMutable());
}

TEST_CASE("TUAFCoWRef.CopyAssignIsNotUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Target = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{2});
	Target = Source;

	CHECK(!Target.IsUnique());
}

TEST_CASE("TUAFCoWRef.CopyAssignPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{42});
	TUAFCoWRef<FCoWTestValue> Target = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{0});
	Target = Source;

	CHECK_EQUAL(Target.Get().Value, 42);
}

TEST_CASE("TUAFCoWRef.CopyAssignAliasesSourceStorage", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{10});
	TUAFCoWRef<FCoWTestValue> Target = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{0});
	Target = Source;

	// Both references point at the same value, mutating the source is observable through the target
	CHECK_EQUAL(&Target.Get(), &Source.Get());

	Source.GetMutable().Value = 999;

	CHECK_EQUAL(Target.Get().Value, 999);
}

TEST_CASE("TUAFCoWRef.CopyAssignDoesNotCopyValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters SourceCounters;
	FCoWCounters TargetCounters;
	TUAFCoWRef<FCoWTrackedValue> Source = TUAFCoWRef<FCoWTrackedValue>::MakeFrom(FCoWTrackedValue(&SourceCounters, 1));
	TUAFCoWRef<FCoWTrackedValue> Target = TUAFCoWRef<FCoWTrackedValue>::MakeFrom(FCoWTrackedValue(&TargetCounters, 2));

	Target = Source;

	CHECK_EQUAL(SourceCounters.NumCopyConstructions, 0);

	// The target owned a value prior to the assignment, it must have been released
	CHECK_EQUAL(TargetCounters.NumDestructions, 1);
	CHECK_EQUAL(Target.Get().Value, 1);
}

TEST_CASE("TUAFCoWRef.SelfCopyAssignIsANoOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{17});
	const FCoWTestValue* ValuePtr = &Ref.Get();

	// Aliased through a reference to keep compilers from diagnosing the self assignment
	const TUAFCoWRef<FCoWTestValue>& SelfRef = Ref;
	Ref = SelfRef;

	CHECK(Ref.IsMutable());
	CHECK(Ref.IsUnique());
	CHECK_EQUAL(&Ref.Get(), ValuePtr);
	CHECK_EQUAL(Ref.Get().Value, 17);
}

TEST_CASE("TUAFCoWRef.CopyAssignFromAliasOfOwnValueIsANoOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{23});
	const TUAFCoWRef<FCoWTestValue> Alias(Ref);

	// Assigning from an alias of our own value must not free the value out from under it
	Ref = Alias;

	CHECK(Ref.IsUnique());
	CHECK_EQUAL(Ref.Get().Value, 23);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef -- move assignment
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.MoveAssignTransfersOwnership", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{50});
	TUAFCoWRef<FCoWTestValue> Target = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{0});
	Target = MoveTemp(Source);

	CHECK(Target.IsUnique());
}

TEST_CASE("TUAFCoWRef.MoveAssignPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{66});
	TUAFCoWRef<FCoWTestValue> Target = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{0});
	Target = MoveTemp(Source);

	CHECK_EQUAL(Target.Get().Value, 66);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef -- value assignment (operator=(ValueType&&))
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.ValueAssignIsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{5};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeMutable(&OriginalValue);
	Ref = FCoWTestValue{123};

	CHECK(Ref.IsMutable());
}

TEST_CASE("TUAFCoWRef.ValueAssignIsUnique", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{5};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeMutable(&OriginalValue);
	Ref = FCoWTestValue{123};

	CHECK(Ref.IsUnique());
}

TEST_CASE("TUAFCoWRef.ValueAssignPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{5};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeMutable(&OriginalValue);
	Ref = FCoWTestValue{777};

	CHECK_EQUAL(Ref.Get().Value, 777);
}

TEST_CASE("TUAFCoWRef.SelfValueAssignOwnedPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	{
		TUAFCoWRef<FCoWPoisonedValue> Ref = TUAFCoWRef<FCoWPoisonedValue>::MakeFrom(FCoWPoisonedValue(17));
		REQUIRE(FCoWPoisonedValue::NumAlive == 1);

		// The assigned value is the one the reference owns, it must be read before that memory is released
		Ref = MoveTemp(Ref.GetMutable());

		CHECK(Ref.IsMutable());
		CHECK(Ref.IsUnique());
		CHECK_EQUAL(Ref.Get().Value, 17);
		CHECK_EQUAL(FCoWPoisonedValue::NumAlive, 1);
	}

	CHECK_EQUAL(FCoWPoisonedValue::NumAlive, 0);
}

TEST_CASE("TUAFCoWRef.SelfValueAssignMutableBorrowedPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	{
		FCoWPoisonedValue OriginalValue(29);
		TUAFCoWRef<FCoWPoisonedValue> Ref = TUAFCoWRef<FCoWPoisonedValue>::MakeMutable(&OriginalValue);

		Ref = MoveTemp(Ref.GetMutable());

		// The borrowed value is not ours to destroy, the reference now owns a value moved out of it
		CHECK(Ref.IsMutable());
		CHECK(Ref.IsUnique());
		CHECK(&Ref.Get() != &OriginalValue);
		CHECK_EQUAL(Ref.Get().Value, 29);
		CHECK_EQUAL(OriginalValue.Value, 29);
		CHECK_EQUAL(FCoWPoisonedValue::NumAlive, 2);
	}

	CHECK_EQUAL(FCoWPoisonedValue::NumAlive, 0);
}

TEST_CASE("TUAFCoWRef.SelfValueAssignImmutableBorrowedPreservesValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	{
		FCoWPoisonedValue OriginalValue(31);
		TUAFCoWRef<FCoWPoisonedValue> Ref = TUAFCoWRef<FCoWPoisonedValue>::MakeImmutable(&OriginalValue);

		// GetMutable() first forks a copy that the reference owns, and that copy is then the assigned value
		Ref = MoveTemp(Ref.GetMutable());

		CHECK(Ref.IsMutable());
		CHECK(Ref.IsUnique());
		CHECK(&Ref.Get() != &OriginalValue);
		CHECK_EQUAL(Ref.Get().Value, 31);
		CHECK_EQUAL(OriginalValue.Value, 31);
		CHECK_EQUAL(FCoWPoisonedValue::NumAlive, 2);
	}

	CHECK_EQUAL(FCoWPoisonedValue::NumAlive, 0);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::GetMutable
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.GetMutableAllowsMutation", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{0});
	Ref.GetMutable().Value = 42;

	CHECK_EQUAL(Ref.Get().Value, 42);
}

TEST_CASE("TUAFCoWRef.GetMutableImmutableNonUniquePerformsCopyOnWrite", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{100};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);

	REQUIRE(!Ref.IsMutable());
	REQUIRE(!Ref.IsUnique());

	Ref.GetMutable().Value = 999;

	// The reference now points at a fresh value it owns, and the one we forked away from is untouched
	CHECK(Ref.IsMutable());
	CHECK(Ref.IsUnique());
	CHECK_EQUAL(Ref.Get().Value, 999);
	CHECK_EQUAL(OriginalValue.Value, 100);
}

TEST_CASE("TUAFCoWRef.GetMutableOnShallowCopyDoesNotAffectSource", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{10});
	TUAFCoWRef<FCoWTestValue> Copy = Source;

	REQUIRE(!Copy.IsMutable());

	Copy.GetMutable().Value = 999;

	CHECK_EQUAL(Source.Get().Value, 10);
	CHECK_EQUAL(Copy.Get().Value, 999);
}

TEST_CASE("TUAFCoWRef.GetMutableAlreadyMutableDoesNotCopy", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters Counters;
	TUAFCoWRef<FCoWTrackedValue> Ref = TUAFCoWRef<FCoWTrackedValue>::MakeFrom(FCoWTrackedValue(&Counters, 1));

	const FCoWTrackedValue* ValuePtrBefore = &Ref.Get();

	Ref.GetMutable().Value = 2;

	CHECK_EQUAL(Counters.NumCopyConstructions, 0);
	CHECK_EQUAL(&Ref.Get(), ValuePtrBefore);
}

TEST_CASE("TUAFCoWRef.GetMutableImmutableNonUniqueCopiesValueOnlyOnce", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters Counters;
	FCoWTrackedValue OriginalValue(&Counters, 1);
	TUAFCoWRef<FCoWTrackedValue> Ref = TUAFCoWRef<FCoWTrackedValue>::MakeImmutable(&OriginalValue);

	// The first call upgrades the reference, so subsequent ones are free
	Ref.GetMutable().Value = 2;
	Ref.GetMutable().Value = 3;

	CHECK_EQUAL(Counters.NumCopyConstructions, 1);
	CHECK_EQUAL(Ref.Get().Value, 3);
}

TEST_CASE("TUAFCoWRef.GetMutableRelocatesTheValueAwayFromEarlierReferences", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// Pins the rule callers must follow: a Copy-on-Write repoints the reference at a fresh value, so
	// anything acquired from Get() beforehand keeps observing the pre-copy one and misses later writes
	FCoWTestValue OriginalValue{100};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);

	const FCoWTestValue* ValuePtrBefore = &Ref.Get();

	Ref.GetMutable().Value = 999;

	CHECK(&Ref.Get() != ValuePtrBefore);
	CHECK_EQUAL(ValuePtrBefore->Value, 100);
}

// ---------------------------------------------------------------------------
// TUAFCoWRef::TryGetMutable
// ---------------------------------------------------------------------------

TEST_CASE("TUAFCoWRef.TryGetMutableMutableReturnsValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{7});

	FCoWTestValue* ValuePtr = Ref.TryGetMutable();

	REQUIRE(ValuePtr != nullptr);
	CHECK_EQUAL(ValuePtr, &Ref.Get());
}

TEST_CASE("TUAFCoWRef.TryGetMutableAllowsMutation", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{0});

	FCoWTestValue* ValuePtr = Ref.TryGetMutable();
	REQUIRE(ValuePtr != nullptr);
	ValuePtr->Value = 42;

	CHECK_EQUAL(Ref.Get().Value, 42);
}

TEST_CASE("TUAFCoWRef.TryGetMutableMutableDoesNotCopy", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters Counters;
	TUAFCoWRef<FCoWTrackedValue> Ref = TUAFCoWRef<FCoWTrackedValue>::MakeFrom(FCoWTrackedValue(&Counters, 1));

	CHECK(Ref.TryGetMutable() != nullptr);
	CHECK_EQUAL(Counters.NumCopyConstructions, 0);
}

TEST_CASE("TUAFCoWRef.TryGetMutableImmutableReturnsNull", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue OriginalValue{42};
	TUAFCoWRef<FCoWTestValue> Ref = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&OriginalValue);

	CHECK(Ref.TryGetMutable() == nullptr);
}

TEST_CASE("TUAFCoWRef.TryGetMutableShallowCopyReturnsNull", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFCoWRef<FCoWTestValue> Source = TUAFCoWRef<FCoWTestValue>::MakeFrom(FCoWTestValue{1});
	TUAFCoWRef<FCoWTestValue> Copy = Source;

	CHECK(Copy.TryGetMutable() == nullptr);
}

TEST_CASE("TUAFCoWRef.TryGetMutableImmutableDoesNotUpgradeOrCopy", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWCounters Counters;
	FCoWTrackedValue OriginalValue(&Counters, 1);
	TUAFCoWRef<FCoWTrackedValue> Ref = TUAFCoWRef<FCoWTrackedValue>::MakeImmutable(&OriginalValue);

	REQUIRE(Ref.TryGetMutable() == nullptr);

	// Failing to grant write access must leave the reference exactly as it was
	CHECK(!Ref.IsMutable());
	CHECK(!Ref.IsUnique());
	CHECK_EQUAL(Counters.NumCopyConstructions, 0);
}

// ---------------------------------------------------------------------------
// FindMutableCoWRef
// ---------------------------------------------------------------------------

TEST_CASE("FindMutableCoWRef.ReturnsArg0WhenArg0IsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue Value0{10};
	FCoWTestValue Value1{20};
	TUAFCoWRef<FCoWTestValue> Ref0 = TUAFCoWRef<FCoWTestValue>::MakeMutable(&Value0);
	TUAFCoWRef<FCoWTestValue> Ref1 = TUAFCoWRef<FCoWTestValue>::MakeMutable(&Value1);

	TUAFCoWRef<FCoWTestValue>& Result = FindMutableCoWRef(Ref0, Ref1);

	CHECK_EQUAL(&Result.Get(), &Value0);
}

TEST_CASE("FindMutableCoWRef.ReturnsArg1WhenOnlyArg1IsMutable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue Value0{10};
	FCoWTestValue Value1{20};
	TUAFCoWRef<FCoWTestValue> Ref0 = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&Value0);
	TUAFCoWRef<FCoWTestValue> Ref1 = TUAFCoWRef<FCoWTestValue>::MakeMutable(&Value1);

	TUAFCoWRef<FCoWTestValue>& Result = FindMutableCoWRef(Ref0, Ref1);

	CHECK_EQUAL(&Result.Get(), &Value1);
}

TEST_CASE("FindMutableCoWRef.BothImmutableNonUniqueSelectsArg1", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue Value0{10};
	FCoWTestValue Value1{20};
	TUAFCoWRef<FCoWTestValue> Ref0 = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&Value0);
	TUAFCoWRef<FCoWTestValue> Ref1 = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&Value1);

	TUAFCoWRef<FCoWTestValue>& Result = FindMutableCoWRef(Ref0, Ref1);

	// Selecting a candidate must not upgrade it, the Copy-on-Write is still deferred to the first write
	CHECK_EQUAL(&Result.Get(), &Value1);
	CHECK(!Result.IsMutable());
	CHECK(!Result.IsUnique());
}

TEST_CASE("FindMutableCoWRef.SelectedRefUpgradesOnFirstWrite", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FCoWTestValue Value0{10};
	FCoWTestValue Value1{20};
	TUAFCoWRef<FCoWTestValue> Ref0 = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&Value0);
	TUAFCoWRef<FCoWTestValue> Ref1 = TUAFCoWRef<FCoWTestValue>::MakeImmutable(&Value1);

	TUAFCoWRef<FCoWTestValue>& Result = FindMutableCoWRef(Ref0, Ref1);
	Result.GetMutable().Value = 999;

	CHECK(Result.IsMutable());
	CHECK(Result.IsUnique());
	CHECK_EQUAL(Result.Get().Value, 999);
	CHECK_EQUAL(Value1.Value, 20);
}
