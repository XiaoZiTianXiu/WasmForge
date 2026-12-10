// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "TransformerTestUtil.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/BoundValueMap.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	namespace
	{
		// Builds a map the way a transformer does, but with the value type and the layout supplied separately
		// so a test can deliberately mismatch them.
		template <typename LayoutType>
		FBoundValueMap* MakeBoundMapWithLayout(const FTypedSetSchema& TypedSet, UScriptStruct* ReportedValueType, FReallocFun Allocator)
		{
			return MakeBoundValueMap<LayoutType>(FBoundValueMap::FConstructArgs(TypedSet, ReportedValueType, Allocator));
		}

		template <typename AttributeType>
		void CheckLayoutAccepted(const FNamedSetSchema& NamedSet, FReallocFun Allocator)
		{
			const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>();
			REQUIRE_MESSAGE(FString::Format(TEXT("Typed set for {0} should be valid"), { *GetNameSafe(AttributeType::StaticStruct()) }), TypedSet != nullptr);

			FBoundValueMap* Map = MakeBoundMapWithLayout<AttributeType>(*TypedSet, AttributeType::StaticStruct(), Allocator);

			TOptional<FString> MaybeError = ValidateBoundMapLayout<AttributeType>(*Map);
			CHECK_MESSAGE(FString::Format(TEXT("A correctly allocated {0} map should validate: {1}"),
				{ *GetNameSafe(AttributeType::StaticStruct()), MaybeError.IsSet() ? *MaybeError : FString() }), !MaybeError.IsSet());

			ReleaseBoundValueMap(Map);
		}

		// Builds a map whose layout comes from LayoutType while it reports AttributeType, which is exactly what a
		// transformer produces when its MakeBoundValueMap template argument does not match the type it is transforming,
		// then checks the validator rejects it.
		template <typename AttributeType, typename LayoutType>
		void CheckMismatchedLayoutRejected(const FNamedSetSchema& NamedSet, FReallocFun Allocator)
		{
			const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>();
			REQUIRE_MESSAGE(FString::Format(TEXT("Typed set for {0} should be valid"), { *GetNameSafe(AttributeType::StaticStruct()) }), TypedSet != nullptr);

			FBoundValueMap* Map = MakeBoundMapWithLayout<LayoutType>(*TypedSet, AttributeType::StaticStruct(), Allocator);

			// The mismatch is invisible to the type system: the map still reports the right value type, so it still
			// casts cleanly to the type the transformer writes and the test harness reads
			CHECK_MESSAGE("A mistyped map still reports the expected value type", Map->GetValueType() == AttributeType::StaticStruct());
			CHECK_MESSAGE("A mistyped map still casts to the expected value type", Cast<AttributeType>(Map) != nullptr);

			TOptional<FString> MaybeError = ValidateBoundMapLayout<AttributeType>(*Map);
			CHECK_MESSAGE(FString::Format(TEXT("A {0} map allocated with a {1} layout should be rejected"),
				{ *GetNameSafe(AttributeType::StaticStruct()), *GetNameSafe(LayoutType::StaticStruct()) }), MaybeError.IsSet());

			ReleaseBoundValueMap(Map);
		}
	}

	// A bound value map takes its layout from the MakeBoundValueMap template argument and its reported value type from
	// the construction args, and nothing cross-checks the two. Transformers spell the type twice at every out-of-place
	// allocation site, so getting them out of step is a single-token mistake that produces a map which reads back every
	// value it was given. These tests pin the layout validator the transformer tests rely on to catch that.
	TEST_CASE("UAF.ValueRuntime.BoundMapLayout", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
			{
				// Not terribly clean, we cast away the 'const' to modify the skeleton
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 1), FTransform::Identity);

				// When our modifier is destroyed here, it will rebuild the skeleton
			});

		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		const FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));

		SetBinding->AddBoneToSet(TEXT("Root"), SetAGuid);
		SetBinding->AddBoneToSet(TEXT("Pelvis"), SetAGuid);
		SetBinding->AddBoneToSet(TEXT("Spine"), SetAGuid);

		// Two attributes per type so the validator can observe the element stride and not just the allocation size
		SetBinding->AddAttributeToSet(TEXT("FloatA"), FFloatAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("FloatB"), FFloatAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("IntegerA"), FIntegerAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("IntegerB"), FIntegerAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("VectorA"), FVectorAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("VectorB"), FVectorAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("QuatA"), FQuaternionAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("QuatB"), FQuaternionAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("TransformA"), FTransformAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("TransformB"), FTransformAnimationAttribute::StaticStruct(), SetAGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema* SetA = Schema->FindNamedSet(TEXT("SetA"));
		REQUIRE_MESSAGE("SetA should be valid", SetA != nullptr);

		FReallocFun Allocator = &FAllocatorTypeTrait<FDefaultAllocator>::Realloc;

		// A map allocated with the template argument matching its value type validates
		{
			INFO("MatchingLayout");

			CheckLayoutAccepted<FFloatAnimationAttribute>(*SetA, Allocator);
			CheckLayoutAccepted<FIntegerAnimationAttribute>(*SetA, Allocator);
			CheckLayoutAccepted<FVectorAnimationAttribute>(*SetA, Allocator);
			CheckLayoutAccepted<FQuaternionAnimationAttribute>(*SetA, Allocator);
			CheckLayoutAccepted<FTransformAnimationAttribute>(*SetA, Allocator);
		}

		// Every bone transform storage format is a valid layout for a bone transform map
		{
			INFO("MatchingBoneTransformLayout");

			const FTypedSetSchema* BoneSet = SetA->FindTypedSet<FBoneTransformAnimationAttribute>();
			REQUIRE_MESSAGE("Bone typed set should be valid", BoneSet != nullptr);

			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				const TBoundValueMap<FBoneTransformAnimationAttribute>::FConstructArgs Args(*BoneSet, FBoneTransformAnimationAttribute::StaticStruct(), Allocator, TransformType);
				FBoundValueMap* Map = MakeBoundValueMap<FBoneTransformAnimationAttribute>(Args);

				TOptional<FString> MaybeError = ValidateBoundMapLayout<FBoneTransformAnimationAttribute>(*Map);
				CHECK_MESSAGE(FString::Format(TEXT("Bone transform format {0} should validate: {1}"),
					{ (int32)TransformType, MaybeError.IsSet() ? *MaybeError : FString() }), !MaybeError.IsSet());

				ReleaseBoundValueMap(Map);
			}
		}

		// A map allocated with a template argument that does not match its value type is rejected.
		// The vector/transform pair is the mistake CL 56696242 fixed in FOverwrite_VectorAttribute.
		{
			INFO("MismatchedLayout");

			CheckMismatchedLayoutRejected<FVectorAnimationAttribute, FTransformAnimationAttribute>(*SetA, Allocator);
			CheckMismatchedLayoutRejected<FQuaternionAnimationAttribute, FTransformAnimationAttribute>(*SetA, Allocator);
			CheckMismatchedLayoutRejected<FFloatAnimationAttribute, FVectorAnimationAttribute>(*SetA, Allocator);
			CheckMismatchedLayoutRejected<FTransformAnimationAttribute, FVectorAnimationAttribute>(*SetA, Allocator);
		}

		// A bone transform map allocated through the general template stores plain FTransforms rather than the
		// packed transform format the bone transform specialization expects, which no format's layout matches
		{
			INFO("MismatchedBoneTransformLayout");

			CheckMismatchedLayoutRejected<FBoneTransformAnimationAttribute, FTransformAnimationAttribute>(*SetA, Allocator);
		}
	}
}
