// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "TransformerTestUtil.h"
#include "UAF/ValueRuntime/Transformers/Validate.h"

#include <catch2/catch_test_macros.hpp>
#include <limits>

// Validate specializations are only registered when values are validated, otherwise every value is valid
#if UE_UAF_VALIDATE_MAPPED_VALUES

namespace UE::UAF::Tests::ValidateTransformer
{
	template <typename AttributeType, typename ValueType>
	AttributeType MakeAttribute(const ValueType& Value)
	{
		AttributeType Attribute;
		Attribute.Value = Value;
		return Attribute;
	}

	// Validates a bundle that holds the specified value in a bound value map, all other values are identity
	template <typename AttributeType>
	bool ValidateBoundValue(
		const FNamedSetSchema& NamedSet,
		FName AttributeName,
		const AttributeType& Value,
		TBoundMapFactory<AttributeType> MakeBoundMap = MakeDefaultBoundMapFactory<AttributeType>(),
		Transformers::EValidateRotations ValidateRotations = Transformers::EValidateRotations::MustBeNormalized)
	{
		FValueBundleHeap Bundle(NamedSet);

		const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>();
		REQUIRE(TypedSet != nullptr);

		const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName);
		REQUIRE(static_cast<bool>(AttributeSetIndex));

		TBoundValueMap<AttributeType>* BoundValues = MakeBoundMap(Bundle.GetBoundValueMaps(), FAttributeMappingKey::MakeFromTo<AttributeType>());
		REQUIRE(BoundValues != nullptr);

		BoundValues->FillWithIdentity(false);
		BoundValues->SetValue(AttributeSetIndex, Value);

		return Transformers::FValidate::Apply(FValueRuntimeRegistry::Get().GetTransformerMap(), Bundle, ValidateRotations);
	}

	// Validates a bundle that holds the specified value in an unbound value map
	template <typename AttributeType>
	bool ValidateUnboundValue(
		const FNamedSetSchema& NamedSet,
		FName AttributeName,
		const AttributeType& Value,
		Transformers::EValidateRotations ValidateRotations = Transformers::EValidateRotations::MustBeNormalized)
	{
		FValueBundleHeap Bundle(NamedSet);
		Bundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(AttributeName, Value);

		return Transformers::FValidate::Apply(FValueRuntimeRegistry::Get().GetTransformerMap(), Bundle, ValidateRotations);
	}
}

