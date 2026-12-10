// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "TestStructs.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/BoundValueMap.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	TEST_CASE("UAF.ValueRuntime.DynamicBoundValueMap", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		// FUAFTestAttribute is intentionally not registered with the runtime registry, which forces
		// ConstructBoundValueMap to fall back to the dynamic value map path.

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
			Binding->AddAttributeToSet(TEXT("Attr0"), FUAFTestAttribute::StaticStruct(), FullBodySetGuid);

			Binding->AddBoneToSet(TEXT("Head"), UpperBodySetGuid);
			Binding->AddBoneToSet(TEXT("LeftArm"), UpperBodySetGuid);
			Binding->AddBoneToSet(TEXT("RightArm"), UpperBodySetGuid);
			Binding->AddAttributeToSet(TEXT("Attr1"), FUAFTestAttribute::StaticStruct(), UpperBodySetGuid);

			Schema = TStrongObjectPtr<UUAFAttributeSchema>(MakeAttributeSchema(Binding, nullptr));
			REQUIRE_MESSAGE("Attribute schema should be valid", Schema.IsValid());
		}

		{
			FReallocFun Allocator = &FAllocatorTypeTrait<FDefaultAllocator>::Realloc;

			const FNamedSetSchema* FullBodySet = Schema->FindNamedSet(TEXT("FullBody"));
			REQUIRE_MESSAGE("FullBody named set should be valid", FullBodySet != nullptr);

			const FTypedSetSchema* FullBodyBoneSet = FullBodySet->FindTypedSet<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("FullBody bone typed set should be valid", FullBodyBoneSet != nullptr);

			// Bone transform -> Attr value
			{
				FBoundValueMap* BoneToAttrMap = FValueRuntimeRegistry::Get().ConstructBoundValueMap(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FUAFTestAttribute::StaticStruct(), Allocator));

				CHECK_MESSAGE("Attribute set map should not be empty", !BoneToAttrMap->IsEmpty());
				CHECK_MESSAGE("Unexpected set map size", BoneToAttrMap->Num() == FullBodyBoneSet->Num());
				CHECK_MESSAGE("Unexpected set map value type", BoneToAttrMap->GetValueType() == FUAFTestAttribute::StaticStruct());

				FUAFTestAttribute Value0{ 10 };
				FUAFTestAttribute Value1{ 20 };
				BoneToAttrMap->SetValue(FAttributeSetIndex(0), Value0);
				BoneToAttrMap->SetValue(FAttributeSetIndex(1), Value1);

				CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMap->GetValue<FUAFTestAttribute>(FAttributeSetIndex(0)).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMap->GetValue<FUAFTestAttribute>(FAttributeSetIndex(1)).Value == Value1.Value);

				FUAFTestAttribute Value2{ true };
				BoneToAttrMap->SetValue(FAttributeSetIndex(2), Value2);

				CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMap->GetValue<FUAFTestAttribute>(FAttributeSetIndex(2)).Value == Value2.Value);

				// Copy
				{
					FBoundValueMap* BoneToAttrMapCopy = FValueRuntimeRegistry::Get().ConstructBoundValueMap(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FUAFTestAttribute::StaticStruct(), Allocator));
					BoneToAttrMap->CopyTo(*BoneToAttrMapCopy);

					CHECK_MESSAGE("Attribute set map should not be empty", !BoneToAttrMapCopy->IsEmpty());
					CHECK_MESSAGE("Unexpected set map size", BoneToAttrMapCopy->Num() == BoneToAttrMap->Num());
					CHECK_MESSAGE("Unexpected set map value type", BoneToAttrMapCopy->GetValueType() == BoneToAttrMap->GetValueType());

					CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMapCopy->GetValue<FUAFTestAttribute>(FAttributeSetIndex(0)).Value == Value0.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMapCopy->GetValue<FUAFTestAttribute>(FAttributeSetIndex(1)).Value == Value1.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMapCopy->GetValue<FUAFTestAttribute>(FAttributeSetIndex(2)).Value == Value2.Value);

					ReleaseBoundValueMap(BoneToAttrMapCopy);
				}

				// Duplicate
				{
					FBoundValueMap* BoneToAttrMapCopy = BoneToAttrMap->Duplicate(Allocator);

					CHECK_MESSAGE("Attribute set map should not be empty", !BoneToAttrMapCopy->IsEmpty());
					CHECK_MESSAGE("Unexpected set map size", BoneToAttrMapCopy->Num() == BoneToAttrMap->Num());
					CHECK_MESSAGE("Unexpected set map value type", BoneToAttrMapCopy->GetValueType() == BoneToAttrMap->GetValueType());

					CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMapCopy->GetValue<FUAFTestAttribute>(FAttributeSetIndex(0)).Value == Value0.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMapCopy->GetValue<FUAFTestAttribute>(FAttributeSetIndex(1)).Value == Value1.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToAttrMapCopy->GetValue<FUAFTestAttribute>(FAttributeSetIndex(2)).Value == Value2.Value);

					ReleaseBoundValueMap(BoneToAttrMapCopy);
				}

				// FillWithIdentity re-initializes every value to its struct default; the additive flag has no effect
				{
					FBoundValueMap* BoneToAttrMapIdentity = FValueRuntimeRegistry::Get().ConstructBoundValueMap(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FUAFTestAttribute::StaticStruct(), Allocator));

					// Seed with non-default values so we can prove the fill overwrites them
					for (int32 Index = 0; Index < BoneToAttrMapIdentity->Num(); ++Index)
					{
						BoneToAttrMapIdentity->SetValue(FAttributeSetIndex(Index), FUAFTestAttribute{ 100 + Index });
					}

					// The default-constructed FUAFTestAttribute::Value is 42
					const FUAFTestAttribute DefaultAttribute;

					BoneToAttrMapIdentity->FillWithIdentity(false);
					for (int32 Index = 0; Index < BoneToAttrMapIdentity->Num(); ++Index)
					{
						CHECK_MESSAGE("Identity should match struct default", BoneToAttrMapIdentity->GetValue<FUAFTestAttribute>(FAttributeSetIndex(Index)).Value == DefaultAttribute.Value);
					}

					// Re-seed and verify the additive flag has no effect
					for (int32 Index = 0; Index < BoneToAttrMapIdentity->Num(); ++Index)
					{
						BoneToAttrMapIdentity->SetValue(FAttributeSetIndex(Index), FUAFTestAttribute{ 200 + Index });
					}

					BoneToAttrMapIdentity->FillWithIdentity(true);
					for (int32 Index = 0; Index < BoneToAttrMapIdentity->Num(); ++Index)
					{
						CHECK_MESSAGE("Additive identity should match struct default", BoneToAttrMapIdentity->GetValue<FUAFTestAttribute>(FAttributeSetIndex(Index)).Value == DefaultAttribute.Value);
					}

					ReleaseBoundValueMap(BoneToAttrMapIdentity);
				}

				// SetValueWithSetter / GetValueWithGetter move values through a type-erased callback
				// that also receives the map's value type
				{
					FBoundValueMap* BoneToAttrMapFunctor = FValueRuntimeRegistry::Get().ConstructBoundValueMap(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FUAFTestAttribute::StaticStruct(), Allocator));

					const int32 ExpectedValue = 777;

					bool bSetterValueTypeMatches = false;
					BoneToAttrMapFunctor->SetValueWithSetter(FAttributeSetIndex(1),
						[ExpectedValue, &bSetterValueTypeMatches](const UScriptStruct* ValueType, uint8* OutValuePtr)
						{
							bSetterValueTypeMatches = ValueType == FUAFTestAttribute::StaticStruct();
							reinterpret_cast<FUAFTestAttribute*>(OutValuePtr)->Value = ExpectedValue;
						});

					CHECK_MESSAGE("Setter should receive the map's value type", bSetterValueTypeMatches);
					CHECK_MESSAGE("Setter should write through to the map", BoneToAttrMapFunctor->GetValue<FUAFTestAttribute>(FAttributeSetIndex(1)).Value == ExpectedValue);

					bool bGetterValueTypeMatches = false;
					int32 ReadBackValue = 0;
					BoneToAttrMapFunctor->GetValueWithGetter(FAttributeSetIndex(1),
						[&bGetterValueTypeMatches, &ReadBackValue](const UScriptStruct* ValueType, const uint8* ValuePtr)
						{
							bGetterValueTypeMatches = ValueType == FUAFTestAttribute::StaticStruct();
							ReadBackValue = reinterpret_cast<const FUAFTestAttribute*>(ValuePtr)->Value;
						});

					CHECK_MESSAGE("Getter should receive the map's value type", bGetterValueTypeMatches);
					CHECK_MESSAGE("Getter should read the value set previously", ReadBackValue == ExpectedValue);

					ReleaseBoundValueMap(BoneToAttrMapFunctor);
				}

				ReleaseBoundValueMap(BoneToAttrMap);
			}
		}
	}
}
