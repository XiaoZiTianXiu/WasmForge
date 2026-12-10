// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/BoundMapCollection.h"
#include "UAF/ValueRuntime/IteratorUtils.h"
#include "UAF/ValueRuntime/UnboundMapCollection.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAF/ValueRuntime/Transformers/Normalize.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	static bool CollectionContains(const FBoundMapCollection& Collection, const FBoundValueMap* Map)
	{
		if (Map == nullptr)
		{
			return false;
		}

		const FBoundValueMap* Other = Collection.Find(Map->GetMappingKey());
		return Map == Other;
	}

	static bool CollectionContains(const FUnboundMapCollection& Collection, const FUnboundValueMap* Map)
	{
		if (Map == nullptr)
		{
			return false;
		}

		const FUnboundValueMap* Other = Collection.Find(Map->GetValueType());
		return Map == Other;
	}

	TEST_CASE("UAF.ValueRuntime.IteratorUtils.InnerJoin", "[UAF][unit][MustPass]")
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

		// Bound value map collection
		{
			const FNamedSetSchema* FullBodySet = Schema->FindNamedSet(TEXT("FullBody"));
			REQUIRE_MESSAGE("FullBody named set should be valid", FullBodySet != nullptr);

			FBoundMapCollectionHeap Collection0(*FullBodySet);

			CHECK_MESSAGE("Collection should be empty", Collection0.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection0.GetNamedSet() == FullBodySet);

			FAttributeMappingKey FloatToFloatKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap0 = Collection0.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap0 != nullptr);

			FAttributeMappingKey FloatToIntegerKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FIntegerAnimationAttribute>();
			TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMap0 = Collection0.Add<FIntegerAnimationAttribute>(FloatToIntegerKey);
			REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMap0 != nullptr);

			FAttributeMappingKey FloatToStringKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FStringAnimationAttribute>();
			TBoundValueMap<FStringAnimationAttribute>* FloatToStringMap0 = Collection0.Add<FStringAnimationAttribute>(FloatToStringKey);
			REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMap0 != nullptr);

			FAttributeMappingKey TransformToTransformKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FBoneTransformAnimationAttribute>();
			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap0 = Collection0.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap0 != nullptr);

			FAttributeMappingKey TransformToFloatKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMap0 = Collection0.Add<FFloatAnimationAttribute>(TransformToFloatKey);
			REQUIRE_MESSAGE("Transform->Bone map should be valid", TransformToFloatMap0 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection0.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection0.Num() == 5);

			FBoundMapCollectionHeap Collection1(*FullBodySet);

			CHECK_MESSAGE("Collection should be empty", Collection1.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection1.GetNamedSet() == FullBodySet);

			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap1 = Collection1.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap1 != nullptr);

			TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMap1 = Collection1.Add<FIntegerAnimationAttribute>(FloatToIntegerKey);
			REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMap1 != nullptr);

			TBoundValueMap<FStringAnimationAttribute>* FloatToStringMap1 = Collection1.Add<FStringAnimationAttribute>(FloatToStringKey);
			REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMap1 != nullptr);

			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap1 = Collection1.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap1 != nullptr);

			TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMap1 = Collection1.Add<FFloatAnimationAttribute>(TransformToFloatKey);
			REQUIRE_MESSAGE("Transform->Bone map should be valid", TransformToFloatMap1 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection1.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection1.Num() == 5);

			// Both inputs perfectly match
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FBoundValueMap* Map0, FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 5);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FBoundValueMap* Map0, const FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 5);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FBoundValueMap* Map0, FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 5);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FBoundValueMap* Map0, const FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 5);
			}

			FBoundMapCollectionHeap Collection2(*FullBodySet);

			CHECK_MESSAGE("Collection should be empty", Collection2.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection2.GetNamedSet() == FullBodySet);

			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap2 = Collection2.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap2 != nullptr);

			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap2 = Collection2.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap2 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection2.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection2.Num() == 2);

			// First input is shorter and its entries are skipped when missing
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FBoundValueMap* Map2, FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FBoundValueMap* Map2, const FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FBoundValueMap* Map2, FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FBoundValueMap* Map2, const FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);
			}

			// Second input is shorter and its entries are skipped when missing
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FBoundValueMap* Map0, FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FBoundValueMap* Map0, const FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FBoundValueMap* Map0, FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FBoundValueMap* Map0, const FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);
			}

			// 3 input variant
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FBoundValueMap* Map0, FBoundValueMap* Map1, FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FBoundValueMap* Map0, FBoundValueMap* Map2, FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection2.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FBoundValueMap* Map1, FBoundValueMap* Map0, FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection1.CreateIterator(),
					Collection0.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FBoundValueMap* Map1, FBoundValueMap* Map2, FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection1.CreateIterator(),
					Collection2.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FBoundValueMap* Map2, FBoundValueMap* Map0, FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection0.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FBoundValueMap* Map2, FBoundValueMap* Map1, FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection1.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);
			}

			// Join with a transformer list
			{
				// Use a float transformer
				// We set up Collection0 such that it has two mappings with float values: Transform -> Float and Float -> Float
				// InnerJoin should execute the predicate twice, once for each value type that matches the transformer's value type

				// Dummy float normalize transformer
				struct FFloatAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FFloatAnimationAttribute;

					static void TransformBoundValueMap(FBoundValueMap* SetMap) {}	// No-op
				};

				// Dummy vector normalize transformer
				struct FVectorAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FVectorAnimationAttribute;

					static void TransformBoundValueMap(FBoundValueMap* SetMap) {}	// No-op
				};

