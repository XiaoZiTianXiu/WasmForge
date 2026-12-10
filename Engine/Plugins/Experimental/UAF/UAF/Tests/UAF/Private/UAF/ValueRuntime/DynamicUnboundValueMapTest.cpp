// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Algo/Find.h"
#include "IteratorTestUtils.h"
#include "TestStructs.h"
#include "UAF/ValueRuntime/DynamicUnboundValueMap.h"
#include "UAF/ValueRuntime/UnboundValueMap.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	TEST_CASE("UAF.ValueRuntime.DynamicUnboundValueMap", "[UAF][unit][MustPass]")
	{
		FReallocFun Allocator = &FAllocatorTypeTrait<FDefaultAllocator>::Realloc;

		// Attr value
		{
			FDynamicUnboundValueMap* AttrMap = MakeDynamicUnboundValueMap(FUAFTestAttribute::StaticStruct(), Allocator);

			CHECK_MESSAGE("Attribute map should be empty", AttrMap->IsEmpty());
			CHECK_MESSAGE("Unexpected map size", AttrMap->Num() == 0);
			CHECK_MESSAGE("Unexpected map capacity", AttrMap->Max() == 0);
			CHECK_MESSAGE("Unexpected map value type", AttrMap->GetValueType() == FUAFTestAttribute::StaticStruct());

			CHECK_MESSAGE("Attribute map should be empty", !AttrMap->Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Attribute map should be empty", AttrMap->IndexOf(TEXT("TestValue0")) == INDEX_NONE);
			CHECK_MESSAGE("Attribute map should be empty", AttrMap->Find(TEXT("TestValue0")) == nullptr);

			bool bSuccess = true;

			auto AddAttr = [&](FName Name, FUAFTestAttribute& Value) -> bool
			{
				return AttrMap->AddWithSetter(Name, [&](const UScriptStruct* ValueType, uint8* OutValuePtr)
				{
					CHECK_MESSAGE("Attribute map unexpected type", ValueType == FUAFTestAttribute::StaticStruct());
					if (ValueType == FUAFTestAttribute::StaticStruct())
					{
						*reinterpret_cast<FUAFTestAttribute*>(OutValuePtr) = Value;
					}
				});
			};

			// Helper to read a typed value from a raw pointer returned by Find/iterator
			auto AsAttr = [](const uint8* Ptr) -> const FUAFTestAttribute&
			{
				return *reinterpret_cast<const FUAFTestAttribute*>(Ptr);
			};

			FUAFTestAttribute Value0{ 10 };
			FUAFTestAttribute Value1{ 20 };
			bSuccess &= AddAttr(TEXT("TestValue0"), Value0);
			bSuccess &= AddAttr(TEXT("TestValue1"), Value1);

			// Add a few more to trigger reallocation
			FUAFTestAttribute ValueA{ 30 };
			FUAFTestAttribute ValueB{ 40 };
			FUAFTestAttribute ValueC{ 50 };
			bSuccess &= AddAttr(TEXT("TestValueA"), ValueA);
			bSuccess &= AddAttr(TEXT("TestValueB"), ValueB);
			bSuccess &= AddAttr(TEXT("TestValueC"), ValueC);

			CHECK_MESSAGE("Failed to add values to map", bSuccess);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValue1")));
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValueA")));
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValueB")));
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValueC")));
			REQUIRE_MESSAGE("Failed to add value to map", AttrMap->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", AttrMap->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", AttrMap->IndexOf(TEXT("TestValueA")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", AttrMap->IndexOf(TEXT("TestValueB")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", AttrMap->IndexOf(TEXT("TestValueC")) != INDEX_NONE);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Find(TEXT("TestValue0")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Find(TEXT("TestValue1")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Find(TEXT("TestValueA")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Find(TEXT("TestValueB")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Find(TEXT("TestValueC")) != nullptr);
			CHECK_MESSAGE("Unexpected mapped value", AttrMap->GetName(AttrMap->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
			CHECK_MESSAGE("Unexpected mapped value", AttrMap->GetName(AttrMap->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
			CHECK_MESSAGE("Unexpected mapped value", AttrMap->GetName(AttrMap->IndexOf(TEXT("TestValueA"))) == TEXT("TestValueA"));
			CHECK_MESSAGE("Unexpected mapped value", AttrMap->GetName(AttrMap->IndexOf(TEXT("TestValueB"))) == TEXT("TestValueB"));
			CHECK_MESSAGE("Unexpected mapped value", AttrMap->GetName(AttrMap->IndexOf(TEXT("TestValueC"))) == TEXT("TestValueC"));
			CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMap->Find(TEXT("TestValue0"))).Value == Value0.Value);
			CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMap->Find(TEXT("TestValue1"))).Value == Value1.Value);
			CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMap->Find(TEXT("TestValueA"))).Value == ValueA.Value);
			CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMap->Find(TEXT("TestValueB"))).Value == ValueB.Value);
			CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMap->Find(TEXT("TestValueC"))).Value == ValueC.Value);

			// Add duplicate
			bSuccess = AddAttr(TEXT("TestValue0"), Value0);

			CHECK_MESSAGE("Did not failed to add duplicate value to map", !bSuccess);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValue0")));

			FUAFTestAttribute Value2{ -20 };
			bSuccess = AddAttr(TEXT("TestValue2"), Value2);

			CHECK_MESSAGE("Failed to add values to map", bSuccess);
			CHECK_MESSAGE("Failed to add value to map", AttrMap->Contains(TEXT("TestValue2")));

			bSuccess = AttrMap->Remove(TEXT("TestValue2"));

			CHECK_MESSAGE("Failed to remove value from map", bSuccess);
			CHECK_MESSAGE("Failed to remove value from map", !AttrMap->Contains(TEXT("TestValue2")));

			// Remove value not contained

			bSuccess = AttrMap->Remove(TEXT("TestValue2"));

			CHECK_MESSAGE("Did not failed to remove missing value from map", !bSuccess);
			CHECK_MESSAGE("Failed to remove value from map", !AttrMap->Contains(TEXT("TestValue2")));

			// Copy
			{
				FDynamicUnboundValueMap* AttrMapCopy = MakeDynamicUnboundValueMap(FUAFTestAttribute::StaticStruct(), Allocator);
				AttrMap->CopyTo(*AttrMapCopy);

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMapCopy->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapCopy->Num() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map capacity", AttrMapCopy->Max() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map value type", AttrMapCopy->GetValueType() == AttrMap->GetValueType());

				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue0")) != nullptr);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue1"))).Value == Value1.Value);

				ReleaseUnboundValueMap(AttrMapCopy);
			}

			// Move
			{
				const int32 NumValues = AttrMap->Num();
				const int32 MaxValues = AttrMap->Max();

				FDynamicUnboundValueMap* AttrMapMoved = MakeDynamicUnboundValueMap(FUAFTestAttribute::StaticStruct(), Allocator);
				AttrMap->MoveTo(*AttrMapMoved);

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMapMoved->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapMoved->Num() == NumValues);
				CHECK_MESSAGE("Unexpected map capacity", AttrMapMoved->Max() == MaxValues);
				CHECK_MESSAGE("Unexpected map value type", AttrMapMoved->GetValueType() == AttrMap->GetValueType());

				CHECK_MESSAGE("Attribute map should be empty", AttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMap->Num() == 0);
				CHECK_MESSAGE("Unexpected map size", AttrMap->Max() == 0);

				CHECK_MESSAGE("Failed to move map", AttrMapMoved->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to move map", AttrMapMoved->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to move map", AttrMapMoved->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
				REQUIRE_MESSAGE("Failed to move map", AttrMapMoved->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
				CHECK_MESSAGE("Failed to add value to map", AttrMapMoved->Find(TEXT("TestValue0")) != nullptr);
				CHECK_MESSAGE("Failed to add value to map", AttrMapMoved->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value", AttrMapMoved->GetName(AttrMapMoved->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
				CHECK_MESSAGE("Unexpected mapped value", AttrMapMoved->GetName(AttrMapMoved->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapMoved->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapMoved->Find(TEXT("TestValue1"))).Value == Value1.Value);

				// Move it back to restore the original
				AttrMapMoved->MoveTo(*AttrMap);

				CHECK_MESSAGE("Attribute map should be empty", AttrMapMoved->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapMoved->Num() == 0);
				CHECK_MESSAGE("Unexpected map capacity", AttrMapMoved->Max() == 0);

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMap->Num() == NumValues);
				CHECK_MESSAGE("Unexpected map capacity", AttrMap->Max() == MaxValues);

				ReleaseUnboundValueMap(AttrMapMoved);
			}

			// Duplicate
			{
				FDynamicUnboundValueMap* AttrMapCopy = static_cast<FDynamicUnboundValueMap*>(AttrMap->Duplicate(Allocator));

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMapCopy->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapCopy->Num() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map capacity", AttrMapCopy->Max() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map value type", AttrMapCopy->GetValueType() == AttrMap->GetValueType());

				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue0")) != nullptr);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue1"))).Value == Value1.Value);

				ReleaseUnboundValueMap(AttrMapCopy);
			}

			// Set sorted
			{
				FDynamicUnboundValueMap* AttrMapCopy = MakeDynamicUnboundValueMap(FUAFTestAttribute::StaticStruct(), Allocator);

				AttrMapCopy->SetSorted(
					AttrMap->Num(),
					[&AttrMap](int32 Index) { return AttrMap->GetName(Index); },
					[&AttrMap](int32 Index) { return AttrMap->GetValueView(Index); });

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMapCopy->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapCopy->Num() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map capacity", AttrMapCopy->Max() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map value type", AttrMapCopy->GetValueType() == AttrMap->GetValueType());

				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue0")) != nullptr);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue1"))).Value == Value1.Value);

				ReleaseUnboundValueMap(AttrMapCopy);
			}

			// Set unsorted
			{
				FDynamicUnboundValueMap* AttrMapCopy = MakeDynamicUnboundValueMap(FUAFTestAttribute::StaticStruct(), Allocator);

				AttrMapCopy->SetUnsorted(
					AttrMap->Num(),
					[&AttrMap](int32 Index) { return AttrMap->GetName(AttrMap->Num() - Index - 1); },
					[&AttrMap](int32 Index) { return AttrMap->GetValueView(AttrMap->Num() - Index - 1); });

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMapCopy->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapCopy->Num() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map capacity", AttrMapCopy->Max() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map value type", AttrMapCopy->GetValueType() == AttrMap->GetValueType());

				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue0")) != nullptr);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue1"))).Value == Value1.Value);

				ReleaseUnboundValueMap(AttrMapCopy);
			}

			// Append
			{
				FDynamicUnboundValueMap* AttrMapCopy = MakeDynamicUnboundValueMap(FUAFTestAttribute::StaticStruct(), Allocator);

				for (int32 Index = 0; Index < AttrMap->Num(); ++Index)
				{
					const bool bAppendSuccess = AttrMapCopy->Append(AttrMap->GetName(Index), AttrMap->GetValueView(Index));
					CHECK_MESSAGE("Failed to append", bAppendSuccess);
				}

				CHECK_MESSAGE("Attribute map should not be empty", !AttrMapCopy->IsEmpty());
				CHECK_MESSAGE("Unexpected map size", AttrMapCopy->Num() == AttrMap->Num());
				CHECK_MESSAGE("Unexpected map value type", AttrMapCopy->GetValueType() == AttrMap->GetValueType());

				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to copy map", AttrMapCopy->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue0")) != INDEX_NONE);
				REQUIRE_MESSAGE("Failed to copy map", AttrMapCopy->IndexOf(TEXT("TestValue1")) != INDEX_NONE);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue0")) != nullptr);
				CHECK_MESSAGE("Failed to add value to map", AttrMapCopy->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
				CHECK_MESSAGE("Unexpected mapped value", AttrMapCopy->GetName(AttrMapCopy->IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", AsAttr(AttrMapCopy->Find(TEXT("TestValue1"))).Value == Value1.Value);

				ReleaseUnboundValueMap(AttrMapCopy);
			}

			// Iterators
			{
				const auto GetNameProjection = [](const FDynamicUnboundValueMap::FIterator& It) { return It.GetName(); };
				const auto GetNameProjectionConst = [](const FDynamicUnboundValueMap::FConstIterator& It) { return It.GetName(); };
				const auto GetValueProjection = [](const FDynamicUnboundValueMap::FIterator& It)
				{
					return *reinterpret_cast<const FUAFTestAttribute*>(It.GetValue());
				};
				const auto GetValueProjectionConst = [](const FDynamicUnboundValueMap::FConstIterator& It)
				{
					return *reinterpret_cast<const FUAFTestAttribute*>(It.GetValue());
				};
				const auto TestValuePredicate = [](const FUAFTestAttribute& LHS, const FUAFTestAttribute& RHS) { return LHS.Value == RHS.Value; };

				CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(AttrMap->CreateIterator()) == 5);
				CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(AttrMap->CreateConstIterator()) == 5);

				CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(AttrMap->CreateIterator(), GetNameProjection, FNameFastLess()));
				CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(AttrMap->CreateConstIterator(), GetNameProjectionConst, FNameFastLess()));

				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateIterator(), FName(TEXT("TestValue0")), GetNameProjection));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateIterator(), FName(TEXT("TestValue1")), GetNameProjection));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateIterator(), FName(TEXT("TestValueA")), GetNameProjection));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateIterator(), FName(TEXT("TestValueB")), GetNameProjection));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateIterator(), FName(TEXT("TestValueC")), GetNameProjection));

				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateIterator(), Value0, GetValueProjection, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateIterator(), Value1, GetValueProjection, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateIterator(), ValueA, GetValueProjection, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateIterator(), ValueB, GetValueProjection, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateIterator(), ValueC, GetValueProjection, TestValuePredicate));

				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateConstIterator(), FName(TEXT("TestValue0")), GetNameProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateConstIterator(), FName(TEXT("TestValue1")), GetNameProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateConstIterator(), FName(TEXT("TestValueA")), GetNameProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateConstIterator(), FName(TEXT("TestValueB")), GetNameProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(AttrMap->CreateConstIterator(), FName(TEXT("TestValueC")), GetNameProjectionConst));

				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateConstIterator(), Value0, GetValueProjectionConst, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateConstIterator(), Value1, GetValueProjectionConst, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateConstIterator(), ValueA, GetValueProjectionConst, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateConstIterator(), ValueB, GetValueProjectionConst, TestValuePredicate));
				CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(AttrMap->CreateConstIterator(), ValueC, GetValueProjectionConst, TestValuePredicate));
			}

			// Reset
			{
				const int32 PreResetMax = AttrMap->Max();
				UScriptStruct* PreResetValueType = AttrMap->GetValueType();

				CHECK_MESSAGE("Map should not be empty before reset", !AttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected map size before reset", AttrMap->Num() == 5);
				CHECK_MESSAGE("Unexpected map capacity before reset", PreResetMax >= 5);

				AttrMap->Reset();

				CHECK_MESSAGE("Map should be empty after reset", AttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected map size after reset", AttrMap->Num() == 0);
				CHECK_MESSAGE("Reset should preserve reserved capacity", AttrMap->Max() == PreResetMax);
				CHECK_MESSAGE("Reset should preserve value type", AttrMap->GetValueType() == PreResetValueType);

				CHECK_MESSAGE("Map should not contain values after reset", !AttrMap->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Map should not contain values after reset", !AttrMap->Contains(TEXT("TestValue1")));
				CHECK_MESSAGE("Map should not contain values after reset", !AttrMap->Contains(TEXT("TestValueA")));
				CHECK_MESSAGE("Map should not contain values after reset", !AttrMap->Contains(TEXT("TestValueB")));
				CHECK_MESSAGE("Map should not contain values after reset", !AttrMap->Contains(TEXT("TestValueC")));

				CHECK_MESSAGE("Map should not contain values after reset", AttrMap->IndexOf(TEXT("TestValue0")) == INDEX_NONE);
				CHECK_MESSAGE("Map should not contain values after reset", AttrMap->Find(TEXT("TestValue0")) == nullptr);

				CHECK_MESSAGE("Iterator should be empty after reset", IteratorSize(AttrMap->CreateIterator()) == 0);
				CHECK_MESSAGE("Iterator should be empty after reset", IteratorSize(AttrMap->CreateConstIterator()) == 0);

				// Re-adding after reset should work and reuse the preserved capacity
				bSuccess = true;
				bSuccess &= AddAttr(TEXT("TestValue0"), Value0);
				bSuccess &= AddAttr(TEXT("TestValue1"), Value1);

				CHECK_MESSAGE("Failed to add values to map after reset", bSuccess);
				CHECK_MESSAGE("Unexpected map size after re-adding", AttrMap->Num() == 2);
				CHECK_MESSAGE("Reset should preserve reserved capacity for re-adding", AttrMap->Max() == PreResetMax);
				CHECK_MESSAGE("Failed to add value to map after reset", AttrMap->Contains(TEXT("TestValue0")));
				CHECK_MESSAGE("Failed to add value to map after reset", AttrMap->Contains(TEXT("TestValue1")));
				REQUIRE_MESSAGE("Failed to add value to map after reset", AttrMap->Find(TEXT("TestValue0")) != nullptr);
				REQUIRE_MESSAGE("Failed to add value to map after reset", AttrMap->Find(TEXT("TestValue1")) != nullptr);
				CHECK_MESSAGE("Unexpected mapped value after reset", AsAttr(AttrMap->Find(TEXT("TestValue0"))).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value after reset", AsAttr(AttrMap->Find(TEXT("TestValue1"))).Value == Value1.Value);

				// Reset again, then reset on an already empty map to verify idempotency
				AttrMap->Reset();

				CHECK_MESSAGE("Map should be empty after second reset", AttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected map size after second reset", AttrMap->Num() == 0);
				CHECK_MESSAGE("Reset should preserve reserved capacity", AttrMap->Max() == PreResetMax);

				AttrMap->Reset();

				CHECK_MESSAGE("Map should be empty after reset on empty map", AttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected map size after reset on empty map", AttrMap->Num() == 0);
				CHECK_MESSAGE("Reset on empty map should preserve reserved capacity", AttrMap->Max() == PreResetMax);
			}

			ReleaseUnboundValueMap(AttrMap);
		}
	}
}
