// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/BoundValueMap.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	static void TestBoneTransformAttributeBoundMapConversion(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneToTransformMap, FReallocFun Allocator, EBoneTransformType DstTransformType)
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* BoneToTransformMapCopy = BoneToTransformMap.ConvertTo(DstTransformType, Allocator);

		for (FAttributeSetIndex Index(0); Index < BoneToTransformMap.Num(); ++Index)
		{
			const FBoneTransformAnimationAttribute SrcTransform = BoneToTransformMap.GetValue(Index);
			const FBoneTransformAnimationAttribute DstTransform = BoneToTransformMapCopy->GetValue(Index);

			CHECK_MESSAGE("Values should be identical", DstTransform.Value.GetRotation().Equals(SrcTransform.Value.GetRotation()));
			CHECK_MESSAGE("Values should be identical", DstTransform.Value.GetTranslation().Equals(SrcTransform.Value.GetTranslation()));

			// Source and target format had some scale
			if (DstTransformType == EBoneTransformType::VQSf || DstTransformType == EBoneTransformType::VQSd)
			{
				CHECK_MESSAGE("Values should be identical", DstTransform.Value.GetScale3D().Equals(FVector(SrcTransform.Value.GetScale3D().X)));
			}
			else
			{
				CHECK_MESSAGE("Values should be identical", DstTransform.Value.GetScale3D().Equals(SrcTransform.Value.GetScale3D()));
			}
		}

		ReleaseBoundValueMap(BoneToTransformMapCopy);
	}

	static void TestBoneTransformAttributeBoundMap(const FTypedSetSchema& FullBodyBoneSet, FReallocFun Allocator, EBoneTransformType TransformType)
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>& BoneToTransformMap = *MakeBoundValueMap<FBoneTransformAnimationAttribute>(TBoundValueMap<FBoneTransformAnimationAttribute>::FConstructArgs(FullBodyBoneSet, FBoneTransformAnimationAttribute::StaticStruct(), Allocator, TransformType));

		CHECK_MESSAGE("Attribute set map should not be empty", !BoneToTransformMap.IsEmpty());
		CHECK_MESSAGE("Unexpected set map size", BoneToTransformMap.Num() == FullBodyBoneSet.Num());
		CHECK_MESSAGE("Unexpected set map value type", BoneToTransformMap.GetValueType() == FBoneTransformAnimationAttribute::StaticStruct());

		const FTransform Identity = FTransform::Identity;

		FBoneTransformAnimationAttribute Value0{ Identity };
		FBoneTransformAnimationAttribute Value1{ Identity };
		Value1.Value.SetRotation(FQuat::MakeFromEuler(FVector(10.2, 0.13, 455.1)));
		Value1.Value.SetTranslation(FVector(1.2, 3.4, 5.6));
		if (TransformType == EBoneTransformType::VQSf || TransformType == EBoneTransformType::VQSd)
		{
			Value1.Value.SetScale3D(FVector(4.13));
		}
		else
		{
			Value1.Value.SetScale3D(FVector(4.13, 13.5, 0.13));
		}

		BoneToTransformMap.SetValue(FAttributeSetIndex(0), Value0);
		BoneToTransformMap.SetValue(FAttributeSetIndex(1), Value1);

		CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMap.GetValue(FAttributeSetIndex(0)).Value.Equals(Value0.Value));
		CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMap.GetValue(FAttributeSetIndex(1)).Value.Equals(Value1.Value));

		FBoneTransformAnimationAttribute Value2{ Identity };
		Value2.Value.SetRotation(FQuat::MakeFromEuler(FVector(-10.2, 130.13, 45.1)));
		Value2.Value.SetTranslation(FVector(0.233, 331.54, 571.146));
		if (TransformType == EBoneTransformType::VQSf || TransformType == EBoneTransformType::VQSd)
		{
			Value2.Value.SetScale3D(FVector(4.13));
		}
		else
		{
			Value2.Value.SetScale3D(FVector(4.13, 13.5, 0.13));
		}

		BoneToTransformMap.SetValue(FAttributeSetIndex(2), Value2);

		FBoneTransformAnimationAttribute Value3{ Identity };
		BoneToTransformMap.SetValue(FAttributeSetIndex(3), Value3);

		CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMap.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

		// Copy
		{
			TBoundValueMap<FBoneTransformAnimationAttribute>& BoneToTransformMapCopy = *MakeBoundValueMap<FBoneTransformAnimationAttribute>(TBoundValueMap<FBoneTransformAnimationAttribute>::FConstructArgs(FullBodyBoneSet, FBoneTransformAnimationAttribute::StaticStruct(), Allocator, TransformType));
			BoneToTransformMap.CopyTo(BoneToTransformMapCopy);

			CHECK_MESSAGE("Attribute set map should not be empty", !BoneToTransformMapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected set map size", BoneToTransformMapCopy.Num() == BoneToTransformMap.Num());
			CHECK_MESSAGE("Unexpected set map value type", BoneToTransformMapCopy.GetValueType() == BoneToTransformMap.GetValueType());

			CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMapCopy.GetValue(FAttributeSetIndex(0)).Value.Equals(Value0.Value));
			CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMapCopy.GetValue(FAttributeSetIndex(1)).Value.Equals(Value1.Value));
			CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMapCopy.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

			ReleaseBoundValueMap(&BoneToTransformMapCopy);
		}

		// Duplicate
		{
			TBoundValueMap<FBoneTransformAnimationAttribute>& BoneToTransformMapCopy = *reinterpret_cast<TBoundValueMap<FBoneTransformAnimationAttribute>*>(BoneToTransformMap.Duplicate(Allocator));

			CHECK_MESSAGE("Attribute set map should not be empty", !BoneToTransformMapCopy.IsEmpty());
			CHECK_MESSAGE("Unexpected set map size", BoneToTransformMapCopy.Num() == BoneToTransformMap.Num());
			CHECK_MESSAGE("Unexpected set map value type", BoneToTransformMapCopy.GetValueType() == BoneToTransformMap.GetValueType());

			CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMapCopy.GetValue(FAttributeSetIndex(0)).Value.Equals(Value0.Value));
			CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMapCopy.GetValue(FAttributeSetIndex(1)).Value.Equals(Value1.Value));
			CHECK_MESSAGE("Unexpected mapped value", BoneToTransformMapCopy.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

			ReleaseBoundValueMap(&BoneToTransformMapCopy);
		}

		// FillWithIdentity non-additive
		{
			// Seed with non-identity transforms so we can prove the fill overwrites them
			for (int32 Index = 0; Index < BoneToTransformMap.Num(); ++Index)
			{
				BoneToTransformMap.SetValue(FAttributeSetIndex(Index), Value1);
			}

			BoneToTransformMap.FillWithIdentity(false);

			for (int32 Index = 0; Index < BoneToTransformMap.Num(); ++Index)
			{
				CHECK_MESSAGE("Bone transform identity should match identity", BoneToTransformMap.GetValue(FAttributeSetIndex(Index)).Value.Equals(Identity));
			}
		}

		// FillWithIdentity additive
		{
			// Seed with non-identity transforms so we can prove the fill overwrites them
			for (int32 Index = 0; Index < BoneToTransformMap.Num(); ++Index)
			{
				BoneToTransformMap.SetValue(FAttributeSetIndex(Index), Value1);
			}

			BoneToTransformMap.FillWithIdentity(true);

			const FTransform AdditiveIdentity = FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
			for (int32 Index = 0; Index < BoneToTransformMap.Num(); ++Index)
			{
				CHECK_MESSAGE("Bone transform identity should match identity", BoneToTransformMap.GetValue(FAttributeSetIndex(Index)).Value.Equals(AdditiveIdentity));
			}
		}

		// SetValueWithSetter / GetValueWithGetter
		// The setter builds a temporary attribute that is then coerced into the internal format
		{
			bool bSetterValueTypeMatches = false;
			BoneToTransformMap.SetValueWithSetter(FAttributeSetIndex(2),
				[&Value2, &bSetterValueTypeMatches](const UScriptStruct* ValueType, uint8* OutValuePtr)
				{
					bSetterValueTypeMatches = ValueType == FBoneTransformAnimationAttribute::StaticStruct();
					*reinterpret_cast<FBoneTransformAnimationAttribute*>(OutValuePtr) = Value2;
				});

			CHECK_MESSAGE("Setter should receive the map's value type", bSetterValueTypeMatches);
			CHECK_MESSAGE("Setter should write through to the map", BoneToTransformMap.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

			bool bGetterValueTypeMatches = false;
			FBoneTransformAnimationAttribute ReadBackTransform;
			BoneToTransformMap.GetValueWithGetter(FAttributeSetIndex(2),
				[&bGetterValueTypeMatches, &ReadBackTransform](const UScriptStruct* ValueType, const uint8* ValuePtr)
				{
					bGetterValueTypeMatches = ValueType == FBoneTransformAnimationAttribute::StaticStruct();
					ReadBackTransform = *reinterpret_cast<const FBoneTransformAnimationAttribute*>(ValuePtr);
				});

			CHECK_MESSAGE("Getter should receive the map's value type", bGetterValueTypeMatches);
			CHECK_MESSAGE("Getter should read the value set previously", ReadBackTransform.Value.Equals(Value2.Value));
		}

		// ConvertTo other formats
		{
			BoneToTransformMap.SetValue(FAttributeSetIndex(0), Value0);
			BoneToTransformMap.SetValue(FAttributeSetIndex(1), Value1);
			BoneToTransformMap.SetValue(FAttributeSetIndex(2), Value2);

			TestBoneTransformAttributeBoundMapConversion(BoneToTransformMap, Allocator, EBoneTransformType::VQSf);
			TestBoneTransformAttributeBoundMapConversion(BoneToTransformMap, Allocator, EBoneTransformType::VQSd);

			TestBoneTransformAttributeBoundMapConversion(BoneToTransformMap, Allocator, EBoneTransformType::VQVf);
			TestBoneTransformAttributeBoundMapConversion(BoneToTransformMap, Allocator, EBoneTransformType::VQVd);
		}

		ReleaseBoundValueMap(&BoneToTransformMap);
	}

	TEST_CASE("UAF.ValueRuntime.BoundValueMap", "[UAF][unit][MustPass]")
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
			FReallocFun Allocator = &FAllocatorTypeTrait<FDefaultAllocator>::Realloc;

			const FNamedSetSchema* FullBodySet = Schema->FindNamedSet(TEXT("FullBody"));
			REQUIRE_MESSAGE("FullBody named set should be valid", FullBodySet != nullptr);

			const FTypedSetSchema* FullBodyBoneSet = FullBodySet->FindTypedSet<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("FullBody bone typed set should be valid", FullBodyBoneSet != nullptr);

			// Bone transform -> Float value
			{
				TBoundValueMap<FFloatAnimationAttribute>& BoneToFloatMap = *MakeBoundValueMap<FFloatAnimationAttribute>(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FFloatAnimationAttribute::StaticStruct(), Allocator));

				CHECK_MESSAGE("Attribute set map should not be empty", !BoneToFloatMap.IsEmpty());
				CHECK_MESSAGE("Unexpected set map size", BoneToFloatMap.Num() == FullBodyBoneSet->Num());
				CHECK_MESSAGE("Unexpected set map value type", BoneToFloatMap.GetValueType() == FFloatAnimationAttribute::StaticStruct());

				FFloatAnimationAttribute Value0{ 123.44f };
				FFloatAnimationAttribute Value1{ -123.44f };
				BoneToFloatMap.SetValue(FAttributeSetIndex(0), Value0);
				BoneToFloatMap.SetValue(FAttributeSetIndex(1), Value1);

				CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMap.GetValue(FAttributeSetIndex(0)).Value == Value0.Value);
				CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMap.GetValue(FAttributeSetIndex(1)).Value == Value1.Value);

				FFloatAnimationAttribute Value2{ -0.13544f };
				BoneToFloatMap.SetValue(FAttributeSetIndex(2), Value2);

				CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMap.GetValue(FAttributeSetIndex(2)).Value == Value2.Value);

				// Copy
				{
					TBoundValueMap<FFloatAnimationAttribute>& BoneToFloatMapCopy = *MakeBoundValueMap<FFloatAnimationAttribute>(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FFloatAnimationAttribute::StaticStruct(), Allocator));
					BoneToFloatMap.CopyTo(BoneToFloatMapCopy);

					CHECK_MESSAGE("Attribute set map should not be empty", !BoneToFloatMapCopy.IsEmpty());
					CHECK_MESSAGE("Unexpected set map size", BoneToFloatMapCopy.Num() == BoneToFloatMap.Num());
					CHECK_MESSAGE("Unexpected set map value type", BoneToFloatMapCopy.GetValueType() == BoneToFloatMap.GetValueType());

					CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMapCopy.GetValue(FAttributeSetIndex(0)).Value == Value0.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMapCopy.GetValue(FAttributeSetIndex(1)).Value == Value1.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMapCopy.GetValue(FAttributeSetIndex(2)).Value == Value2.Value);

					ReleaseBoundValueMap(&BoneToFloatMapCopy);
				}

				// Duplicate
				{
					TBoundValueMap<FFloatAnimationAttribute>& BoneToFloatMapCopy = *reinterpret_cast<TBoundValueMap<FFloatAnimationAttribute>*>(BoneToFloatMap.Duplicate(Allocator));

					CHECK_MESSAGE("Attribute set map should not be empty", !BoneToFloatMapCopy.IsEmpty());
					CHECK_MESSAGE("Unexpected set map size", BoneToFloatMapCopy.Num() == BoneToFloatMap.Num());
					CHECK_MESSAGE("Unexpected set map value type", BoneToFloatMapCopy.GetValueType() == BoneToFloatMap.GetValueType());

					CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMapCopy.GetValue(FAttributeSetIndex(0)).Value == Value0.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMapCopy.GetValue(FAttributeSetIndex(1)).Value == Value1.Value);
					CHECK_MESSAGE("Unexpected mapped value", BoneToFloatMapCopy.GetValue(FAttributeSetIndex(2)).Value == Value2.Value);

					ReleaseBoundValueMap(&BoneToFloatMapCopy);
				}

				// FillWithIdentity - general template path (non-transform value type)
				// The identity is a default-constructed value and the additive flag is ignored
				{
					// Seed with non-identity values so we can prove the fill overwrites them
					for (int32 Index = 0; Index < BoneToFloatMap.Num(); ++Index)
					{
						BoneToFloatMap.SetValue(FAttributeSetIndex(Index), FFloatAnimationAttribute{ 13.5f + Index });
					}

					// Non-additive identity
					BoneToFloatMap.FillWithIdentity(false);
					for (int32 Index = 0; Index < BoneToFloatMap.Num(); ++Index)
					{
						CHECK_MESSAGE("Float identity should be zero", BoneToFloatMap.GetValue(FAttributeSetIndex(Index)).Value == 0.0f);
					}

					// Re-seed and verify the additive flag has no effect for non-transform types
					for (int32 Index = 0; Index < BoneToFloatMap.Num(); ++Index)
					{
						BoneToFloatMap.SetValue(FAttributeSetIndex(Index), FFloatAnimationAttribute{ -7.25f - Index });
					}

					BoneToFloatMap.FillWithIdentity(true);
					for (int32 Index = 0; Index < BoneToFloatMap.Num(); ++Index)
					{
						CHECK_MESSAGE("Float additive identity should be zero", BoneToFloatMap.GetValue(FAttributeSetIndex(Index)).Value == 0.0f);
					}
				}

				// SetValueWithSetter / GetValueWithGetter - general template path (non-transform value type)
				// These move values through a type-erased callback that also receives the map's value type
				{
					const float ExpectedValue = 42.5f;

					bool bSetterValueTypeMatches = false;
					BoneToFloatMap.SetValueWithSetter(FAttributeSetIndex(1),
						[ExpectedValue, &bSetterValueTypeMatches](const UScriptStruct* ValueType, uint8* OutValuePtr)
						{
							bSetterValueTypeMatches = ValueType == FFloatAnimationAttribute::StaticStruct();
							reinterpret_cast<FFloatAnimationAttribute*>(OutValuePtr)->Value = ExpectedValue;
						});

					CHECK_MESSAGE("Setter should receive the map's value type", bSetterValueTypeMatches);
					CHECK_MESSAGE("Setter should write through to the map", BoneToFloatMap.GetValue(FAttributeSetIndex(1)).Value == ExpectedValue);

					bool bGetterValueTypeMatches = false;
					float ReadBackValue = 0.0f;
					BoneToFloatMap.GetValueWithGetter(FAttributeSetIndex(1),
						[&bGetterValueTypeMatches, &ReadBackValue](const UScriptStruct* ValueType, const uint8* ValuePtr)
						{
							bGetterValueTypeMatches = ValueType == FFloatAnimationAttribute::StaticStruct();
							ReadBackValue = reinterpret_cast<const FFloatAnimationAttribute*>(ValuePtr)->Value;
						});

					CHECK_MESSAGE("Getter should receive the map's value type", bGetterValueTypeMatches);
					CHECK_MESSAGE("Getter should read the value set previously", ReadBackValue == ExpectedValue);
				}

				ReleaseBoundValueMap(&BoneToFloatMap);
			}

			// Bone transform -> Bone transform value
			{
				TestBoneTransformAttributeBoundMap(*FullBodyBoneSet, Allocator, EBoneTransformType::VQSf);
				TestBoneTransformAttributeBoundMap(*FullBodyBoneSet, Allocator, EBoneTransformType::VQVf);

				TestBoneTransformAttributeBoundMap(*FullBodyBoneSet, Allocator, EBoneTransformType::VQSd);
				TestBoneTransformAttributeBoundMap(*FullBodyBoneSet, Allocator, EBoneTransformType::VQVd);
			}

			// Bone transform -> String value
			{
				TBoundValueMap<FStringAnimationAttribute>& BoneToStringMap = *MakeBoundValueMap<FStringAnimationAttribute>(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FStringAnimationAttribute::StaticStruct(), Allocator));

				CHECK_MESSAGE("Attribute set map should not be empty", !BoneToStringMap.IsEmpty());
				CHECK_MESSAGE("Unexpected set map size", BoneToStringMap.Num() == FullBodyBoneSet->Num());
				CHECK_MESSAGE("Unexpected set map value type", BoneToStringMap.GetValueType() == FStringAnimationAttribute::StaticStruct());

				FStringAnimationAttribute Value0{ TEXT("FooBar") };
				FStringAnimationAttribute Value1{ TEXT("Sweet123") };
				BoneToStringMap.SetValue(FAttributeSetIndex(0), Value0);
				BoneToStringMap.SetValue(FAttributeSetIndex(1), Value1);

				CHECK_MESSAGE("Unexpected mapped value", BoneToStringMap.GetValue(FAttributeSetIndex(0)).Value.Equals(Value0.Value));
				CHECK_MESSAGE("Unexpected mapped value", BoneToStringMap.GetValue(FAttributeSetIndex(1)).Value.Equals(Value1.Value));

				FStringAnimationAttribute Value2{ TEXT("01Wow") };
				BoneToStringMap.SetValue(FAttributeSetIndex(2), Value2);

				CHECK_MESSAGE("Unexpected mapped value", BoneToStringMap.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

				// Copy
				{
					TBoundValueMap<FStringAnimationAttribute>& BoneToStringMapCopy = *MakeBoundValueMap<FStringAnimationAttribute>(FBoundValueMap::FConstructArgs(*FullBodyBoneSet, FStringAnimationAttribute::StaticStruct(), Allocator));
					BoneToStringMap.CopyTo(BoneToStringMapCopy);

					CHECK_MESSAGE("Attribute set map should not be empty", !BoneToStringMapCopy.IsEmpty());
					CHECK_MESSAGE("Unexpected set map size", BoneToStringMapCopy.Num() == BoneToStringMap.Num());
					CHECK_MESSAGE("Unexpected set map value type", BoneToStringMapCopy.GetValueType() == BoneToStringMap.GetValueType());

					CHECK_MESSAGE("Unexpected mapped value", BoneToStringMapCopy.GetValue(FAttributeSetIndex(0)).Value.Equals(Value0.Value));
					CHECK_MESSAGE("Unexpected mapped value", BoneToStringMapCopy.GetValue(FAttributeSetIndex(1)).Value.Equals(Value1.Value));
					CHECK_MESSAGE("Unexpected mapped value", BoneToStringMapCopy.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

					ReleaseBoundValueMap(&BoneToStringMapCopy);
				}

				// Duplicate
				{
					TBoundValueMap<FStringAnimationAttribute>& BoneToStringMapCopy = *reinterpret_cast<TBoundValueMap<FStringAnimationAttribute>*>(BoneToStringMap.Duplicate(Allocator));

					CHECK_MESSAGE("Attribute set map should not be empty", !BoneToStringMapCopy.IsEmpty());
					CHECK_MESSAGE("Unexpected set map size", BoneToStringMapCopy.Num() == BoneToStringMap.Num());
					CHECK_MESSAGE("Unexpected set map value type", BoneToStringMapCopy.GetValueType() == BoneToStringMap.GetValueType());

					CHECK_MESSAGE("Unexpected mapped value", BoneToStringMapCopy.GetValue(FAttributeSetIndex(0)).Value.Equals(Value0.Value));
					CHECK_MESSAGE("Unexpected mapped value", BoneToStringMapCopy.GetValue(FAttributeSetIndex(1)).Value.Equals(Value1.Value));
					CHECK_MESSAGE("Unexpected mapped value", BoneToStringMapCopy.GetValue(FAttributeSetIndex(2)).Value.Equals(Value2.Value));

					ReleaseBoundValueMap(&BoneToStringMapCopy);
				}

				// FillWithIdentity - general template path (non-transform value type)
				// The identity is a default-constructed value and the additive flag is ignored
				{
					// Seed with non-identity values so we can prove the fill overwrites them
					for (int32 Index = 0; Index < BoneToStringMap.Num(); ++Index)
					{
						BoneToStringMap.SetValue(FAttributeSetIndex(Index), FStringAnimationAttribute{ TEXT("ABC") });
					}

					// Non-additive identity
					BoneToStringMap.FillWithIdentity(false);
					for (int32 Index = 0; Index < BoneToStringMap.Num(); ++Index)
					{
						CHECK_MESSAGE("String identity should be empty", BoneToStringMap.GetValue(FAttributeSetIndex(Index)).Value.IsEmpty());
					}

					// Re-seed and verify the additive flag has no effect for non-transform types
					for (int32 Index = 0; Index < BoneToStringMap.Num(); ++Index)
					{
						BoneToStringMap.SetValue(FAttributeSetIndex(Index), FStringAnimationAttribute{ TEXT("ABC") });
					}

					BoneToStringMap.FillWithIdentity(true);
					for (int32 Index = 0; Index < BoneToStringMap.Num(); ++Index)
					{
						CHECK_MESSAGE("String identity should be empty", BoneToStringMap.GetValue(FAttributeSetIndex(Index)).Value.IsEmpty());
					}
				}

				// SetValueWithSetter / GetValueWithGetter - general template path (non-transform value type)
				// These move values through a type-erased callback that also receives the map's value type
				{
					const FString ExpectedValue = TEXT("ABC");

					bool bSetterValueTypeMatches = false;
					BoneToStringMap.SetValueWithSetter(FAttributeSetIndex(1),
						[ExpectedValue, &bSetterValueTypeMatches](const UScriptStruct* ValueType, uint8* OutValuePtr)
						{
							bSetterValueTypeMatches = ValueType == FStringAnimationAttribute::StaticStruct();
							reinterpret_cast<FStringAnimationAttribute*>(OutValuePtr)->Value = ExpectedValue;
						});

					CHECK_MESSAGE("Setter should receive the map's value type", bSetterValueTypeMatches);
					CHECK_MESSAGE("Setter should write through to the map", BoneToStringMap.GetValue(FAttributeSetIndex(1)).Value == ExpectedValue);

					bool bGetterValueTypeMatches = false;
					FString ReadBackValue;
					BoneToStringMap.GetValueWithGetter(FAttributeSetIndex(1),
						[&bGetterValueTypeMatches, &ReadBackValue](const UScriptStruct* ValueType, const uint8* ValuePtr)
						{
							bGetterValueTypeMatches = ValueType == FStringAnimationAttribute::StaticStruct();
							ReadBackValue = reinterpret_cast<const FStringAnimationAttribute*>(ValuePtr)->Value;
						});

					CHECK_MESSAGE("Getter should receive the map's value type", bGetterValueTypeMatches);
					CHECK_MESSAGE("Getter should read the value set previously", ReadBackValue == ExpectedValue);
				}

				ReleaseBoundValueMap(&BoneToStringMap);
			}
		}
	}
}