PRAGMA_DISABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				FValueTransformerList TransformerList(Transformers::FNormalize::TransformerName);
				TransformerList.AddBoundValueMapTransformer(FFloatAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FFloatAttributeTransformer_NormalizeTest::TransformBoundValueMap));
				TransformerList.AddBoundValueMapTransformer(FVectorAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FVectorAttributeTransformer_NormalizeTest::TransformBoundValueMap));

PRAGMA_ENABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FValueTransformerListWithBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0](FRawTransformerFunc Transformer, FBoundValueMap* SetMap)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, SetMap));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", SetMap->GetValueType() == FFloatAnimationAttribute::StaticStruct());
					},
					TransformerList.CreateBoundValueMapTransformerIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);
			}
		}

		// Unbound value map collection
		{
			FUnboundMapCollectionHeap Collection0;

			CHECK_MESSAGE("Collection should be empty", Collection0.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap0 = Collection0.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap0 != nullptr);

			TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMap0 = Collection0.Add<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("Bone map should be valid", BoneMap0 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection0.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection0.Num() == 2);

			FUnboundMapCollectionHeap Collection1;

			CHECK_MESSAGE("Collection should be empty", Collection1.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap1 = Collection1.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap1 != nullptr);

			TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMap1 = Collection1.Add<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("Bone map should be valid", BoneMap1 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection1.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection1.Num() == 2);

			// Both inputs perfectly match
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FUnboundValueMap* Map0, FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FUnboundValueMap* Map0, const FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FUnboundValueMap* Map0, FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FUnboundValueMap* Map0, const FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 2);
			}

			FUnboundMapCollectionHeap Collection2;

			CHECK_MESSAGE("Collection should be empty", Collection2.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap2 = Collection2.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap2 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection2.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection2.Num() == 1);

			// First input is shorter and its entries are skipped when missing
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FUnboundValueMap* Map2, FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FUnboundValueMap* Map2, const FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FUnboundValueMap* Map2, FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FUnboundValueMap* Map2, const FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);
			}

			// Second input is shorter and its entries are skipped when missing
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FUnboundValueMap* Map0, FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FUnboundValueMap* Map0, const FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](const FUnboundValueMap* Map0, FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection2](FUnboundValueMap* Map0, const FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);
			}

			// 3 input variant
			{
				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FUnboundValueMap* Map0, FUnboundValueMap* Map1, FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FUnboundValueMap* Map0, FUnboundValueMap* Map2, FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection2.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FUnboundValueMap* Map1, FUnboundValueMap* Map0, FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection1.CreateIterator(),
					Collection0.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FUnboundValueMap* Map1, FUnboundValueMap* Map2, FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection1.CreateIterator(),
					Collection2.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FUnboundValueMap* Map2, FUnboundValueMap* Map0, FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection0.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);

				NumPredicateCalls = 0;
				InnerJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1, &Collection2](FUnboundValueMap* Map2, FUnboundValueMap* Map1, FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection2, Map2));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map0 != nullptr && Map2 != nullptr && Map0->GetValueType() == Map2->GetValueType());
					},
					Collection2.CreateIterator(),
					Collection1.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);
			}

			// Join with a transformer list
			{
				// Use a float transformer
				// We set up Collection0 such that it has two mappings with these value types: Float and Bone Transform
				// InnerJoin should execute the predicate twice, once for each value type that matches the transformer's value type

				// Dummy float normalize transformer
				struct FFloatAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FFloatAnimationAttribute;

					static void TransformMap(FUnboundValueMap* Map) {}	// No-op
				};

				// Dummy vector normalize transformer
				struct FVectorAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FVectorAnimationAttribute;

					static void TransformMap(FUnboundValueMap* Map) {}	// No-op
				};

