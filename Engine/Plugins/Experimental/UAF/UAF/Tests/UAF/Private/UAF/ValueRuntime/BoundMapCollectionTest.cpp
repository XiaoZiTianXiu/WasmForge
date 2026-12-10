// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "IteratorTestUtils.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/BoundMapCollection.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	TEST_CASE("UAF.ValueRuntime.BoundMapCollection", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TStrongObjectPtr<UUAFAttributeSchema> Schema;
		{
			UAbstractSkeletonSetBinding* Binding = NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), UAbstractSkeletonSetBinding::StaticClass(), TEXT("TestBindingAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create binding asset", Binding != nullptr);
			Binding->AddDefaultAttributes();

			USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), USkeleton::StaticClass(), TEXT("TestSkeletonAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create skeleton asset", Skeleton != nullptr);

			{
				// Not terribly clean, we cast away the 'const' to modify the skeleton
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Root"), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Spine_01"), TEXT("Spine_01"), 1), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Spine_02"), TEXT("Spine_02"), 2), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Head"), TEXT("Head"), 3), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("LeftArm"), TEXT("LeftArm"), 3), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("RightArm"), TEXT("RightArm"), 3), FTransform::Identity);

				// When our modifier is destroyed here, it will rebuild the skeleton
			}

			REQUIRE_MESSAGE("Failed to build skeleton asset", Skeleton->GetReferenceSkeleton().GetNum() == 7);

			bool bSuccess = Binding->SetSkeleton(Skeleton);
			REQUIRE_MESSAGE("Failed to set skeleton on our binding", bSuccess);

			UAbstractSkeletonSetCollection* SetCollection = NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), UAbstractSkeletonSetCollection::StaticClass(), TEXT("TestSetCollectionAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create set collection asset", SetCollection != nullptr);

			FUAFSetGuid FullBodySetGuid = SetCollection->AddSet(TEXT("FullBody"), FUAFSetGuid());
			FUAFSetGuid UpperBodySetGuid = SetCollection->AddSet(TEXT("UpperBody"), FullBodySetGuid);

			bSuccess = Binding->SetSetCollection(SetCollection);
			REQUIRE_MESSAGE("Failed to set set collection on our binding", bSuccess);

			Binding->AddBoneToSet(TEXT("Root"), FullBodySetGuid);
			Binding->AddBoneToSet(TEXT("Pelvis"), FullBodySetGuid);
			Binding->AddBoneToSet(TEXT("Spine_01"), FullBodySetGuid);
			Binding->AddBoneToSet(TEXT("Spine_02"), FullBodySetGuid);
			Binding->AddAttributeToSet(TEXT("AttrFloat0"), FFloatAnimationAttribute::StaticStruct(), FullBodySetGuid);

			Binding->AddBoneToSet(TEXT("Head"), UpperBodySetGuid);
			Binding->AddBoneToSet(TEXT("LeftArm"), UpperBodySetGuid);
			Binding->AddBoneToSet(TEXT("RightArm"), UpperBodySetGuid);
			Binding->AddAttributeToSet(TEXT("AttrFloat1"), FFloatAnimationAttribute::StaticStruct(), UpperBodySetGuid);

			Schema = TStrongObjectPtr<UUAFAttributeSchema>(MakeAttributeSchema(Binding, nullptr));
			REQUIRE_MESSAGE("Attribute schema should be valid", Schema.IsValid());
		}

		{
			const FNamedSetSchema* FullBodySet = Schema->FindNamedSet(TEXT("FullBody"));
			REQUIRE_MESSAGE("FullBody named set should be valid", FullBodySet != nullptr);

			FBoundMapCollectionHeap Collection(*FullBodySet);

			CHECK_MESSAGE("Attribute collection should be empty", Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection.GetNamedSet() == FullBodySet);

			FAttributeMappingKey FloatToFloatKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap = Collection.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap != nullptr);

			FAttributeMappingKey FloatToIntegerKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FIntegerAnimationAttribute>();
			TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMap = MakeBoundValueMap<FIntegerAnimationAttribute>(FBoundValueMap::FConstructArgs(*FullBodySet->FindTypedSet<FFloatAnimationAttribute>(), FIntegerAnimationAttribute::StaticStruct(), Collection.GetAllocator()));
			REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMap != nullptr);
			bool bAdded = Collection.Add(FloatToIntegerMap);
			REQUIRE_MESSAGE("Float->Integer map should be added", bAdded);

			// Can't add twice
			bAdded = Collection.Add(FloatToIntegerMap);
			CHECK_MESSAGE("Float->Integer map should not be added", !bAdded);

			FAttributeMappingKey FloatToStringKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FStringAnimationAttribute>();
			TBoundValueMap<FStringAnimationAttribute>* FloatToStringMap = Collection.Add<FStringAnimationAttribute>(FloatToStringKey);
			REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMap != nullptr);

			FAttributeMappingKey TransformToTransformKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FBoneTransformAnimationAttribute>();
			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap = Collection.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap != nullptr);

			FAttributeMappingKey TransformToFloatKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMap = Cast<FFloatAnimationAttribute>(Collection.Add(TransformToFloatKey));
			REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMap != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 5);

			CHECK_MESSAGE("Unexpected result from Find", FloatToFloatMap == Collection.Find<FFloatAnimationAttribute>(FloatToFloatKey));
			CHECK_MESSAGE("Unexpected result from Find", FloatToIntegerMap == Collection.Find<FIntegerAnimationAttribute>(FloatToIntegerKey));
			CHECK_MESSAGE("Unexpected result from Find", FloatToStringMap == Collection.Find<FStringAnimationAttribute>(FloatToStringKey));
			CHECK_MESSAGE("Unexpected result from Find", TransformToTransformMap == Collection.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey));
			CHECK_MESSAGE("Unexpected result from Find", TransformToFloatMap == Collection.Find(TransformToFloatKey));

			CHECK_MESSAGE("Failed to remove map", Collection.Remove(FloatToFloatMap));
			CHECK_MESSAGE("Failed to remove map", Collection.Remove(FloatToIntegerKey));
			CHECK_MESSAGE("Failed to remove map", Collection.Remove(FloatToStringMap));
			CHECK_MESSAGE("Failed to remove map", Collection.Remove(TransformToTransformKey));
			CHECK_MESSAGE("Failed to remove map", Collection.Remove(TransformToFloatKey));

			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find<FFloatAnimationAttribute>(FloatToFloatKey));
			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find<FIntegerAnimationAttribute>(FloatToIntegerKey));
			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find<FStringAnimationAttribute>(FloatToStringKey));
			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey));
			CHECK_MESSAGE("Unexpected result from Find", nullptr == Collection.Find(TransformToFloatKey));

			CHECK_MESSAGE("Collection should be empty", Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 0);

			FloatToFloatMap = Collection.FindOrAdd<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap != nullptr);

			FloatToIntegerMap = Collection.FindOrAdd<FIntegerAnimationAttribute>(FloatToIntegerKey);
			REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMap != nullptr);

			FloatToStringMap = Collection.FindOrAdd<FStringAnimationAttribute>(FloatToStringKey);
			REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMap != nullptr);

			TransformToTransformMap = Collection.FindOrAdd<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap != nullptr);

			TransformToFloatMap = Cast<FFloatAnimationAttribute>(Collection.FindOrAdd(TransformToFloatKey));
			REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMap != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 5);

			CHECK_MESSAGE("Unexpected result from FindOrAdd", FloatToFloatMap == Collection.FindOrAdd<FFloatAnimationAttribute>(FloatToFloatKey));
			CHECK_MESSAGE("Unexpected result from FindOrAdd", FloatToIntegerMap == Collection.FindOrAdd<FIntegerAnimationAttribute>(FloatToIntegerKey));
			CHECK_MESSAGE("Unexpected result from FindOrAdd", FloatToStringMap == Collection.FindOrAdd<FStringAnimationAttribute>(FloatToStringKey));
			CHECK_MESSAGE("Unexpected result from FindOrAdd", TransformToTransformMap == Collection.FindOrAdd<FBoneTransformAnimationAttribute>(TransformToTransformKey));
			CHECK_MESSAGE("Unexpected result from FindOrAdd", TransformToFloatMap == Collection.FindOrAdd(TransformToFloatKey));

			CHECK_MESSAGE("Collection should not be empty", !Collection.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection.Num() == 5);

			// Append
			{
				FBoundMapCollectionHeap CollectionCopy(*FullBodySet);

				for (auto It = Collection.CreateConstIterator(); It; ++It)
				{
					FBoundValueMap* SetMapCopy = It.GetMap()->Duplicate(CollectionCopy.GetAllocator());
					const bool bAppended = CollectionCopy.Append(SetMapCopy);
					CHECK_MESSAGE("Map should be appended", bAppended);
				}

				CHECK_MESSAGE("Collection should not be empty", CollectionCopy.IsEmpty() == Collection.IsEmpty());
				CHECK_MESSAGE("Unexpected map count", CollectionCopy.Num() == Collection.Num());

				TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMapCopy = CollectionCopy.Find<FFloatAnimationAttribute>(FloatToFloatKey);
				REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMapCopy != nullptr);

				TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMapCopy = CollectionCopy.Find<FIntegerAnimationAttribute>(FloatToIntegerKey);
				REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMapCopy != nullptr);

				TBoundValueMap<FStringAnimationAttribute>* FloatToStringMapCopy = CollectionCopy.Find<FStringAnimationAttribute>(FloatToStringKey);
				REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMapCopy != nullptr);

				TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMapCopy = CollectionCopy.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey);
				REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMapCopy != nullptr);

				TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMapCopy = Cast<FFloatAnimationAttribute>(CollectionCopy.Find(TransformToFloatKey));
				REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMapCopy != nullptr);

				CHECK_MESSAGE("Map instances should be duplicated", FloatToFloatMap != FloatToFloatMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", FloatToIntegerMap != FloatToIntegerMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", FloatToStringMap != FloatToStringMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", TransformToTransformMap != TransformToTransformMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", TransformToFloatMap != TransformToFloatMapCopy);

				CHECK_MESSAGE("Typed set mismatched", &FloatToFloatMap->GetTypedSet() == &FloatToFloatMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &FloatToIntegerMap->GetTypedSet() == &FloatToIntegerMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &FloatToStringMap->GetTypedSet() == &FloatToStringMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &TransformToTransformMap->GetTypedSet() == &TransformToTransformMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &TransformToFloatMap->GetTypedSet() == &TransformToFloatMapCopy->GetTypedSet());
			}

			// Copy constructor
			{
				FBoundMapCollectionHeap CollectionCopy(Collection);

				CHECK_MESSAGE("Collection should not be empty", CollectionCopy.IsEmpty() == Collection.IsEmpty());
				CHECK_MESSAGE("Unexpected map count", CollectionCopy.Num() == Collection.Num());

				TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMapCopy = CollectionCopy.Find<FFloatAnimationAttribute>(FloatToFloatKey);
				REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMapCopy != nullptr);

				TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMapCopy = CollectionCopy.Find<FIntegerAnimationAttribute>(FloatToIntegerKey);
				REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMapCopy != nullptr);

				TBoundValueMap<FStringAnimationAttribute>* FloatToStringMapCopy = CollectionCopy.Find<FStringAnimationAttribute>(FloatToStringKey);
				REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMapCopy != nullptr);

				TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMapCopy = CollectionCopy.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey);
				REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMapCopy != nullptr);

				TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMapCopy = Cast<FFloatAnimationAttribute>(CollectionCopy.Find(TransformToFloatKey));
				REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMapCopy != nullptr);

				CHECK_MESSAGE("Map instances should be duplicated", FloatToFloatMap != FloatToFloatMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", FloatToIntegerMap != FloatToIntegerMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", FloatToStringMap != FloatToStringMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", TransformToTransformMap != TransformToTransformMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", TransformToFloatMap != TransformToFloatMapCopy);

				CHECK_MESSAGE("Typed set mismatched", &FloatToFloatMap->GetTypedSet() == &FloatToFloatMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &FloatToIntegerMap->GetTypedSet() == &FloatToIntegerMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &FloatToStringMap->GetTypedSet() == &FloatToStringMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &TransformToTransformMap->GetTypedSet() == &TransformToTransformMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &TransformToFloatMap->GetTypedSet() == &TransformToFloatMapCopy->GetTypedSet());

				// Move constructor
				{
					FBoundMapCollectionHeap CollectionMoved(MoveTemp(CollectionCopy));

					CHECK_MESSAGE("Collection should be empty", CollectionCopy.IsEmpty());
					CHECK_MESSAGE("Collection should not be empty", !CollectionMoved.IsEmpty());
					CHECK_MESSAGE("Unexpected map count", CollectionMoved.Num() == Collection.Num());

					TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMapMoved = CollectionMoved.Find<FFloatAnimationAttribute>(FloatToFloatKey);
					REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMapMoved != nullptr);

					TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMapMoved = CollectionMoved.Find<FIntegerAnimationAttribute>(FloatToIntegerKey);
					REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMapMoved != nullptr);

					TBoundValueMap<FStringAnimationAttribute>* FloatToStringMapMoved = CollectionMoved.Find<FStringAnimationAttribute>(FloatToStringKey);
					REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMapMoved != nullptr);

					TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMapMoved = CollectionMoved.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey);
					REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMapMoved != nullptr);

					TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMapMoved = Cast<FFloatAnimationAttribute>(CollectionMoved.Find(TransformToFloatKey));
					REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMapMoved != nullptr);

					CHECK_MESSAGE("Map instances should be moved", FloatToFloatMapMoved == FloatToFloatMapCopy);
					CHECK_MESSAGE("Map instances should be moved", FloatToIntegerMapMoved == FloatToIntegerMapCopy);
					CHECK_MESSAGE("Map instances should be moved", FloatToStringMapMoved == FloatToStringMapCopy);
					CHECK_MESSAGE("Map instances should be moved", TransformToTransformMapMoved == TransformToTransformMapCopy);
					CHECK_MESSAGE("Map instances should be moved", TransformToFloatMapMoved == TransformToFloatMapCopy);
				}
			}

			// Copy assignment
			{
				FBoundMapCollectionHeap CollectionCopy(*FullBodySet);
				CollectionCopy = Collection;

				CHECK_MESSAGE("Collection should not be empty", CollectionCopy.IsEmpty() == Collection.IsEmpty());
				CHECK_MESSAGE("Unexpected map count", CollectionCopy.Num() == Collection.Num());

				TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMapCopy = CollectionCopy.Find<FFloatAnimationAttribute>(FloatToFloatKey);
				REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMapCopy != nullptr);

				TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMapCopy = CollectionCopy.Find<FIntegerAnimationAttribute>(FloatToIntegerKey);
				REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMapCopy != nullptr);

				TBoundValueMap<FStringAnimationAttribute>* FloatToStringMapCopy = CollectionCopy.Find<FStringAnimationAttribute>(FloatToStringKey);
				REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMapCopy != nullptr);

				TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMapCopy = CollectionCopy.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey);
				REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMapCopy != nullptr);

				TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMapCopy = Cast<FFloatAnimationAttribute>(CollectionCopy.Find(TransformToFloatKey));
				REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMapCopy != nullptr);

				CHECK_MESSAGE("Map instances should be duplicated", FloatToFloatMap != FloatToFloatMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", FloatToIntegerMap != FloatToIntegerMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", FloatToStringMap != FloatToStringMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", TransformToTransformMap != TransformToTransformMapCopy);
				CHECK_MESSAGE("Map instances should be duplicated", TransformToFloatMap != TransformToFloatMapCopy);

				CHECK_MESSAGE("Typed set mismatched", &FloatToFloatMap->GetTypedSet() == &FloatToFloatMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &FloatToIntegerMap->GetTypedSet() == &FloatToIntegerMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &FloatToStringMap->GetTypedSet() == &FloatToStringMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &TransformToTransformMap->GetTypedSet() == &TransformToTransformMapCopy->GetTypedSet());
				CHECK_MESSAGE("Typed set mismatched", &TransformToFloatMap->GetTypedSet() == &TransformToFloatMapCopy->GetTypedSet());

				// Move assignment
				{
					FBoundMapCollectionHeap CollectionMoved(*FullBodySet);
					CollectionMoved = MoveTemp(CollectionCopy);

					CHECK_MESSAGE("Collection should be empty", CollectionCopy.IsEmpty());
					CHECK_MESSAGE("Collection should not be empty", !CollectionMoved.IsEmpty());
					CHECK_MESSAGE("Unexpected map count", CollectionMoved.Num() == Collection.Num());

					TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMapMoved = CollectionMoved.Find<FFloatAnimationAttribute>(FloatToFloatKey);
					REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMapMoved != nullptr);

					TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMapMoved = CollectionMoved.Find<FIntegerAnimationAttribute>(FloatToIntegerKey);
					REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMapMoved != nullptr);

					TBoundValueMap<FStringAnimationAttribute>* FloatToStringMapMoved = CollectionMoved.Find<FStringAnimationAttribute>(FloatToStringKey);
					REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMapMoved != nullptr);

					TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMapMoved = CollectionMoved.Find<FBoneTransformAnimationAttribute>(TransformToTransformKey);
					REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMapMoved != nullptr);

					TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMapMoved = Cast<FFloatAnimationAttribute>(CollectionMoved.Find(TransformToFloatKey));
					REQUIRE_MESSAGE("Transform->Float map should be valid", TransformToFloatMapMoved != nullptr);

					CHECK_MESSAGE("Map instances should be moved", FloatToFloatMapMoved == FloatToFloatMapCopy);
					CHECK_MESSAGE("Map instances should be moved", FloatToIntegerMapMoved == FloatToIntegerMapCopy);
					CHECK_MESSAGE("Map instances should be moved", FloatToStringMapMoved == FloatToStringMapCopy);
					CHECK_MESSAGE("Map instances should be moved", TransformToTransformMapMoved == TransformToTransformMapCopy);
					CHECK_MESSAGE("Map instances should be moved", TransformToFloatMapMoved == TransformToFloatMapCopy);
				}
			}

			// Iterators
			{
				const auto GetSetMapKeyProjection = [](const typename FBoundMapCollection::FIterator& It) { return It.GetKey(); };
				const auto GetSetMapKeyProjectionConst = [](const typename FBoundMapCollection::FConstIterator& It) { return It.GetKey(); };
				const auto GetSetMapAttributeTypeProjection = [](const typename FBoundMapCollection::FIterator& It) { return It.GetAttributeType(); };
				const auto GetSetMapAttributeTypeProjectionConst = [](const typename FBoundMapCollection::FConstIterator& It) { return It.GetAttributeType(); };
				const auto GetSetMapProjection = [](const typename FBoundMapCollection::FIterator& It) { return It.GetMap(); };
				const auto GetSetMapProjectionConst = [](const typename FBoundMapCollection::FConstIterator& It) { return It.GetMap(); };

				CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(Collection.CreateIterator()) == 5);
				CHECK_MESSAGE("Iterator did not have expected size", IteratorSize(Collection.CreateConstIterator()) == 5);

				CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(Collection.CreateIterator(), GetSetMapKeyProjection, TLess<FAttributeMappingKey>()));
				CHECK_MESSAGE("Iterator should be sorted", IteratorSortedByPredicate(Collection.CreateConstIterator(), GetSetMapKeyProjectionConst, TLess<FAttributeMappingKey>()));

				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateIterator(), FloatToFloatMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjection));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateIterator(), FloatToIntegerMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjection));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateIterator(), FloatToStringMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjection));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateIterator(), TransformToTransformMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjection));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateIterator(), TransformToFloatMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjection));

				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateIterator(), FloatToFloatMap, GetSetMapProjection));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateIterator(), FloatToIntegerMap, GetSetMapProjection));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateIterator(), FloatToStringMap, GetSetMapProjection));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateIterator(), TransformToTransformMap, GetSetMapProjection));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateIterator(), TransformToFloatMap, GetSetMapProjection));

				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateConstIterator(), FloatToFloatMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateConstIterator(), FloatToIntegerMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateConstIterator(), FloatToStringMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateConstIterator(), TransformToTransformMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected attribute type", FindWithBy(Collection.CreateConstIterator(), TransformToFloatMap->GetTypedSet().GetType(), GetSetMapAttributeTypeProjectionConst));

				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateConstIterator(), FloatToFloatMap, GetSetMapProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateConstIterator(), FloatToIntegerMap, GetSetMapProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateConstIterator(), FloatToStringMap, GetSetMapProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateConstIterator(), TransformToTransformMap, GetSetMapProjectionConst));
				CHECK_MESSAGE("Iterator did not contain expected set map", FindWithBy(Collection.CreateConstIterator(), TransformToFloatMap, GetSetMapProjectionConst));
			}
		}
	}
}
