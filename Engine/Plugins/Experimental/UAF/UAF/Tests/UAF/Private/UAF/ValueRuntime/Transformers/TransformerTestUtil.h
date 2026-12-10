// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TestHarness.h"

#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UAF/ValueRuntime/Transformers/Layer.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	// Creates a new set binding for testing
	// Optionally can provide a function to operate on the skeleton to apply any modifications if needed
	// SetBinding will be created with the following set hierarchy:
	// (Everything Set)
	// \_ SetA
	//    \_ SetB
	//    \_ SetC
	inline TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> BuildSetBinding(TFunction<void(TNonNullPtr<USkeleton>)> SkeletonModifier)
	{
		UAbstractSkeletonSetBinding* SetBinding = NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), UAbstractSkeletonSetBinding::StaticClass(), TEXT("TestBindingAsset"), RF_Transient);
		if (!SetBinding)
		{
			return MakeError("Failed to create binding asset");
		}
		SetBinding->AddDefaultAttributes();

		UAbstractSkeletonSetCollection* SetCollection = NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), UAbstractSkeletonSetCollection::StaticClass(), TEXT("TestSetCollectionAsset"), RF_Transient);
		if (!SetCollection)
		{
			return MakeError("Failed to create set collection asset");
		}

		FUAFSetGuid SetAGuid = SetCollection->AddSet("SetA");
		SetCollection->AddSet("SetB", SetAGuid);
		SetCollection->AddSet("SetC", SetAGuid);

		bool bSuccess = SetBinding->SetSetCollection(SetCollection);
		if (!bSuccess)
		{
			return MakeError("Failed to set set collection on our binding");
		}

		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), USkeleton::StaticClass(), TEXT("TestSkeletonAsset"), RF_Transient);
		if (!Skeleton)
		{
			return MakeError("Failed to create skeleton asset");
		}

		if (SkeletonModifier.IsSet())
		{
			SkeletonModifier(Skeleton);
		}

		bSuccess = SetBinding->SetSkeleton(Skeleton);
		if (!bSuccess)
		{
			return MakeError("Failed to set skeleton on our binding");
		}

		return MakeValue(TStrongObjectPtr<UAbstractSkeletonSetBinding>(SetBinding));
	}

	// The factory used by the transformer tests to construct an input's bound value map.
	// Defaulted to the runtime's default format; override it (e.g. via MakeBoneTransformMapFactory)
	// to control the storage format of the input map and exercise each format variant.
	template <typename AttributeType>
	using TBoundMapFactory = TFunction<TBoundValueMap<AttributeType>*(FBoundMapCollection& Maps, const FAttributeMappingKey& MappingKey)>;

	// The default bound map factory, constructing a map using the runtime's default format for the type.
	template <typename AttributeType>
	inline TBoundMapFactory<AttributeType> MakeDefaultBoundMapFactory()
	{
		return [](FBoundMapCollection& Maps, const FAttributeMappingKey& MappingKey)
			{
				return Maps.FindOrAdd<AttributeType>(MappingKey);
			};
	}

	// Enumerates every bone transform storage types.
	// Used to exhaustively exercise transformers against each input map format variant.
	inline TArray<EBoneTransformType> AllBoneTransformTypes()
	{
		return { EBoneTransformType::VQSf, EBoneTransformType::VQSd, EBoneTransformType::VQVf, EBoneTransformType::VQVd };
	}

	// Builds a bound map factory that constructs bone transform maps using a specific transform type.
	// Assign the result to a transformer test's MakeInputBoundMap* hook to control the input map format.
	inline TBoundMapFactory<FBoneTransformAnimationAttribute> MakeBoneTransformMapFactory(EBoneTransformType TransformType)
	{
		return [TransformType](FBoundMapCollection& Maps, const FAttributeMappingKey& MappingKey)
			{
				return Maps.FindOrAdd<FBoneTransformAnimationAttribute>(MappingKey, TransformType);
			};
	}

	// Adjusts a transforms' scale so it is representable in the given bone transform type, mirroring the scale a
	// bound value map of that format would store and return. VQS stores a single uniform scale (broadcast on read), and VQV
	// stores full scale. Use this to keep test inputs valid for a format and to derive expected results without
	// round-tripping through a bound value map, which would ensure when scale data is discarded (see TransformSetter).
	inline FTransform SanitizeForFormat(EBoneTransformType TransformType, const FTransform& Value)
	{
		FTransform Result = Value;
		if (TransformType == EBoneTransformType::VQSf || TransformType == EBoneTransformType::VQSd)
		{
			// Truncate scale
			Result.SetScale3D(FVector(Value.GetScale3D().X));
		}
		return Result;
	}

	// Validates that a bound value map's physical layout agrees with the value type it reports.
	// Returns a description of the mismatch, or an unset optional when the map is consistent.
	//
	// MakeBoundValueMap takes the layout (allocation size, element stride, vtable) from its template
	// argument but takes the reported value type from the construction args, and nothing cross-checks
	// the two. A transformer that allocates its output with the wrong template argument therefore
	// produces a map that still casts cleanly and still reads back the values that were written to it,
	// because the write and the read agree on the same wrong stride. Comparing values alone can never
	// detect this, so transformer tests must validate the layout explicitly.
	template <typename AttributeType>
	inline TOptional<FString> ValidateBoundMapLayout(const FBoundValueMap& Map)
	{
		if (Map.GetValueType() != AttributeType::StaticStruct())
		{
			return FString::Format(TEXT("Map reports value type {0}, expected {1}"),
				{ *GetNameSafe(Map.GetValueType()), *GetNameSafe(AttributeType::StaticStruct()) });
		}

		if (Map.Num() == 0)
		{
			// An empty map allocates no values, so its layout is unobservable
			return TOptional<FString>();
		}

		const FTypedSetSchema& TypedSet = Map.GetTypedSet();

		if constexpr (std::is_same_v<AttributeType, FBoneTransformAnimationAttribute>)
		{
			// Bone transform maps pick their stride from their transform type, so any of the formats is a valid layout
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				const typename TBoundValueMap<AttributeType>::FConstructArgs Args(TypedSet, AttributeType::StaticStruct(), Map.GetAllocator(), TransformType);
				if (Map.GetAllocatedSize() == TBoundValueMap<AttributeType>::CalculateAllocationSize(Args, Map.Num()))
				{
					return TOptional<FString>();
				}
			}

			return FString::Format(TEXT("Map allocated {0} bytes for {1} values, which matches no bone transform format. It was likely allocated with the wrong value type."),
				{ Map.GetAllocatedSize(), Map.Num() });
		}
		else
		{
			const FBoundValueMap::FConstructArgs Args(TypedSet, AttributeType::StaticStruct(), Map.GetAllocator());
			const int32 ExpectedAllocatedSize = TBoundValueMap<AttributeType>::CalculateAllocationSize(Args, Map.Num());
			if (Map.GetAllocatedSize() != ExpectedAllocatedSize)
			{
				return FString::Format(TEXT("Map allocated {0} bytes for {1} values, expected {2}. It was likely allocated with the wrong value type."),
					{ Map.GetAllocatedSize(), Map.Num(), ExpectedAllocatedSize });
			}

			// GetValueWithGetter is virtual, so it reports the address the map's own layout produces
			// rather than the one the caller's value type implies
			if (Map.Num() >= 2)
			{
				const uint8* FirstValuePtr = nullptr;
				const uint8* SecondValuePtr = nullptr;
				Map.GetValueWithGetter(FAttributeSetIndex(0), [&FirstValuePtr](const UScriptStruct*, const uint8* ValuePtr) { FirstValuePtr = ValuePtr; });
				Map.GetValueWithGetter(FAttributeSetIndex(1), [&SecondValuePtr](const UScriptStruct*, const uint8* ValuePtr) { SecondValuePtr = ValuePtr; });

				const int64 ObservedStride = SecondValuePtr - FirstValuePtr;
				if (ObservedStride != sizeof(AttributeType))
				{
					return FString::Format(TEXT("Map stores values {0} bytes apart, expected {1}. It was likely allocated with the wrong value type."),
						{ ObservedStride, (int64)sizeof(AttributeType) });
				}
			}

			return TOptional<FString>();
		}
	}

	// Util struct to perform a transformer on an attribute of a particular value and to validate its result.
	// FTransformUnaryTests is for transformers taking a single input.
	// The same operation is performed on a bound value and unbound value.
	// When calling Run we assume there is a valid attribute defined in the bound maps for the test to use.
	// The SingleBuffer template argument determines whether the transformer only takes a single value bundle
	// as input (which only supports in-place operations) or whether the transformer can output to a second
	// bundle (which supports in-place and out-of-place operations)
	template <typename AttributeType, bool SingleBuffer>
	struct FTransformerUnaryTest
	{
		FName AttributeName;
		AttributeType Input;

		using ApplyTransformerFunctionType = std::conditional_t<SingleBuffer,
		TFunction<void(FValueBundleHeap& InputOutputValues)>,
		TFunction<void(const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)>>;

		ApplyTransformerFunctionType ApplyTransformer;
		TFunction<TOptional<FString>(TOptional<AttributeType> Result)> IsExpectedResult;

		// Controls how the input's bound value map is constructed (i.e. its storage format)
		TBoundMapFactory<AttributeType> MakeInputBoundMap = MakeDefaultBoundMapFactory<AttributeType>();

		// Whether to validate the unbound value path. The unbound path is format-agnostic (it always stores
		// full-precision values), so format-parameterized tests typically validate it only on a lossless reference format.
		bool bValidateUnbound = true;

		void Run(const FNamedSetSchema& NamedSet)
		{
			FValueBundleHeap InputValueBundle(NamedSet);

			// Setup bound attributes
			const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
			const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>();
			const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName);
			TBoundValueMap<AttributeType>* InputABoundValues = MakeInputBoundMap(InputValueBundle.GetBoundValueMaps(), MappingKey);

			if constexpr (std::is_same_v<AttributeType, FBoneTransformAnimationAttribute>)
			{
				InputABoundValues->FillWithIdentity(false);
			}

			InputABoundValues->SetValue(AttributeSetIndex, Input);

			// Setup unbound attributes
			InputValueBundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(AttributeName, Input);

			if constexpr (SingleBuffer)
			{
				ApplyTransformer(InputValueBundle);
				ValidateResult(NamedSet, "OutOfPlace", InputValueBundle);
			}
			else
			{
				// Transform input into output
				{
					FValueBundleHeap OutputValueBundle(NamedSet);
					ApplyTransformer(InputValueBundle, OutputValueBundle);
					ValidateResult(NamedSet, "OutOfPlace", OutputValueBundle);
				}

				// Transform input inplace
				{
					FValueBundleHeap InputCopyValueBundle(NamedSet);
					InputCopyValueBundle = InputValueBundle;
					ApplyTransformer(InputCopyValueBundle, InputCopyValueBundle);
					ValidateResult(NamedSet, "InplaceA", InputCopyValueBundle);
				}
			}
		};

		void ValidateResult(const FNamedSetSchema& NamedSet, FString ErrorPrefix, const FValueBundleHeap& Result)
		{
			// Validate bound attribute
			{
				TOptional<AttributeType> ResultAttribute;

				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
				if (const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>())
				{
					if (const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName))
					{
						if (const TBoundValueMap<AttributeType>* OutputBoundValues = Result.GetBoundValueMaps().Find<AttributeType>(MappingKey))
						{
							ResultAttribute = OutputBoundValues->GetValue(AttributeSetIndex);

							TOptional<FString> MaybeLayoutError = ValidateBoundMapLayout<AttributeType>(*OutputBoundValues);
							const FString LayoutErrorMessage = FString::Format(TEXT("{0} Bound layout: {1}"), { ErrorPrefix, MaybeLayoutError.IsSet() ? *MaybeLayoutError : FString() });
							CHECK_MESSAGE(LayoutErrorMessage, !MaybeLayoutError.IsSet());
						}
					}
				}

				TOptional<FString> MaybeError = IsExpectedResult(ResultAttribute);
				const FString ErrorMessage = FString::Format(TEXT("{0} Bound: {1}"), { ErrorPrefix, MaybeError.IsSet() ? *MaybeError : FString() });
				CHECK_MESSAGE(ErrorMessage, !MaybeError.IsSet());
			}

			if (bValidateUnbound)
			{
				TOptional<AttributeType> ResultAttribute;

				if (const TUnboundValueMap<AttributeType>* UnboundMap = Result.GetUnboundValueMaps().Find<AttributeType>())
				{
					if (const AttributeType* ResultValue = UnboundMap->Find(AttributeName))
					{
						ResultAttribute = *ResultValue;
					}
				}

				TOptional<FString> MaybeError = IsExpectedResult(ResultAttribute);
				const FString ErrorMessage = FString::Format(TEXT("{0} Unbound: {1}"), { ErrorPrefix, MaybeError.IsSet() ? *MaybeError : FString() });
				CHECK_MESSAGE(ErrorMessage, !MaybeError.IsSet());
			}
		}
	};

	enum class EInplaceTransformationSupport
	{
		Allow,
		Disallow,
	};

	// Util struct to perform a transformer on an attribute of a particular value and to validate its result.
	// FTransformBinaryTest is for transformers taking two inputs.
	// The same operation is performed on a bound value and unbound value.
	// When calling Run we assume there is a valid attribute defined in the bound maps for the test to use.
	// The InplaceSupport template argument determines whether the transformer allows for inplace operations.
	template <typename TransformerType, typename AttributeType, EInplaceTransformationSupport InplaceSupport>
	struct FTransformerBinaryTest
	{
		FName AttributeName;
		AttributeType InputA;
		AttributeType InputB;

		using ApplyTransformerFunctionType = TFunction<void(const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)>;
		ApplyTransformerFunctionType ApplyTransformer;

		TFunction<TOptional<FString>(TOptional<AttributeType> Result)> IsExpectedResult;

		// Controls how each input's bound value map is constructed (i.e. its storage format)
		TBoundMapFactory<AttributeType> MakeInputBoundMapA = MakeDefaultBoundMapFactory<AttributeType>();
		TBoundMapFactory<AttributeType> MakeInputBoundMapB = MakeDefaultBoundMapFactory<AttributeType>();

		// Whether to validate the unbound value path. The unbound path is format-agnostic (it always stores
		// full-precision values), so format-parameterized tests typically validate it only on a lossless reference format.
		bool bValidateUnbound = true;

		void Run(const FNamedSetSchema& NamedSet)
		{
			FValueBundleHeap InputAValueBundle(NamedSet);
			InputAValueBundle.SetValueSpace(FValueSpace(EValueSpaceType::Local));
			FValueBundleHeap InputBValueBundle(NamedSet);
			InputBValueBundle.SetValueSpace(FValueSpace(EValueSpaceType::Local));

			// Setup bound attributes
			const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
			const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>();
			const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName);
			TBoundValueMap<AttributeType>* InputABoundValues = MakeInputBoundMapA(InputAValueBundle.GetBoundValueMaps(), MappingKey);
			TBoundValueMap<AttributeType>* InputBBoundValues = MakeInputBoundMapB(InputBValueBundle.GetBoundValueMaps(), MappingKey);

			if constexpr (std::is_same_v<AttributeType, FBoneTransformAnimationAttribute>)
			{
				InputABoundValues->FillWithIdentity(false);
				InputBBoundValues->FillWithIdentity(false);
			}

			InputABoundValues->SetValue(AttributeSetIndex, InputA);
			InputBBoundValues->SetValue(AttributeSetIndex, InputB);

			// Setup unbound attributes
			InputAValueBundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(AttributeName, InputA);
			InputBValueBundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(AttributeName, InputB);

			// Transform inputs A and B into Output
			FValueBundleHeap OutputValueBundle(NamedSet);
			ApplyTransformer(InputAValueBundle, InputBValueBundle, OutputValueBundle);
			ValidateResult(NamedSet, "OutOfPlace", OutputValueBundle);

			if constexpr (InplaceSupport == EInplaceTransformationSupport::Allow)
			{
				// Transform inputs A and B inplace into A
				FValueBundleHeap InputACopyValueBundle(NamedSet);
				InputACopyValueBundle = InputAValueBundle;
				ApplyTransformer(InputACopyValueBundle, InputBValueBundle, InputACopyValueBundle);
				ValidateResult(NamedSet, "InplaceA", InputACopyValueBundle);

				// Transform inputs A and B inplace into B
				FValueBundleHeap InputBCopyValueBundle(NamedSet);
				InputBCopyValueBundle = InputBValueBundle;
				ApplyTransformer(InputAValueBundle, InputBCopyValueBundle, InputBCopyValueBundle);
				ValidateResult(NamedSet, "InplaceB", InputBCopyValueBundle);
			}
		};

		void ValidateResult(const FNamedSetSchema& NamedSet, FString ErrorPrefix, const FValueBundleHeap& Result)
		{
			// Validate bound attribute
			{
				TOptional<AttributeType> ResultAttribute;

				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
				if (const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>())
				{
					if (const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName))
					{
						if (const TBoundValueMap<AttributeType>* OutputBoundValues = Result.GetBoundValueMaps().Find<AttributeType>(MappingKey))
						{
							ResultAttribute = OutputBoundValues->GetValue(AttributeSetIndex);

							TOptional<FString> MaybeLayoutError = ValidateBoundMapLayout<AttributeType>(*OutputBoundValues);
							const FString LayoutErrorMessage = FString::Format(TEXT("{0} Bound layout: {1}"), { ErrorPrefix, MaybeLayoutError.IsSet() ? *MaybeLayoutError : FString() });
							CHECK_MESSAGE(LayoutErrorMessage, !MaybeLayoutError.IsSet());
						}
					}
				}

				TOptional<FString> MaybeError = IsExpectedResult(ResultAttribute);
				const FString ErrorMessage = FString::Format(TEXT("{0} Bound: {1}"), { ErrorPrefix, MaybeError.IsSet() ? *MaybeError : FString() });
				CHECK_MESSAGE(ErrorMessage, !MaybeError.IsSet());
			}

			if (bValidateUnbound)
			{
				TOptional<AttributeType> ResultAttribute;

				if (const TUnboundValueMap<AttributeType>* UnboundMap = Result.GetUnboundValueMaps().Find<AttributeType>())
				{
					if (const AttributeType* ResultValue = UnboundMap->Find(AttributeName))
					{
						ResultAttribute = *ResultValue;
					}
				}

				TOptional<FString> MaybeError = IsExpectedResult(ResultAttribute);
				const FString ErrorMessage = FString::Format(TEXT("{0} Unbound: {1}"), { ErrorPrefix, MaybeError.IsSet() ? *MaybeError : FString() });
				CHECK_MESSAGE(ErrorMessage, !MaybeError.IsSet());
			}
		}
	};

	// Specialization for FLayer
	template <typename AttributeType>
	struct FTransformerBinaryTest<Transformers::FLayer, AttributeType, EInplaceTransformationSupport::Allow>
	{
		FName AttributeName;
		float WeightB;
		TOptional<AttributeType> InputA;
		TOptional<AttributeType> InputB;
		TFunction<TOptional<FString>(TOptional<AttributeType> Result)> IsExpectedResult;

		// Controls how each input's bound value map is constructed (i.e. its storage format)
		TBoundMapFactory<AttributeType> MakeInputBoundMapA = MakeDefaultBoundMapFactory<AttributeType>();
		TBoundMapFactory<AttributeType> MakeInputBoundMapB = MakeDefaultBoundMapFactory<AttributeType>();

		// Whether to validate the unbound value path. The unbound path is format-agnostic (it always stores
		// full-precision values), so format-parameterized tests typically validate it only on a lossless reference format.
		bool bValidateUnbound = true;

		void Run(const FNamedSetSchema& NamedSetBase, const FNamedSetSchema& NamedSetLayer)
		{
			FValueBundleHeap InputAValueBundle(NamedSetBase);
			InputAValueBundle.SetValueSpace(FValueSpace(EValueSpaceType::Local));
			FValueBundleHeap InputBValueBundle(NamedSetLayer);
			InputBValueBundle.SetValueSpace(FValueSpace(EValueSpaceType::Local));

			// Setup bound attributes
			const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
			if (InputA.IsSet())
			{
				const FTypedSetSchema* TypedSet = NamedSetBase.FindTypedSet<AttributeType>();
				const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName);
				TBoundValueMap<AttributeType>* InputABoundValues = MakeInputBoundMapA(InputAValueBundle.GetBoundValueMaps(), MappingKey);
				InputABoundValues->FillWithIdentity(false);
				InputABoundValues->SetValue(AttributeSetIndex, *InputA);
			}
			if (InputB.IsSet())
			{
				const FTypedSetSchema* TypedSet = NamedSetLayer.FindTypedSet<AttributeType>();
				const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName);
				TBoundValueMap<AttributeType>* InputBBoundValues = MakeInputBoundMapB(InputBValueBundle.GetBoundValueMaps(), MappingKey);
				InputBBoundValues->FillWithIdentity(false);
				InputBBoundValues->SetValue(AttributeSetIndex, *InputB);
			}

			// Setup unbound attributes
			if (InputA.IsSet())
			{
				InputAValueBundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(AttributeName, *InputA);
			}
			if (InputB.IsSet())
			{
				InputBValueBundle.GetUnboundValueMaps().FindOrAdd<AttributeType>()->Add(AttributeName, *InputB);
			}

			const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();

			// Transform inputs A and B into Output
			FValueBundleHeap OutputValueBundle(NamedSetBase);
			Transformers::FLayer::Apply(TransformerMap, InputAValueBundle, InputBValueBundle, WeightB, OutputValueBundle);
			ValidateResult(NamedSetBase, "OutOfPlace", OutputValueBundle);

			// Transform inputs A and B inplace into A
			FValueBundleHeap InputACopyValueBundle(NamedSetBase);
			InputACopyValueBundle = InputAValueBundle;
			Transformers::FLayer::Apply(TransformerMap, InputACopyValueBundle, InputBValueBundle, WeightB, InputACopyValueBundle);
			ValidateResult(NamedSetBase, "InplaceA", InputACopyValueBundle);
		};

		void ValidateResult(const FNamedSetSchema& NamedSet, FString ErrorPrefix, const FValueBundleHeap& Result)
		{
			// Validate bound attribute
			{
				TOptional<AttributeType> ResultAttribute;

				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
				if (const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<AttributeType>())
				{
					if (const FAttributeSetIndex AttributeSetIndex = TypedSet->FindIndex(AttributeName))
					{
						if (const TBoundValueMap<AttributeType>* OutputBoundValues = Result.GetBoundValueMaps().Find<AttributeType>(MappingKey))
						{
							ResultAttribute = OutputBoundValues->GetValue(AttributeSetIndex);

							TOptional<FString> MaybeLayoutError = ValidateBoundMapLayout<AttributeType>(*OutputBoundValues);
							const FString LayoutErrorMessage = FString::Format(TEXT("{0} Bound layout: {1}"), { ErrorPrefix, MaybeLayoutError.IsSet() ? *MaybeLayoutError : FString() });
							CHECK_MESSAGE(LayoutErrorMessage, !MaybeLayoutError.IsSet());
						}
					}
				}

				TOptional<FString> MaybeError = IsExpectedResult(ResultAttribute);
				const FString ErrorMessage = FString::Format(TEXT("{0} Bound: {1}"), { ErrorPrefix, MaybeError.IsSet() ? *MaybeError : FString() });
				CHECK_MESSAGE(ErrorMessage, !MaybeError.IsSet());
			}

			// Validate unbound attribute
			if (bValidateUnbound)
			{
				TOptional<AttributeType> ResultAttribute;

				if (const TUnboundValueMap<AttributeType>* UnboundMap = Result.GetUnboundValueMaps().Find<AttributeType>())
				{
					if (const AttributeType* ResultValue = UnboundMap->Find(AttributeName))
					{
						ResultAttribute = *ResultValue;
					}
				}

				TOptional<FString> MaybeError = IsExpectedResult(ResultAttribute);
				const FString ErrorMessage = FString::Format(TEXT("{0} Unbound: {1}"), { ErrorPrefix, MaybeError.IsSet() ? *MaybeError : FString() });
				CHECK_MESSAGE(ErrorMessage, !MaybeError.IsSet());
			}
		}
	};
}