PRAGMA_DISABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				FValueTransformerList TransformerList(Transformers::FNormalize::TransformerName);
				TransformerList.AddUnboundValueMapTransformer(FFloatAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FFloatAttributeTransformer_NormalizeTest::TransformMap));
				TransformerList.AddUnboundValueMapTransformer(FVectorAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FVectorAttributeTransformer_NormalizeTest::TransformMap));

PRAGMA_ENABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				int32 NumPredicateCalls = 0;
				InnerJoinBy(
					FValueTransformerListWithUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0](FRawTransformerFunc Transformer, FUnboundValueMap* Map)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", CollectionContains(Collection0, Map));
						CHECK_MESSAGE("Unexpected InnerJoin iteration result", Map->GetValueType() == FFloatAnimationAttribute::StaticStruct());
					},
					TransformerList.CreateUnboundValueMapTransformerIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected InnerJoin iteration result", NumPredicateCalls == 1);
			}
		}
	}

	TEST_CASE("UAF.ValueRuntime.IteratorUtils.OuterJoin", "[UAF][unit][MustPass]")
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

		// Bound value map collection
		{
			const FNamedSetSchema* FullBodySet = Schema->FindNamedSet(TEXT("FullBody"));
			REQUIRE_MESSAGE("FullBody named set should be valid", FullBodySet != nullptr);

			FBoundMapCollectionHeap Collection0(*FullBodySet);

			CHECK_MESSAGE("Collection should be empty", Collection0.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection0.GetNamedSet() == FullBodySet);

			FAttributeMappingKey FloatToFloatKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap0 = Collection0.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap0 != nullptr);

			FAttributeMappingKey FloatToIntegerKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FIntegerAnimationAttribute>();
			TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMap0 = Collection0.Add<FIntegerAnimationAttribute>(FloatToIntegerKey);
			REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMap0 != nullptr);

			FAttributeMappingKey FloatToStringKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute, FStringAnimationAttribute>();
			TBoundValueMap<FStringAnimationAttribute>* FloatToStringMap0 = Collection0.Add<FStringAnimationAttribute>(FloatToStringKey);
			REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMap0 != nullptr);

			FAttributeMappingKey TransformToTransformKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FBoneTransformAnimationAttribute>();
			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap0 = Collection0.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap0 != nullptr);

			FAttributeMappingKey TransformToFloatKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMap0 = Collection0.Add<FFloatAnimationAttribute>(TransformToFloatKey);
			REQUIRE_MESSAGE("Transform->Bone map should be valid", TransformToFloatMap0 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection0.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection0.Num() == 5);

			FBoundMapCollectionHeap Collection1(*FullBodySet);

			CHECK_MESSAGE("Collection should be empty", Collection1.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection1.GetNamedSet() == FullBodySet);

			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap1 = Collection1.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap1 != nullptr);

			TBoundValueMap<FIntegerAnimationAttribute>* FloatToIntegerMap1 = Collection1.Add<FIntegerAnimationAttribute>(FloatToIntegerKey);
			REQUIRE_MESSAGE("Float->Integer map should be valid", FloatToIntegerMap1 != nullptr);

			TBoundValueMap<FStringAnimationAttribute>* FloatToStringMap1 = Collection1.Add<FStringAnimationAttribute>(FloatToStringKey);
			REQUIRE_MESSAGE("Float->String map should be valid", FloatToStringMap1 != nullptr);

			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap1 = Collection1.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap1 != nullptr);

			TBoundValueMap<FFloatAnimationAttribute>* TransformToFloatMap1 = Collection1.Add<FFloatAnimationAttribute>(TransformToFloatKey);
			REQUIRE_MESSAGE("Transform->Bone map should be valid", TransformToFloatMap1 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection1.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection1.Num() == 5);

			// Both inputs perfectly match
			{
				int32 NumPredicateCalls = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FBoundValueMap* Map0, FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);

				NumPredicateCalls = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FBoundValueMap* Map0, const FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);

				NumPredicateCalls = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FBoundValueMap* Map0, FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);

				NumPredicateCalls = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FBoundValueMap* Map0, const FBoundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetAttributeType() == Map1->GetAttributeType());
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
			}

			FBoundMapCollectionHeap Collection2(*FullBodySet);

			CHECK_MESSAGE("Collection should be empty", Collection2.IsEmpty());
			CHECK_MESSAGE("Unexpected named set", &Collection2.GetNamedSet() == FullBodySet);

			TBoundValueMap<FFloatAnimationAttribute>* FloatToFloatMap2 = Collection2.Add<FFloatAnimationAttribute>(FloatToFloatKey);
			REQUIRE_MESSAGE("Float->Float map should be valid", FloatToFloatMap2 != nullptr);

			TBoundValueMap<FBoneTransformAnimationAttribute>* TransformToTransformMap2 = Collection2.Add<FBoneTransformAnimationAttribute>(TransformToTransformKey);
			REQUIRE_MESSAGE("Transform->Transform map should be valid", TransformToTransformMap2 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection2.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection2.Num() == 2);

			// First input is shorter and will be padded with null entries
			{
				int32 NumPredicateCalls = 0;
				int32 NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FBoundValueMap* Map2, FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FBoundValueMap* Map2, const FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FBoundValueMap* Map2, FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FBoundValueMap* Map2, const FBoundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);
			}

			// Second input is shorter and will be padded with null entries
			{
				int32 NumPredicateCalls = 0;
				int32 NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FBoundValueMap* Map0, FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FBoundValueMap* Map0, const FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FBoundValueMap* Map0, FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FBoundValueMap* Map0, const FBoundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetAttributeType() == Map2->GetAttributeType());
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 5);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 3);
			}

			// Join with a transformer list
			{
				// Use a float transformer
				// We set up Collection0 such that it has two mappings with float values: Transform -> Float and Float -> Float
				// InnerJoin should execute the predicate twice, once for each value type that matches the transformer's value type

				// Dummy float normalize transformer
				struct FFloatAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FFloatAnimationAttribute;

					static void TransformBoundValueMap(FBoundValueMap* SetMap) {}	// No-op
				};

				// Dummy vector normalize transformer
				struct FVectorAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FVectorAnimationAttribute;

					static void TransformBoundValueMap(FBoundValueMap* SetMap) {}	// No-op
				};

