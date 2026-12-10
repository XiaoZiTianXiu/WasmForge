// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "TransformerTestUtil.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/Transformers/Accumulate.h"
#include "UAF/ValueRuntime/Transformers/Interpolate.h"
#include "UAF/ValueRuntime/Transformers/Layer.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	namespace
	{
		const FName PresenceNameA = TEXT("AttrA");
		const FName PresenceNameB = TEXT("AttrB");

		template <typename AttributeType>
		void AddUnbound(FValueBundle& Bundle, FName Name, const AttributeType& Value)
		{
			Bundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(Name, Value);
		}

		template <typename AttributeType>
		const AttributeType* FindUnbound(const FValueBundle& Bundle, FName Name)
		{
			const TUnboundValueMap<AttributeType>* Map = Bundle.GetUnboundValueMaps().Find<AttributeType>();
			return Map != nullptr ? Map->Find(Name) : nullptr;
		}

		FValueBundleHeap MakeLocalBundle(const FNamedSetSchema& NamedSet)
		{
			FValueBundleHeap Bundle(NamedSet);
			Bundle.SetValueSpace(FValueSpace(EValueSpaceType::Local));
			return Bundle;
		}

		// Layers a base carrying two names over a layer carrying only the first, so the second name reaches the
		// base-only path inside the per-type unbound transformer. Each value type has its own specialization of
		// that transformer, so every type has to be exercised.
		template <typename AttributeType>
		void CheckLayerRetainsBaseOnlyValue(
			const FNamedSetSchema& NamedSet,
			const AttributeType& BaseValueA,
			const AttributeType& LayerValueA,
			const AttributeType& BaseValueB,
			TFunctionRef<bool(const AttributeType&, const AttributeType&)> IsEqual,
			const TCHAR* TypeName)
		{
			FValueBundleHeap BaseBundle = MakeLocalBundle(NamedSet);
			FValueBundleHeap LayerBundle = MakeLocalBundle(NamedSet);

			AddUnbound<AttributeType>(BaseBundle, PresenceNameA, BaseValueA);
			AddUnbound<AttributeType>(BaseBundle, PresenceNameB, BaseValueB);
			AddUnbound<AttributeType>(LayerBundle, PresenceNameA, LayerValueA);

			FValueBundleHeap OutputBundle = MakeLocalBundle(NamedSet);
			Transformers::FLayer::Apply(FValueRuntimeRegistry::Get().GetTransformerMap(), BaseBundle, LayerBundle, 0.25f, OutputBundle);

			// The layered name is the case the existing tests already cover, checked here only to prove the
			// transformer ran rather than the whole map being duplicated at the collection level
			CHECK_MESSAGE(FString::Format(TEXT("{0}: the layered name should be present"), { TypeName }),
				FindUnbound<AttributeType>(OutputBundle, PresenceNameA) != nullptr);

			const AttributeType* Retained = FindUnbound<AttributeType>(OutputBundle, PresenceNameB);
			CHECK_MESSAGE(FString::Format(TEXT("{0}: a base name with no layer value should be retained"), { TypeName }),
				Retained != nullptr);

			if (Retained != nullptr)
			{
				CHECK_MESSAGE(FString::Format(TEXT("{0}: a retained base value should pass through unchanged"), { TypeName }),
					IsEqual(*Retained, BaseValueB));
			}
		}
	}

	// These transformers decide what to do with a value map based on whether it is present in each input, and those
	// presence branches are invisible to the per-value transformer tests: FTransformerBinaryTest always populates
	// both inputs with the same single attribute name, so the one-sided branches are never entered.
	TEST_CASE("UAF.ValueRuntime.Transformers.UnboundMapPresence", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
			{
				// Not terribly clean, we cast away the 'const' to modify the skeleton
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);

				// When our modifier is destroyed here, it will rebuild the skeleton
			});

		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();
		const FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
		SetBinding->AddBoneToSet(TEXT("Root"), SetAGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema* SetAPtr = Schema->FindNamedSet(TEXT("SetA"));
		REQUIRE_MESSAGE("SetA should be valid", SetAPtr != nullptr);
		const FNamedSetSchema& SetA = *SetAPtr;

		// Unbound maps are keyed by name alone, so they do not need to be declared in the set

		const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();

		// Accumulate is documented as Output = A + (B * WeightB), and treats a missing B value as zero, so a map
		// carried only by A must survive into a separate output bundle rather than being dropped
		{
			INFO("AccumulateKeepsMapPresentOnlyInA");

			FValueBundleHeap InputA = MakeLocalBundle(SetA);
			FValueBundleHeap InputB = MakeLocalBundle(SetA);

			AddUnbound<FFloatAnimationAttribute>(InputA, PresenceNameA, FFloatAnimationAttribute{ 5.0f });

			// InputB deliberately carries no float map at all

			FValueBundleHeap OutputBundle = MakeLocalBundle(SetA);
			Transformers::FAccumulate::Apply(TransformerMap, InputA, InputB, 0.25f, OutputBundle);

			const FFloatAnimationAttribute* Result = FindUnbound<FFloatAnimationAttribute>(OutputBundle, PresenceNameA);
			CHECK_MESSAGE("A map present only in A should survive into the output", Result != nullptr);

			if (Result != nullptr)
			{
				CHECK_MESSAGE(FString::Format(TEXT("Its value should be unchanged, got {0}"), { Result->Value }),
					FMath::IsNearlyEqual(Result->Value, 5.0f));
			}
		}

		// Interpolate's bound path duplicates a map carried only by A, so its unbound path must agree
		{
			INFO("InterpolateKeepsMapPresentOnlyInA");

			FValueBundleHeap InputA = MakeLocalBundle(SetA);
			FValueBundleHeap InputB = MakeLocalBundle(SetA);

			AddUnbound<FFloatAnimationAttribute>(InputA, PresenceNameA, FFloatAnimationAttribute{ 5.0f });

			// InputB deliberately carries no float map at all

			FValueBundleHeap OutputBundle = MakeLocalBundle(SetA);
			Transformers::FInterpolate::Apply(TransformerMap, InputA, InputB, 0.25f, OutputBundle);

			const FFloatAnimationAttribute* Result = FindUnbound<FFloatAnimationAttribute>(OutputBundle, PresenceNameA);
			CHECK_MESSAGE("A map present only in A should survive into the output", Result != nullptr);

			if (Result != nullptr)
			{
				CHECK_MESSAGE(FString::Format(TEXT("Its value should be unchanged, got {0}"), { Result->Value }),
					FMath::IsNearlyEqual(Result->Value, 5.0f));
			}
		}

		// Layer.h documents that extra layer values are dropped but base values are not, so a base name the layer
		// does not carry must pass through. This is per value type because each has its own transformer.
		{
			INFO("LayerRetainsBaseOnlyValues");

			CheckLayerRetainsBaseOnlyValue<FFloatAnimationAttribute>(
				SetA,
				FFloatAnimationAttribute{ 5.0f }, FFloatAnimationAttribute{ 8.0f }, FFloatAnimationAttribute{ 3.0f },
				[](const FFloatAnimationAttribute& Lhs, const FFloatAnimationAttribute& Rhs) { return FMath::IsNearlyEqual(Lhs.Value, Rhs.Value); },
				TEXT("Float"));

			CheckLayerRetainsBaseOnlyValue<FIntegerAnimationAttribute>(
				SetA,
				FIntegerAnimationAttribute{ 5 }, FIntegerAnimationAttribute{ 8 }, FIntegerAnimationAttribute{ 3 },
				[](const FIntegerAnimationAttribute& Lhs, const FIntegerAnimationAttribute& Rhs) { return Lhs.Value == Rhs.Value; },
				TEXT("Integer"));

			CheckLayerRetainsBaseOnlyValue<FVectorAnimationAttribute>(
				SetA,
				FVectorAnimationAttribute{ FVector(1.0, 2.0, 3.0) }, FVectorAnimationAttribute{ FVector(4.0, 5.0, 6.0) }, FVectorAnimationAttribute{ FVector(7.0, 8.0, 9.0) },
				[](const FVectorAnimationAttribute& Lhs, const FVectorAnimationAttribute& Rhs) { return Lhs.Value.Equals(Rhs.Value); },
				TEXT("Vector"));

			const FQuat QuatBaseA(FVector::ZAxisVector, UE_HALF_PI);
			const FQuat QuatLayerA(FVector::YAxisVector, UE_HALF_PI);
			const FQuat QuatBaseB(FVector::XAxisVector, UE_HALF_PI);

			CheckLayerRetainsBaseOnlyValue<FQuaternionAnimationAttribute>(
				SetA,
				FQuaternionAnimationAttribute{ QuatBaseA }, FQuaternionAnimationAttribute{ QuatLayerA }, FQuaternionAnimationAttribute{ QuatBaseB },
				[](const FQuaternionAnimationAttribute& Lhs, const FQuaternionAnimationAttribute& Rhs) { return Lhs.Value.Equals(Rhs.Value); },
				TEXT("Quaternion"));

			const FTransform TransformBaseA(QuatBaseA, FVector(10.0, 20.0, 30.0), FVector(2.0));
			const FTransform TransformLayerA(QuatLayerA, FVector(40.0, 50.0, 60.0), FVector(3.0));
			const FTransform TransformBaseB(QuatBaseB, FVector(70.0, 80.0, 90.0), FVector(4.0));

			CheckLayerRetainsBaseOnlyValue<FTransformAnimationAttribute>(
				SetA,
				FTransformAnimationAttribute{ TransformBaseA }, FTransformAnimationAttribute{ TransformLayerA }, FTransformAnimationAttribute{ TransformBaseB },
				[](const FTransformAnimationAttribute& Lhs, const FTransformAnimationAttribute& Rhs) { return Lhs.Value.Equals(Rhs.Value); },
				TEXT("Transform"));

			CheckLayerRetainsBaseOnlyValue<FBoneTransformAnimationAttribute>(
				SetA,
				FBoneTransformAnimationAttribute{ TransformBaseA }, FBoneTransformAnimationAttribute{ TransformLayerA }, FBoneTransformAnimationAttribute{ TransformBaseB },
				[](const FBoneTransformAnimationAttribute& Lhs, const FBoneTransformAnimationAttribute& Rhs) { return Lhs.Value.Equals(Rhs.Value); },
				TEXT("BoneTransform"));
		}
	}
}
