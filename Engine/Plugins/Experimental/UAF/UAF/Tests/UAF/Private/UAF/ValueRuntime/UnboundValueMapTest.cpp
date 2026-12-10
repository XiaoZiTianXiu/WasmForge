// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Algo/Find.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "IteratorTestUtils.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/UnboundValueMap.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	// The TUnboundValueMap behavior is identical for every value type, so the tests below are written once as
	// templated helpers and instantiated for each representative value type (trivially copyable float, struct with
	// a fuzzy equality via FTransform, and a heap-allocating FString). Splitting the original monolithic test case
	// this way keeps each scenario small and isolated while still covering all value types.

	namespace UnboundValueMapTest
	{
		// The set of sample values shared by every scenario. Value0/Value1/ValueA/ValueB/ValueC are added to the map
		// to force a reallocation, while Value2 is used to exercise add-then-remove.
		template <typename AttributeType>
		struct TSampleValues
		{
			AttributeType Value0;
			AttributeType Value1;
			AttributeType ValueA;
			AttributeType ValueB;
			AttributeType ValueC;
			AttributeType Value2;
		};

		// Per-type sample values and equality. Specialized below for each value type under test.
		template <typename AttributeType>
		TSampleValues<AttributeType> MakeSampleValues();

		template <typename AttributeType>
		bool ValuesEqual(const AttributeType& Lhs, const AttributeType& Rhs);

		template <>
		TSampleValues<FFloatAnimationAttribute> MakeSampleValues<FFloatAnimationAttribute>()
		{
			return TSampleValues<FFloatAnimationAttribute>{
				FFloatAnimationAttribute{ 123.44f },
				FFloatAnimationAttribute{ -123.44f },
				FFloatAnimationAttribute{ 14.5f },
				FFloatAnimationAttribute{ 117.8f },
				FFloatAnimationAttribute{ 0.1345f },
				FFloatAnimationAttribute{ -0.13544f } };
		}

		template <>
		bool ValuesEqual<FFloatAnimationAttribute>(const FFloatAnimationAttribute& Lhs, const FFloatAnimationAttribute& Rhs)
		{
			return Lhs.Value == Rhs.Value;
		}

		template <>
		TSampleValues<FBoneTransformAnimationAttribute> MakeSampleValues<FBoneTransformAnimationAttribute>()
		{
			return TSampleValues<FBoneTransformAnimationAttribute>{
				FBoneTransformAnimationAttribute{ FTransform::Identity },
				FBoneTransformAnimationAttribute{ FTransform(FVector(1.2, 3.4, 5.6)) },
				FBoneTransformAnimationAttribute{ FTransform(FVector(14.5, 3.4, 5.6)) },
				FBoneTransformAnimationAttribute{ FTransform(FVector(1.2, 117.8, 5.6)) },
				FBoneTransformAnimationAttribute{ FTransform(FVector(1.2, 3.4, 0.1345)) },
				FBoneTransformAnimationAttribute{ FTransform(FVector(0.233, 331.54, 571.146)) } };
		}

		template <>
		bool ValuesEqual<FBoneTransformAnimationAttribute>(const FBoneTransformAnimationAttribute& Lhs, const FBoneTransformAnimationAttribute& Rhs)
		{
			return Lhs.Value.Equals(Rhs.Value);
		}

		template <>
		TSampleValues<FStringAnimationAttribute> MakeSampleValues<FStringAnimationAttribute>()
		{
			return TSampleValues<FStringAnimationAttribute>{
				FStringAnimationAttribute{ TEXT("FooBar") },
				FStringAnimationAttribute{ TEXT("Sweet123") },
				FStringAnimationAttribute{ TEXT("someValue154") },
				FStringAnimationAttribute{ TEXT("moreValj190") },
				FStringAnimationAttribute{ TEXT("test914") },
				FStringAnimationAttribute{ TEXT("01Wow") } };
		}

		template <>
		bool ValuesEqual<FStringAnimationAttribute>(const FStringAnimationAttribute& Lhs, const FStringAnimationAttribute& Rhs)
		{
			return Lhs.Value == Rhs.Value;
		}

		// Creates a map populated with the five standard values, forcing at least one reallocation.
		template <typename AttributeType>
		TUnboundValueMap<AttributeType>& MakePopulatedMap(FReallocFun Allocator, const TSampleValues<AttributeType>& Values)
		{
			TUnboundValueMap<AttributeType>& Map = *MakeUnboundValueMap<AttributeType>(Allocator);

			bool bSuccess = true;
			bSuccess &= Map.Add(TEXT("TestValue0"), Values.Value0);
			bSuccess &= Map.Add(TEXT("TestValue1"), Values.Value1);
			bSuccess &= Map.Add(TEXT("TestValueA"), Values.ValueA);
			bSuccess &= Map.Add(TEXT("TestValueB"), Values.ValueB);
			bSuccess &= Map.Add(TEXT("TestValueC"), Values.ValueC);
			CHECK_MESSAGE("Failed to populate map", bSuccess);

			return Map;
		}

		// Verifies that a map produced by copy/move/duplicate/append style operations contains the first two values.
		template <typename AttributeType>
		void VerifyContainsValue0And1(TUnboundValueMap<AttributeType>& Map, const TSampleValues<AttributeType>& Values)
		{
			CHECK_MESSAGE("Failed to copy map", Map.Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Failed to copy map", Map.Contains(TEXT("TestValue1")));
			REQUIRE_MESSAGE("Failed to copy map", Map.IndexOf(TEXT("TestValue0")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to copy map", Map.IndexOf(TEXT("TestValue1")) != INDEX_NONE);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValue0")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValue1")) != nullptr);
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValue0"))), Values.Value0));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValue1"))), Values.Value1));
		}

		template <typename AttributeType>
		void RunEmptyMapTest(FReallocFun Allocator)
		{
			TUnboundValueMap<AttributeType>& Map = *MakeUnboundValueMap<AttributeType>(Allocator);

			CHECK_MESSAGE("Attribute map should be empty", Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", Map.Num() == 0);
			CHECK_MESSAGE("Unexpected map capacity", Map.Max() == 0);
			CHECK_MESSAGE("Unexpected map value type", Map.GetValueType() == AttributeType::StaticStruct());

			CHECK_MESSAGE("Attribute map should be empty", !Map.Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Attribute map should be empty", Map.IndexOf(TEXT("TestValue0")) == INDEX_NONE);
			CHECK_MESSAGE("Attribute map should be empty", Map.Find(TEXT("TestValue0")) == nullptr);

			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunAddAndQueryTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValue1")));
			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValueA")));
			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValueB")));
			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValueC")));
			REQUIRE_MESSAGE("Failed to add value to map", Map.IndexOf(TEXT("TestValue0")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", Map.IndexOf(TEXT("TestValue1")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", Map.IndexOf(TEXT("TestValueA")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", Map.IndexOf(TEXT("TestValueB")) != INDEX_NONE);
			REQUIRE_MESSAGE("Failed to add value to map", Map.IndexOf(TEXT("TestValueC")) != INDEX_NONE);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValue0")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValue1")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValueA")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValueB")) != nullptr);
			CHECK_MESSAGE("Failed to add value to map", Map.Find(TEXT("TestValueC")) != nullptr);
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValue0"))) == TEXT("TestValue0"));
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValue1"))) == TEXT("TestValue1"));
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValueA"))) == TEXT("TestValueA"));
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValueB"))) == TEXT("TestValueB"));
			CHECK_MESSAGE("Unexpected mapped value", Map.GetName(Map.IndexOf(TEXT("TestValueC"))) == TEXT("TestValueC"));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValue0"))), Values.Value0));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValue1"))), Values.Value1));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValueA"))), Values.ValueA));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValueB"))), Values.ValueB));
			CHECK_MESSAGE("Unexpected mapped value", ValuesEqual(Map.GetValue(Map.IndexOf(TEXT("TestValueC"))), Values.ValueC));

			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunAddDuplicateTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			const bool bSuccess = Map.Add(TEXT("TestValue0"), Values.Value0);

			CHECK_MESSAGE("Did not failed to add duplicate value to map", !bSuccess);
			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValue0")));

			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunRemoveTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			bool bSuccess = Map.Add(TEXT("TestValue2"), Values.Value2);

			CHECK_MESSAGE("Failed to add values to map", bSuccess);
			CHECK_MESSAGE("Failed to add value to map", Map.Contains(TEXT("TestValue2")));

			bSuccess = Map.Remove(TEXT("TestValue2"));

			CHECK_MESSAGE("Failed to remove value from map", bSuccess);
			CHECK_MESSAGE("Failed to remove value from map", !Map.Contains(TEXT("TestValue2")));

			// Remove value not contained
			bSuccess = Map.Remove(TEXT("TestValue2"));

			CHECK_MESSAGE("Did not failed to remove missing value from map", !bSuccess);
			CHECK_MESSAGE("Failed to remove value from map", !Map.Contains(TEXT("TestValue2")));

			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunCopyToTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			TUnboundValueMap<AttributeType>& MapCopy = *MakeUnboundValueMap<AttributeType>(Allocator);
			Map.CopyTo(MapCopy);

			CHECK_MESSAGE("Attribute map should not be empty", !MapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapCopy.Num() == Map.Num());
			CHECK_MESSAGE("Unexpected map capacity", MapCopy.Max() == Map.Num());
			CHECK_MESSAGE("Unexpected map value type", MapCopy.GetValueType() == Map.GetValueType());

			VerifyContainsValue0And1(MapCopy, Values);

			ReleaseUnboundValueMap(&MapCopy);
			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunMoveToTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			const int32 NumValues = Map.Num();
			const int32 MaxValues = Map.Max();

			TUnboundValueMap<AttributeType>& MapMoved = *MakeUnboundValueMap<AttributeType>(Allocator);
			Map.MoveTo(MapMoved);

			CHECK_MESSAGE("Attribute map should not be empty", !MapMoved.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapMoved.Num() == NumValues);
			CHECK_MESSAGE("Unexpected map capacity", MapMoved.Max() == MaxValues);
			CHECK_MESSAGE("Unexpected map value type", MapMoved.GetValueType() == Map.GetValueType());

			CHECK_MESSAGE("Attribute map should be empty", Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", Map.Num() == 0);
			CHECK_MESSAGE("Unexpected map size", Map.Max() == 0);

			VerifyContainsValue0And1(MapMoved, Values);

			// Move it back to restore the original
			MapMoved.MoveTo(Map);

			CHECK_MESSAGE("Attribute map should be empty", MapMoved.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapMoved.Num() == 0);
			CHECK_MESSAGE("Unexpected map capacity", MapMoved.Max() == 0);

			CHECK_MESSAGE("Attribute map should not be empty", !Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", Map.Num() == NumValues);
			CHECK_MESSAGE("Unexpected map capacity", Map.Max() == MaxValues);

			ReleaseUnboundValueMap(&MapMoved);
			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunDuplicateTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			TUnboundValueMap<AttributeType>& MapCopy = *reinterpret_cast<TUnboundValueMap<AttributeType>*>(Map.Duplicate(Allocator));

			CHECK_MESSAGE("Attribute map should not be empty", !MapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapCopy.Num() == Map.Num());
			CHECK_MESSAGE("Unexpected map capacity", MapCopy.Max() == Map.Num());
			CHECK_MESSAGE("Unexpected map value type", MapCopy.GetValueType() == Map.GetValueType());

			VerifyContainsValue0And1(MapCopy, Values);

			ReleaseUnboundValueMap(&MapCopy);
			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunSetSortedTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			TUnboundValueMap<AttributeType>& MapCopy = *MakeUnboundValueMap<AttributeType>(Allocator);

			MapCopy.SetSorted(
				Map.Num(),
				[&Map](int32 Index) { return Map.GetName(Index); },
				[&Map](int32 Index) { return Map.GetValue(Index); });

			CHECK_MESSAGE("Attribute map should not be empty", !MapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapCopy.Num() == Map.Num());
			CHECK_MESSAGE("Unexpected map capacity", MapCopy.Max() == Map.Num());
			CHECK_MESSAGE("Unexpected map value type", MapCopy.GetValueType() == Map.GetValueType());

			VerifyContainsValue0And1(MapCopy, Values);

			ReleaseUnboundValueMap(&MapCopy);
			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunSetUnsortedTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			TUnboundValueMap<AttributeType>& MapCopy = *MakeUnboundValueMap<AttributeType>(Allocator);

			// Feed the values in reverse order to exercise the internal sort
			MapCopy.SetUnsorted(
				Map.Num(),
				[&Map](int32 Index) { return Map.GetName(Map.Num() - Index - 1); },
				[&Map](int32 Index) { return Map.GetValue(Map.Num() - Index - 1); });

			CHECK_MESSAGE("Attribute map should not be empty", !MapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapCopy.Num() == Map.Num());
			CHECK_MESSAGE("Unexpected map capacity", MapCopy.Max() == Map.Num());
			CHECK_MESSAGE("Unexpected map value type", MapCopy.GetValueType() == Map.GetValueType());

			VerifyContainsValue0And1(MapCopy, Values);

			ReleaseUnboundValueMap(&MapCopy);
			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunAppendTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			TUnboundValueMap<AttributeType>& MapCopy = *MakeUnboundValueMap<AttributeType>(Allocator);

			for (int32 Index = 0; Index < Map.Num(); ++Index)
			{
				const bool bAppendSuccess = MapCopy.Append(Map.GetName(Index), Map.GetValue(Index));
				CHECK_MESSAGE("Failed to append", bAppendSuccess);
			}

			CHECK_MESSAGE("Attribute map should not be empty", !MapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected map size", MapCopy.Num() == Map.Num());
			CHECK_MESSAGE("Unexpected map value type", MapCopy.GetValueType() == Map.GetValueType());

			VerifyContainsValue0And1(MapCopy, Values);

			ReleaseUnboundValueMap(&MapCopy);
			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunIteratorsTest(FReallocFun Allocator)
		{
			using FMapType = TUnboundValueMap<AttributeType>;

			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			const auto GetNameProjection = [](const typename FMapType::FIterator& It) { return It.GetName(); };
			const auto GetNameProjectionConst = [](const typename FMapType::FConstIterator& It) { return It.GetName(); };
			const auto GetValueProjection = [](const typename FMapType::FIterator& It) { return *It.GetValue(); };
			const auto GetValueProjectionConst = [](const typename FMapType::FConstIterator& It) { return *It.GetValue(); };
			const auto TestValuePredicate = [](const AttributeType& Lhs, const AttributeType& Rhs) { return ValuesEqual(Lhs, Rhs); };

			CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(Map.CreateIterator()) == 5);
			CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(Map.CreateConstIterator()) == 5);

			CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(Map.CreateIterator(), GetNameProjection, FNameFastLess()));
			CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(Map.CreateConstIterator(), GetNameProjectionConst, FNameFastLess()));

			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateIterator(), FName(TEXT("TestValue0")), GetNameProjection));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateIterator(), FName(TEXT("TestValue1")), GetNameProjection));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateIterator(), FName(TEXT("TestValueA")), GetNameProjection));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateIterator(), FName(TEXT("TestValueB")), GetNameProjection));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateIterator(), FName(TEXT("TestValueC")), GetNameProjection));

			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateIterator(), Values.Value0, GetValueProjection, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateIterator(), Values.Value1, GetValueProjection, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateIterator(), Values.ValueA, GetValueProjection, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateIterator(), Values.ValueB, GetValueProjection, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateIterator(), Values.ValueC, GetValueProjection, TestValuePredicate));

			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateConstIterator(), FName(TEXT("TestValue0")), GetNameProjectionConst));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateConstIterator(), FName(TEXT("TestValue1")), GetNameProjectionConst));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateConstIterator(), FName(TEXT("TestValueA")), GetNameProjectionConst));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateConstIterator(), FName(TEXT("TestValueB")), GetNameProjectionConst));
			CHECK_MESSAGE("Iterator did not contain expected name", FindWithBy(Map.CreateConstIterator(), FName(TEXT("TestValueC")), GetNameProjectionConst));

			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateConstIterator(), Values.Value0, GetValueProjectionConst, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateConstIterator(), Values.Value1, GetValueProjectionConst, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateConstIterator(), Values.ValueA, GetValueProjectionConst, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateConstIterator(), Values.ValueB, GetValueProjectionConst, TestValuePredicate));
			CHECK_MESSAGE("Iterator did not contain expected value", FindWithByPredicate(Map.CreateConstIterator(), Values.ValueC, GetValueProjectionConst, TestValuePredicate));

			ReleaseUnboundValueMap(&Map);
		}

		template <typename AttributeType>
		void RunResetTest(FReallocFun Allocator)
		{
			const TSampleValues<AttributeType> Values = MakeSampleValues<AttributeType>();
			TUnboundValueMap<AttributeType>& Map = MakePopulatedMap<AttributeType>(Allocator, Values);

			const int32 PreResetMax = Map.Max();
			UScriptStruct* PreResetValueType = Map.GetValueType();

			CHECK_MESSAGE("Map should not be empty before reset", !Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size before reset", Map.Num() == 5);
			CHECK_MESSAGE("Unexpected map capacity before reset", PreResetMax >= 5);

			Map.Reset();

			CHECK_MESSAGE("Map should be empty after reset", Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size after reset", Map.Num() == 0);
			CHECK_MESSAGE("Reset should preserve reserved capacity", Map.Max() == PreResetMax);
			CHECK_MESSAGE("Reset should preserve value type", Map.GetValueType() == PreResetValueType);

			CHECK_MESSAGE("Map should not contain values after reset", !Map.Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Map should not contain values after reset", !Map.Contains(TEXT("TestValue1")));
			CHECK_MESSAGE("Map should not contain values after reset", !Map.Contains(TEXT("TestValueA")));
			CHECK_MESSAGE("Map should not contain values after reset", !Map.Contains(TEXT("TestValueB")));
			CHECK_MESSAGE("Map should not contain values after reset", !Map.Contains(TEXT("TestValueC")));

			CHECK_MESSAGE("Map should not contain values after reset", Map.IndexOf(TEXT("TestValue0")) == INDEX_NONE);
			CHECK_MESSAGE("Map should not contain values after reset", Map.Find(TEXT("TestValue0")) == nullptr);

			CHECK_MESSAGE("Iterator should be empty after reset", IteratorSize(Map.CreateIterator()) == 0);
			CHECK_MESSAGE("Iterator should be empty after reset", IteratorSize(Map.CreateConstIterator()) == 0);

			// Re-adding after reset should work and reuse the preserved capacity
			bool bSuccess = true;
			bSuccess &= Map.Add(TEXT("TestValue0"), Values.Value0);
			bSuccess &= Map.Add(TEXT("TestValue1"), Values.Value1);

			CHECK_MESSAGE("Failed to add values to map after reset", bSuccess);
			CHECK_MESSAGE("Unexpected map size after re-adding", Map.Num() == 2);
			CHECK_MESSAGE("Reset should preserve reserved capacity for re-adding", Map.Max() == PreResetMax);
			CHECK_MESSAGE("Failed to add value to map after reset", Map.Contains(TEXT("TestValue0")));
			CHECK_MESSAGE("Failed to add value to map after reset", Map.Contains(TEXT("TestValue1")));
			REQUIRE_MESSAGE("Failed to add value to map after reset", Map.Find(TEXT("TestValue0")) != nullptr);
			REQUIRE_MESSAGE("Failed to add value to map after reset", Map.Find(TEXT("TestValue1")) != nullptr);
			CHECK_MESSAGE("Unexpected mapped value after reset", ValuesEqual(*Map.Find(TEXT("TestValue0")), Values.Value0));
			CHECK_MESSAGE("Unexpected mapped value after reset", ValuesEqual(*Map.Find(TEXT("TestValue1")), Values.Value1));

			// Reset again, then reset on an already empty map to verify idempotency
			Map.Reset();

			CHECK_MESSAGE("Map should be empty after second reset", Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size after second reset", Map.Num() == 0);
			CHECK_MESSAGE("Reset should preserve reserved capacity", Map.Max() == PreResetMax);

			Map.Reset();

			CHECK_MESSAGE("Map should be empty after reset on empty map", Map.IsEmpty());
			CHECK_MESSAGE("Unexpected map size after reset on empty map", Map.Num() == 0);
			CHECK_MESSAGE("Reset on empty map should preserve reserved capacity", Map.Max() == PreResetMax);

			ReleaseUnboundValueMap(&Map);
		}

		// Runs the given templated scenario against each representative value type within a single test case.
		template <template <typename> typename ScenarioType>
		void RunForAllValueTypes()
		{
			FReallocFun Allocator = &FAllocatorTypeTrait<FDefaultAllocator>::Realloc;

			ScenarioType<FFloatAnimationAttribute>::Run(Allocator);
			ScenarioType<FBoneTransformAnimationAttribute>::Run(Allocator);
			ScenarioType<FStringAnimationAttribute>::Run(Allocator);
		}

		// Scenario wrappers so the per-operation helpers can be passed to RunForAllValueTypes as a template template
		// argument. Each one simply forwards to the matching Run*Test helper.
#define UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(ScenarioName, HelperName) \
		template <typename AttributeType> \
		struct ScenarioName \
		{ \
			static void Run(FReallocFun Allocator) { HelperName<AttributeType>(Allocator); } \
		}

		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FEmptyMapScenario, RunEmptyMapTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FAddAndQueryScenario, RunAddAndQueryTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FAddDuplicateScenario, RunAddDuplicateTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FRemoveScenario, RunRemoveTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FCopyToScenario, RunCopyToTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FMoveToScenario, RunMoveToTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FDuplicateScenario, RunDuplicateTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FSetSortedScenario, RunSetSortedTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FSetUnsortedScenario, RunSetUnsortedTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FAppendScenario, RunAppendTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FIteratorsScenario, RunIteratorsTest);
		UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO(FResetScenario, RunResetTest);

#undef UAF_DEFINE_UNBOUND_VALUE_MAP_SCENARIO
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.Empty", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FEmptyMapScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.AddAndQuery", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FAddAndQueryScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.AddDuplicate", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FAddDuplicateScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.Remove", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FRemoveScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.CopyTo", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FCopyToScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.MoveTo", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FMoveToScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.Duplicate", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FDuplicateScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.SetSorted", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FSetSortedScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.SetUnsorted", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FSetUnsortedScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.Append", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FAppendScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.Iterators", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FIteratorsScenario>();
	}

	TEST_CASE("UAF.ValueRuntime.UnboundValueMap.Reset", "[UAF][unit][MustPass]")
	{
		UnboundValueMapTest::RunForAllValueTypes<UnboundValueMapTest::FResetScenario>();
	}
}