PRAGMA_DISABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				FValueTransformerList TransformerList(Transformers::FNormalize::TransformerName);
				TransformerList.AddBoundValueMapTransformer(FFloatAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FFloatAttributeTransformer_NormalizeTest::TransformBoundValueMap));
				TransformerList.AddBoundValueMapTransformer(FVectorAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FVectorAttributeTransformer_NormalizeTest::TransformBoundValueMap));

PRAGMA_ENABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				int32 NumPredicateCalls = 0;
				int32 NumNullCollectionEntries = 0;
				int32 NumNullTransformEntries = 0;
				OuterJoinBy(
					FValueTransformerListWithBoundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullCollectionEntries, &NumNullTransformEntries, &Collection0](FRawTransformerFunc Transformer, FBoundValueMap* SetMap)
					{
						NumPredicateCalls++;

						if (SetMap != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, SetMap));

							if (Transformer != nullptr)
							{
								CHECK_MESSAGE("Unexpected OuterJoin iteration result", SetMap->GetValueType() == FFloatAnimationAttribute::StaticStruct());
							}
						}
						else
						{
							NumNullCollectionEntries++;
						}

						if (Transformer == nullptr)
						{
							NumNullTransformEntries++;
						}
					},
					TransformerList.CreateBoundValueMapTransformerIterator(),
					Collection0.CreateIterator());

				// [Transformer Value Type, Collection Set Map Value Type]
				// ---
				// [Float, Float->Float]
				// [Float, Bone->Float]
				// [Float, nullptr]
				// [nullptr, Float->Int]
				// [nullptr, Float->String]
				// [nullptr, Bone->Bone]
				// [Vector, nullptr]

				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 7);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullCollectionEntries == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullTransformEntries == 3);
			}
		}

		// Unbound value map collection
		{
			FUnboundMapCollectionHeap Collection0;

			CHECK_MESSAGE("Collection should be empty", Collection0.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap0 = Collection0.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap0 != nullptr);

			TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMap0 = Collection0.Add<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("Bone map should be valid", BoneMap0 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection0.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection0.Num() == 2);

			FUnboundMapCollectionHeap Collection1;

			CHECK_MESSAGE("Collection should be empty", Collection1.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap1 = Collection1.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap1 != nullptr);

			TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneMap1 = Collection1.Add<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("Bone map should be valid", BoneMap1 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection1.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection1.Num() == 2);

			// Both inputs perfectly match
			{
				int32 NumPredicateCalls = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FUnboundValueMap* Map0, FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FUnboundValueMap* Map0, const FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](const FUnboundValueMap* Map0, FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateConstIterator(),
					Collection1.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);

				NumPredicateCalls = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &Collection0, &Collection1](FUnboundValueMap* Map0, const FUnboundValueMap* Map1)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection1, Map1));
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map1 != nullptr && Map0->GetValueType() == Map1->GetValueType());
					},
					Collection0.CreateIterator(),
					Collection1.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
			}

			FUnboundMapCollectionHeap Collection2;

			CHECK_MESSAGE("Collection should be empty", Collection2.IsEmpty());

			TUnboundValueMap<FFloatAnimationAttribute>* FloatMap2 = Collection2.Add<FFloatAnimationAttribute>();
			REQUIRE_MESSAGE("Float map should be valid", FloatMap2 != nullptr);

			CHECK_MESSAGE("Collection should not be empty", !Collection2.IsEmpty());
			CHECK_MESSAGE("Unexpected map count", Collection2.Num() == 1);

			// First input is shorter and will be padded with null entries
			{
				int32 NumPredicateCalls = 0;
				int32 NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FUnboundValueMap* Map2, FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FUnboundValueMap* Map2, const FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FUnboundValueMap* Map2, FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateConstIterator(),
					Collection0.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FUnboundValueMap* Map2, const FUnboundValueMap* Map0)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection2.CreateIterator(),
					Collection0.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);
			}

			// Second input is shorter and will be padded with null entries
			{
				int32 NumPredicateCalls = 0;
				int32 NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FUnboundValueMap* Map0, FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FUnboundValueMap* Map0, const FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](const FUnboundValueMap* Map0, FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateConstIterator(),
					Collection2.CreateIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);

				NumPredicateCalls = 0;
				NumNullEntries = 0;
				OuterJoinBy(
					FUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullEntries, &Collection0, &Collection2](FUnboundValueMap* Map0, const FUnboundValueMap* Map2)
					{
						NumPredicateCalls++;
						CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map0));

						if (Map2 != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection2, Map2));
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr && Map0->GetValueType() == Map2->GetValueType());
						}
						else
						{
							NumNullEntries++;
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map0 != nullptr);
						}
					},
					Collection0.CreateIterator(),
					Collection2.CreateConstIterator());
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 2);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullEntries == 1);
			}

			// Join with a transformer list
			{
				// Use a float transformer
				// We set up Collection0 such that it has two mappings with these value types: Float and Bone Transform
				// InnerJoin should execute the predicate twice, once for each value type that matches the transformer's value type

				// Dummy float normalize transformer
				struct FFloatAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FFloatAnimationAttribute;

					static void TransformMap(FUnboundValueMap* Map) {}	// No-op
				};

				// Dummy vector normalize transformer
				struct FVectorAttributeTransformer_NormalizeTest
				{
					using TransformerType = Transformers::FNormalize;
					using ValueType = FVectorAnimationAttribute;

					static void TransformMap(FUnboundValueMap* Map) {}	// No-op
				};