TEST_CASE("UAF.ValueRuntime.Transformers.Validate", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;
	using namespace UE::UAF::Tests::ValidateTransformer;

	ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

	TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
		{
			// Not terribly clean, we cast away the 'const' to modify the skeleton
			FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
			FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

			SkeletonModifier.Add(FMeshBoneInfo(TEXT("BoneAttr"), TEXT("BoneAttr"), INDEX_NONE), FTransform::Identity);

			// When our modifier is destroyed here, it will rebuild the skeleton
		});

	REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

	TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
	const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

	const FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));

	SetBinding->AddBoneToSet(TEXT("BoneAttr"), SetAGuid);
	SetBinding->AddAttributeToSet(TEXT("FloatAttr"), FFloatAnimationAttribute::StaticStruct(), SetAGuid);
	SetBinding->AddAttributeToSet(TEXT("TransformAttr"), FTransformAnimationAttribute::StaticStruct(), SetAGuid);
	SetBinding->AddAttributeToSet(TEXT("VectorAttr"), FVectorAnimationAttribute::StaticStruct(), SetAGuid);
	SetBinding->AddAttributeToSet(TEXT("QuatAttr"), FQuaternionAnimationAttribute::StaticStruct(), SetAGuid);

	const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
	const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");

	const float FloatNaN = std::numeric_limits<float>::quiet_NaN();
	const float FloatInf = std::numeric_limits<float>::infinity();
	const double DoubleNaN = std::numeric_limits<double>::quiet_NaN();
	const double DoubleInf = std::numeric_limits<double>::infinity();

	const FTransform FiniteTransform(FQuat(0.0, 1.0, 0.0, 0.0), FVector(100.0, 200.0, 300.0), FVector(1.0));
	const FTransform NaNTransform(FQuat::Identity, FVector(DoubleNaN, 0.0, 0.0), FVector(1.0));

	// Length of about 0.62, well outside the normalization tolerance
	const FQuat UnnormalizedQuat(0.2, 0.5, 0.3, 0.1);
	const FTransform UnnormalizedTransform(UnnormalizedQuat, FVector(100.0, 200.0, 300.0), FVector(1.0));

	{
		INFO("Finite values are valid");

		for (EBoneTransformType TransformType : AllBoneTransformTypes())
		{
			CHECK(ValidateBoundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(FiniteTransform), MakeBoneTransformMapFactory(TransformType)));
		}
		CHECK(ValidateUnboundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(FiniteTransform)));

		CHECK(ValidateBoundValue(SetA, TEXT("FloatAttr"), MakeAttribute<FFloatAnimationAttribute>(1.5f)));
		CHECK(ValidateUnboundValue(SetA, TEXT("FloatAttr"), MakeAttribute<FFloatAnimationAttribute>(1.5f)));

		CHECK(ValidateBoundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(FiniteTransform)));
		CHECK(ValidateUnboundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(FiniteTransform)));

		CHECK(ValidateBoundValue(SetA, TEXT("VectorAttr"), MakeAttribute<FVectorAnimationAttribute>(FVector(1.0, 2.0, 3.0))));
		CHECK(ValidateUnboundValue(SetA, TEXT("VectorAttr"), MakeAttribute<FVectorAnimationAttribute>(FVector(1.0, 2.0, 3.0))));

		CHECK(ValidateBoundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(UnnormalizedQuat.GetNormalized())));
		CHECK(ValidateUnboundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(UnnormalizedQuat.GetNormalized())));
	}

	{
		INFO("Non-normalized rotations are invalid");

		for (EBoneTransformType TransformType : AllBoneTransformTypes())
		{
			CHECK_FALSE(ValidateBoundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(UnnormalizedTransform), MakeBoneTransformMapFactory(TransformType)));
		}
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(UnnormalizedTransform)));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(UnnormalizedTransform)));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(UnnormalizedTransform)));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(UnnormalizedQuat)));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(UnnormalizedQuat)));
	}

	{
		INFO("Non-normalized rotations are valid when allowed");

		constexpr Transformers::EValidateRotations AllowUnnormalized = Transformers::EValidateRotations::AllowUnnormalized;

		for (EBoneTransformType TransformType : AllBoneTransformTypes())
		{
			CHECK(ValidateBoundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(UnnormalizedTransform), MakeBoneTransformMapFactory(TransformType), AllowUnnormalized));
		}
		CHECK(ValidateUnboundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(UnnormalizedTransform), AllowUnnormalized));

		CHECK(ValidateBoundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(UnnormalizedTransform), MakeDefaultBoundMapFactory<FTransformAnimationAttribute>(), AllowUnnormalized));
		CHECK(ValidateUnboundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(UnnormalizedTransform), AllowUnnormalized));

		CHECK(ValidateBoundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(UnnormalizedQuat), MakeDefaultBoundMapFactory<FQuaternionAnimationAttribute>(), AllowUnnormalized));
		CHECK(ValidateUnboundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(UnnormalizedQuat), AllowUnnormalized));

		// NaN is never allowed
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(NaNTransform), AllowUnnormalized));
	}

	{
		INFO("NaN values are invalid");

		for (EBoneTransformType TransformType : AllBoneTransformTypes())
		{
			CHECK_FALSE(ValidateBoundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(NaNTransform), MakeBoneTransformMapFactory(TransformType)));
		}
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("BoneAttr"), MakeAttribute<FBoneTransformAnimationAttribute>(NaNTransform)));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("FloatAttr"), MakeAttribute<FFloatAnimationAttribute>(FloatNaN)));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("FloatAttr"), MakeAttribute<FFloatAnimationAttribute>(FloatNaN)));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(NaNTransform)));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("TransformAttr"), MakeAttribute<FTransformAnimationAttribute>(NaNTransform)));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("VectorAttr"), MakeAttribute<FVectorAnimationAttribute>(FVector(0.0, DoubleNaN, 0.0))));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("VectorAttr"), MakeAttribute<FVectorAnimationAttribute>(FVector(0.0, DoubleNaN, 0.0))));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(FQuat(0.0, 0.0, DoubleNaN, 1.0))));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("QuatAttr"), MakeAttribute<FQuaternionAnimationAttribute>(FQuat(0.0, 0.0, DoubleNaN, 1.0))));
	}

	{
		INFO("Inf is valid for floats only");

		CHECK(ValidateBoundValue(SetA, TEXT("FloatAttr"), MakeAttribute<FFloatAnimationAttribute>(FloatInf)));
		CHECK(ValidateUnboundValue(SetA, TEXT("FloatAttr"), MakeAttribute<FFloatAnimationAttribute>(FloatInf)));

		CHECK_FALSE(ValidateBoundValue(SetA, TEXT("VectorAttr"), MakeAttribute<FVectorAnimationAttribute>(FVector(DoubleInf, 0.0, 0.0))));
		CHECK_FALSE(ValidateUnboundValue(SetA, TEXT("VectorAttr"), MakeAttribute<FVectorAnimationAttribute>(FVector(DoubleInf, 0.0, 0.0))));
	}

	{
		INFO("An empty bundle is valid");

		const FValueBundleHeap Bundle(SetA);
		CHECK(Transformers::FValidate::Apply(FValueRuntimeRegistry::Get().GetTransformerMap(), Bundle));
	}
}

#endif
