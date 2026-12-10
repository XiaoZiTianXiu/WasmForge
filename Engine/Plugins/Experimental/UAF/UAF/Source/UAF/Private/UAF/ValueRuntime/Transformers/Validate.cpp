// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/Transformers/Validate.h"

#include "UAF/ValueRuntime/IteratorUtils.h"

namespace UE::UAF::Transformers
{
	FName FValidate::TransformerName = TEXT("UAF::Transformers::Validate");

	bool FValidate::Apply(const FValueTransformerMapPtr& TransformerMap, const FValueBundle& Collection, EValidateRotations ValidateRotations)
	{
		const FValueTransformerList* TransformerList = TransformerMap->Find(TransformerName);
		if (TransformerList == nullptr)
		{
			// No transformer implementations have been registered
			return true;
		}

		bool bIsValid = true;

// Our transformers return a value, unlike the raw storage type, which MSVC reports as an unsafe conversion
PRAGMA_DISABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

		// Set maps
		InnerJoinBy(
			FValueTransformerListWithBoundMapCollectionJoinOp(),
			[&bIsValid, ValidateRotations](FRawTransformerFunc Transformer, const FBoundValueMap* Map)
			{
				FTransformBoundValueMapFunc TypedTransformer = reinterpret_cast<FTransformBoundValueMapFunc>(Transformer);
				bIsValid &= (*TypedTransformer)(Map, ValidateRotations);
			},
			TransformerList->CreateBoundValueMapTransformerIterator(),
			Collection.GetBoundValueMaps().CreateConstIterator());

		// Name/value maps
		InnerJoinBy(
			FValueTransformerListWithUnboundMapCollectionJoinOp(),
			[&bIsValid, ValidateRotations](FRawTransformerFunc Transformer, const FUnboundValueMap* Map)
			{
				FTransformUnboundValueMapFunc TypedTransformer = reinterpret_cast<FTransformUnboundValueMapFunc>(Transformer);
				bIsValid &= (*TypedTransformer)(Map, ValidateRotations);
			},
			TransformerList->CreateUnboundValueMapTransformerIterator(),
			Collection.GetUnboundValueMaps().CreateConstIterator());

PRAGMA_ENABLE_CAST_FUNCTION_TYPE_MISMATCH_WARNINGS

		return bIsValid;
	}

#if UE_UAF_VALIDATE_MAPPED_VALUES
	namespace Private
	{
		// Each overload returns why the value is invalid, nullptr if it is valid
		// Bone transforms use the transform overload
		static const TCHAR* FindValueError(const FTransformAnimationAttribute& Attribute, EValidateRotations ValidateRotations)
		{
			if (Attribute.Value.ContainsNaN())
			{
				return TEXT("contains NaN");
			}

			if (ValidateRotations == EValidateRotations::MustBeNormalized && !Attribute.Value.IsRotationNormalized())
			{
				return TEXT("rotation is not normalized");
			}

			return nullptr;
		}

		static const TCHAR* FindValueError(const FFloatAnimationAttribute& Attribute, EValidateRotations ValidateRotations)
		{
			return FMath::IsNaN(Attribute.Value) ? TEXT("contains NaN") : nullptr;
		}

		static const TCHAR* FindValueError(const FVectorAnimationAttribute& Attribute, EValidateRotations ValidateRotations)
		{
			return Attribute.Value.ContainsNaN() ? TEXT("contains NaN") : nullptr;
		}

		static const TCHAR* FindValueError(const FQuaternionAnimationAttribute& Attribute, EValidateRotations ValidateRotations)
		{
			if (Attribute.Value.ContainsNaN())
			{
				return TEXT("contains NaN");
			}

			if (ValidateRotations == EValidateRotations::MustBeNormalized && !Attribute.Value.IsNormalized())
			{
				return TEXT("rotation is not normalized");
			}

			return nullptr;
		}

		// Transform strings show the rotation as a rotator, which hides its length, so append the raw quaternion
		static FString ValueToString(const FTransformAnimationAttribute& Attribute)
		{
			return Attribute.Value.ToString() + TEXT(" Quat:") + Attribute.Value.GetRotation().ToString();
		}

		static FString ValueToString(const FFloatAnimationAttribute& Attribute)
		{
			return FString::SanitizeFloat(Attribute.Value);
		}

		static FString ValueToString(const FVectorAnimationAttribute& Attribute)
		{
			return Attribute.Value.ToString();
		}

		static FString ValueToString(const FQuaternionAnimationAttribute& Attribute)
		{
			return Attribute.Value.ToString();
		}

		template <typename AttributeType>
		static void LogInvalidValue(FName AttributeName, const TCHAR* Error, const AttributeType& Value)
		{
			// Only the first invalid value of each map is logged, an invalid value usually spreads to many values
			UE_LOGF(LogAnimation, Warning, "%ls attribute (%ls) %ls with Value:[%ls]",
				*AttributeType::StaticStruct()->GetName(),
				*AttributeName.ToString(),
				Error,
				*ValueToString(Value));
		}

		// Don't inline this function to keep the stack usage down
		template <typename AttributeType>
		static FORCENOINLINE bool IsBoundValueMapValid(const FBoundValueMap* Map, EValidateRotations ValidateRotations)
		{
			const TBoundValueMap<AttributeType>* Values = CastChecked<AttributeType>(Map);

			const int32 NumValues = Values->Num();
			for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
			{
				const AttributeType Value = Values->GetValue(ValueIndex);
				if (const TCHAR* Error = FindValueError(Value, ValidateRotations))
				{
					LogInvalidValue(Values->GetTypedSet().GetName(ValueIndex), Error, Value);
					return false;
				}
			}

			return true;
		}

		// Don't inline this function to keep the stack usage down
		template <typename AttributeType>
		static FORCENOINLINE bool IsUnboundValueMapValid(const FUnboundValueMap* Map, EValidateRotations ValidateRotations)
		{
			const TUnboundValueMap<AttributeType>* Values = CastChecked<AttributeType>(Map);

			for (auto It = Values->CreateConstIterator(); It; ++It)
			{
				if (const TCHAR* Error = FindValueError(*It.GetValue(), ValidateRotations))
				{
					LogInvalidValue(It.GetName(), Error, *It.GetValue());
					return false;
				}
			}

			return true;
		}

		bool FValidate_BoneTransformAttribute::TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsBoundValueMapValid<FBoneTransformAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_BoneTransformAttribute::TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsUnboundValueMapValid<FBoneTransformAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_FloatAttribute::TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsBoundValueMapValid<FFloatAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_FloatAttribute::TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsUnboundValueMapValid<FFloatAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_TransformAttribute::TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsBoundValueMapValid<FTransformAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_TransformAttribute::TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsUnboundValueMapValid<FTransformAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_VectorAttribute::TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsBoundValueMapValid<FVectorAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_VectorAttribute::TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsUnboundValueMapValid<FVectorAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_QuaternionAttribute::TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsBoundValueMapValid<FQuaternionAnimationAttribute>(Map, ValidateRotations);
		}

		bool FValidate_QuaternionAttribute::TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations)
		{
			return IsUnboundValueMapValid<FQuaternionAnimationAttribute>(Map, ValidateRotations);
		}
	}
#endif
}