PRAGMA_DISABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				FValueTransformerList TransformerList(Transformers::FNormalize::TransformerName);
				TransformerList.AddUnboundValueMapTransformer(FFloatAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FFloatAttributeTransformer_NormalizeTest::TransformMap));
				TransformerList.AddUnboundValueMapTransformer(FVectorAnimationAttribute::StaticStruct(), reinterpret_cast<FRawTransformerFunc>(&FVectorAttributeTransformer_NormalizeTest::TransformMap));

PRAGMA_ENABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

				int32 NumPredicateCalls = 0;
				int32 NumNullCollectionEntries = 0;
				int32 NumNullTransformEntries = 0;
				OuterJoinBy(
					FValueTransformerListWithUnboundMapCollectionJoinOp(),
					[&NumPredicateCalls, &NumNullCollectionEntries, &NumNullTransformEntries, &Collection0](FRawTransformerFunc Transformer, FUnboundValueMap* Map)
					{
						NumPredicateCalls++;

						if (Map != nullptr)
						{
							CHECK_MESSAGE("Unexpected OuterJoin iteration result", CollectionContains(Collection0, Map));

							if (Transformer != nullptr)
							{
								CHECK_MESSAGE("Unexpected OuterJoin iteration result", Map->GetValueType() == FFloatAnimationAttribute::StaticStruct());
							}
						}
						else
						{
							NumNullCollectionEntries++;
						}

						if (Transformer == nullptr)
						{
							NumNullTransformEntries++;
						}
					},
					TransformerList.CreateUnboundValueMapTransformerIterator(),
					Collection0.CreateIterator());

				// [Transformer Value Type, Collection Map Value Type]
				// ---
				// [Float, Float]
				// [nullptr, Bone]
				// [Vector, nullptr]

				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumPredicateCalls == 3);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullCollectionEntries == 1);
				CHECK_MESSAGE("Unexpected OuterJoin iteration result", NumNullTransformEntries == 1);
			}
		}
	}
}
