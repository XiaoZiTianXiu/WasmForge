// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "IteratorTestUtils.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/UnboundMapCollection.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	TEST_CASE("UAF.ValueRuntime.UnboundMapCollection", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		{
			FUnboundMapCollectionHeap Collection;

			CHECK_MESSAGE("Collection should be empty", Collection.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap = Collection.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap != nullptr);

			TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMap = Cast<FBoneTransformAnimationAttribute>(Collection.Add(FBoneTransformAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Bone map should be valid", BoneMap != nullptr);

			TUnboundValueMap<FIntegerAnimationAttribute>* IntMap = MakeUnboundValueMap<FIntegerAnimationAttribute>(Collection.GetAllocator());
			REQUIRE_MESSAGE("Integer map should be valid", IntMap != nullptr);
			bool bAdded = Collection.Add(IntMap);
			REQUIRE_MESSAGE("Integer map should be added", bAdded);

			// Can't add twice
			bAdded = Collection.Add(IntMap);
			CHECK_MESSAGE("Integer map should not be added", !bAdded);

			CHECK_MESSAGE("Collection should not be empty", !Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 3);

			CHECK_MESSAGE("Unexpected result from Find", FloatMap == Collection.Find<FFloatAnimationAttribute>());
			CHECK_MESSAGE("Unexpected result from Find", BoneMap == Collection.Find(FBoneTransformAnimationAttribute::StaticStruct()));

			CHECK_MESSAGE("Failed to remove map", Collection.Remove(FloatMap));
			CHECK_MESSAGE("Failed to remove map", Collection.Remove(FBoneTransformAnimationAttribute::StaticStruct()));
			CHECK_MESSAGE("Failed to remove map", Collection.Remove(IntMap));

			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find<FFloatAnimationAttribute>());
			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find(FBoneTransformAnimationAttribute::StaticStruct()));

			CHECK_MESSAGE("Collection should be empty", Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 0);

			FloatMap = Collection.FindOrAdd<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap != nullptr);

			BoneMap = Cast<FBoneTransformAnimationAttribute>(Collection.FindOrAdd(FBoneTransformAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Bone map should be valid", BoneMap != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 2);

			CHECK_MESSAGE("Unexpected result from FindOrAdd", FloatMap == Collection.FindOrAdd<FFloatAnimationAttribute>());
			CHECK_MESSAGE("Unexpected result from FindOrAdd", BoneMap == Collection.FindOrAdd(FBoneTransformAnimationAttribute::StaticStruct()));

			CHECK_MESSAGE("Attribute collection should not be empty", !Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 2);

			// Append
			{
				FUnboundMapCollectionHeap CollectionCopy;

				for (auto It = Collection.CreateConstIterator(); It; ++It)
				{
					FUnboundValueMap* MapCopy = It.GetMap()->Duplicate(CollectionCopy.GetAllocator());
					const bool bAppended = CollectionCopy.Append(MapCopy);
					CHECK_MESSAGE("Map should be appended", bAppended);
				}

				CHECK_MESSAGE("Collection should not be empty", CollectionCopy.IsEmpty() == Collection.IsEmpty());
				CHECK_MESSAGE("Unexpected map count", CollectionCopy.Num() == Collection.Num());

				TUnboundValueMap<FFloatAnimationAttribute>* FloatMapCopy = CollectionCopy.Find<FFloatAnimationAttribute>();
				REQUIRE_MESSAGE("Float map should be valid", FloatMapCopy != nullptr);

				TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMapCopy = Cast<FBoneTransformAnimationAttribute>(CollectionCopy.Find(FBoneTransformAnimationAttribute::StaticStruct()));
				REQUIRE_MESSAGE("Bone map should be valid", BoneMapCopy != nullptr);

				CHECK_MESSAGE("Map instances should be duplicated", FloatMap != FloatMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", BoneMap != BoneMapCopy);
			}

			// Copy constructor
			{
				FUnboundMapCollectionHeap CollectionCopy(Collection);

				CHECK_MESSAGE("Collection should not be empty", CollectionCopy.IsEmpty() == Collection.IsEmpty());
				CHECK_MESSAGE("Unexpected map count", CollectionCopy.Num() == Collection.Num());

				TUnboundValueMap<FFloatAnimationAttribute>* FloatMapCopy = CollectionCopy.Find<FFloatAnimationAttribute>();
				REQUIRE_MESSAGE("Float map should be valid", FloatMapCopy != nullptr);

				TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMapCopy = Cast<FBoneTransformAnimationAttribute>(CollectionCopy.Find(FBoneTransformAnimationAttribute::StaticStruct()));
				REQUIRE_MESSAGE("Bone map should be valid", BoneMapCopy != nullptr);

				CHECK_MESSAGE("Map instances should be duplicated", FloatMap != FloatMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", BoneMap != BoneMapCopy);

				// Move constructor
				{
					FUnboundMapCollectionHeap CollectionMoved(MoveTemp(CollectionCopy));

					CHECK_MESSAGE("Collection should be empty", CollectionCopy.IsEmpty());
					CHECK_MESSAGE("Collection should not be empty", !CollectionMoved.IsEmpty());
					CHECK_MESSAGE("Unexpected map count", CollectionMoved.Num() == Collection.Num());

					TUnboundValueMap<FFloatAnimationAttribute>* FloatMapMoved = CollectionMoved.Find<FFloatAnimationAttribute>();
					REQUIRE_MESSAGE("Float map should be valid", FloatMapMoved != nullptr);

					TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMapMoved = Cast<FBoneTransformAnimationAttribute>(CollectionMoved.Find(FBoneTransformAnimationAttribute::StaticStruct()));
					REQUIRE_MESSAGE("Bone map should be valid", BoneMapMoved != nullptr);

					CHECK_MESSAGE("Set map instances should be moved", FloatMapMoved == FloatMapCopy);
					CHECK_MESSAGE("Set map instances should be moved", BoneMapMoved == BoneMapCopy);
				}
			}

			// Copy assignment
			{
				FUnboundMapCollectionHeap CollectionCopy;
				CollectionCopy = Collection;

				CHECK_MESSAGE("Collection should not be empty", CollectionCopy.IsEmpty() == Collection.IsEmpty());
				CHECK_MESSAGE("Unexpected map count", CollectionCopy.Num() == Collection.Num());

				TUnboundValueMap<FFloatAnimationAttribute>* FloatMapCopy = CollectionCopy.Find<FFloatAnimationAttribute>();
				REQUIRE_MESSAGE("Float map should be valid", FloatMapCopy != nullptr);

				TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMapCopy = Cast<FBoneTransformAnimationAttribute>(CollectionCopy.Find(FBoneTransformAnimationAttribute::StaticStruct()));
				REQUIRE_MESSAGE("Bone map should be valid", BoneMapCopy != nullptr);

				CHECK_MESSAGE("Map instances should be duplicated", FloatMap != FloatMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", BoneMap != BoneMapCopy);

				// Move assignment
				{
					FUnboundMapCollectionHeap CollectionMoved;
					CollectionMoved = MoveTemp(CollectionCopy);

					CHECK_MESSAGE("Collection should be empty", CollectionCopy.IsEmpty());
					CHECK_MESSAGE("Collection should not be empty", !CollectionMoved.IsEmpty());
					CHECK_MESSAGE("Unexpected map count", CollectionMoved.Num() == Collection.Num());

					TUnboundValueMap<FFloatAnimationAttribute>* FloatMapMoved = CollectionMoved.Find<FFloatAnimationAttribute>();
					REQUIRE_MESSAGE("Float map should be valid", FloatMapMoved != nullptr);

					TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMapMoved = Cast<FBoneTransformAnimationAttribute>(CollectionMoved.Find(FBoneTransformAnimationAttribute::StaticStruct()));
					REQUIRE_MESSAGE("Bone map should be valid", BoneMapMoved != nullptr);

					CHECK_MESSAGE("Map instances should be moved", FloatMapMoved == FloatMapCopy);
					CHECK_MESSAGE("Map instances should be moved", BoneMapMoved == BoneMapCopy);
				}
			}

			// Iterators
			{
				const auto GetMapValueTypeProjection = [](const typename FUnboundMapCollection::FIterator& It) { return It.GetValueType(); };
				const auto GetMapValueTypeProjectionConst = [](const typename FUnboundMapCollection::FConstIterator& It) { return It.GetValueType(); };
				const auto GetMapProjection = [](const typename FUnboundMapCollection::FIterator& It) { return It.GetMap(); };
				const auto GetMapProjectionConst = [](const typename FUnboundMapCollection::FConstIterator& It) { return It.GetMap(); };

				CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(Collection.CreateIterator()) == 2);
				CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(Collection.CreateConstIterator()) == 2);

				CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(Collection.CreateIterator(), GetMapValueTypeProjection, TLess<UScriptStruct*>()));
				CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(Collection.CreateConstIterator(), GetMapValueTypeProjectionConst, TLess<UScriptStruct*>()));

				CHECK_MESSAGE("Iterator did not contain expected map", FindWithBy(Collection.CreateIterator(), FloatMap, GetMapProjection));
				CHECK_MESSAGE("Iterator did not contain expected map", FindWithBy(Collection.CreateIterator(), BoneMap, GetMapProjection));

				CHECK_MESSAGE("Iterator did not contain expected map", FindWithBy(Collection.CreateConstIterator(), FloatMap, GetMapProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected map", FindWithBy(Collection.CreateConstIterator(), BoneMap, GetMapProjectionConst));
			}
		}
	}
}
