// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Included by BoundValueMap.h

#include "UAF/Math/VQSTransform.h"
#include "UAF/Math/VQVTransform.h"
#include "UAF/ValueRuntime/BoneTransformType.h"

#define UE_API UAF_API

namespace UE::UAF
{
	// A template specialization for FBoneTransformAnimationAttribute
	// This allows us to have a custom memory format to only store what we need based on our format description
	// We support various underlying transform types with different properties
	template<>
	class TBoundValueMap<FBoneTransformAnimationAttribute> : public FBoundValueMap
	{
	public:
		// The type of values held in this map
		using ValueType = FBoneTransformAnimationAttribute;

		struct FConstructArgs : public FBoundValueMap::FDefaultConstructArgs
		{
			// The transform type our bone transforms should use
			EBoneTransformType TransformType = DEFAULT_BONE_TRANSFORM_TYPE;

			FConstructArgs(const FTypedSetSchema& InTypedSet, const UScriptStruct* InValueType, FReallocFun InReallocFun)
				: FBoundValueMap::FDefaultConstructArgs(InTypedSet, InValueType, InReallocFun)
			{
			}

			FConstructArgs(const FTypedSetSchema& InTypedSet, const UScriptStruct* InValueType, FReallocFun InReallocFun, EBoneTransformType InTransformType)
				: FBoundValueMap::FDefaultConstructArgs(InTypedSet, InValueType, InReallocFun)
				, TransformType(InTransformType)
			{
			}
		};

		// Returns the transform type used internally
		EBoneTransformType GetTransformType() const { return TransformType; }

		// Converts the transforms within to the specified format and returns a copy in the new format
		TBoundValueMap<FBoneTransformAnimationAttribute>* ConvertTo(EBoneTransformType TransformType, FReallocFun ReallocFun) const;

		// Returns a copy of this map using the specified allocator
		[[nodiscard]] virtual FBoundValueMap* Duplicate(FReallocFun InReallocFun) const override;

		// Initializes every value to the specified one
		void FillWithValue(const FBoneTransformAnimationAttribute& Value);

		// Initializes every value to its identity, optionally additive
		virtual void FillWithIdentity(bool bIsAdditive) override;

		// Copies the content of this map into another
		// Both must have matching typed sets and value types
		virtual void CopyTo(FBoundValueMap& Other) const override;

		// Returns a pointer to the contiguous values held within
		template<class T>
		[[nodiscard]] T* GetData();

		// Returns a pointer to the contiguous values held within
		template<class T>
		[[nodiscard]] const T* GetData() const;

		// Returns a pointer to the contiguous values held within
		[[nodiscard]] uint8* GetRawData();

		// Returns a pointer to the contiguous values held within
		[[nodiscard]] const uint8* GetRawData() const;

		// Returns the total size required for an instance of a map of this type
		template<class ConstructArgsType>
		[[nodiscard]] static int32 CalculateAllocationSize(const ConstructArgsType& Args, int32 NumValues);

		// Typed equivalent for FBoundValueMap::SetValue
		void SetValue(FAttributeSetIndex Index, const FBoneTransformAnimationAttribute& Value);

		// Typed equivalent for FBoundValueMap::GetValue
		[[nodiscard]] FBoneTransformAnimationAttribute GetValue(FAttributeSetIndex Index) const;

		// Sets a value at the specified index using a value setter function
		// The value setter (and/or caller) is responsible for validating the value type
		virtual void SetValueWithSetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter) override;

		// Gets a value at the specified index using a value getter function
		// The value getter (and/or caller) is responsible for validating the value type
		virtual void GetValueWithGetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, const uint8* ValuePtr)>& ValueGetter) const override;

	protected:
		// We align our values to 16 bytes
		static constexpr uint32 DEFAULT_VALUE_ALIGNMENT = 16;

		static_assert(alignof(TVQSTransform<float>) == DEFAULT_VALUE_ALIGNMENT, "Transform type must be 16-byte aligned.");
		static_assert(alignof(TVQSTransform<double>) == DEFAULT_VALUE_ALIGNMENT, "Transform type must be 16-byte aligned.");
		static_assert(alignof(TVQVTransform<float>) == DEFAULT_VALUE_ALIGNMENT, "Transform type must be 16-byte aligned.");
		static_assert(alignof(TVQVTransform<double>) == DEFAULT_VALUE_ALIGNMENT, "Transform type must be 16-byte aligned.");

		using FTransformGetterFun = FBoneTransformAnimationAttribute(*)(const TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms, FAttributeSetIndex Index);
		using FTransformSetterFun = void(*)(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms, FAttributeSetIndex Index, const FBoneTransformAnimationAttribute& Transform);
		using FFillTransformsWithValueFun = void(*)(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms, const FBoneTransformAnimationAttribute& Transform);
		using FCopyAssignTransformsFun = void(*)(const TBoundValueMap<FBoneTransformAnimationAttribute>& SrcValues, TBoundValueMap<FBoneTransformAnimationAttribute>& DstValues);

		// Constructs a map
		TBoundValueMap(const FConstructArgs& Args, int32 AllocatedSize);
		TBoundValueMap(const FDefaultConstructArgs& Args, int32 AllocatedSize);

		// Destroys the map and frees its memory
		virtual ~TBoundValueMap() override;

		virtual void SetValueImpl(FAttributeSetIndex Index, const void* ValuePtr) override;
		virtual void GetValueImpl(FAttributeSetIndex Index, void* OutValuePtr) const override;

		// Function pointers to get/set functions that coerce from/to FTransform
		FTransformGetterFun GetterFun = nullptr;
		FTransformSetterFun SetterFun = nullptr;

		// The transform type used internally
		EBoneTransformType TransformType = DEFAULT_BONE_TRANSFORM_TYPE;

		UE_API static const FTransformGetterFun TransformGetterFunMap[NUM_BONE_TRANSFORM_TYPES];										// Indexed by EBoneTransformType
		UE_API static const FTransformSetterFun TransformSetterFunMap[NUM_BONE_TRANSFORM_TYPES];										// Indexed by EBoneTransformType
		UE_API static const FFillTransformsWithValueFun FillTransformsWithValueFunMap[NUM_BONE_TRANSFORM_TYPES];						// Indexed by EBoneTransformType
		UE_API static const FCopyAssignTransformsFun CopyAssignTransformsFunMap[NUM_BONE_TRANSFORM_TYPES][NUM_BONE_TRANSFORM_TYPES];	// Indexed by source/destination EBoneTransformType

		template<class ValueType, class ConstructArgsType>
		friend TBoundValueMap<ValueType>* MakeBoundValueMap(const ConstructArgsType& Args);
	};

	//////////////////////////////////////////////////////////////////////////
	// Implementation

	inline TBoundValueMap<FBoneTransformAnimationAttribute>::TBoundValueMap(const FConstructArgs& Args, int32 InAllocatedSize)
		: FBoundValueMap(Args, InAllocatedSize)
		, TransformType(Args.TransformType)
	{
		const int32 NumAttributes = Args.TypedSet.Num();

		check(InAllocatedSize == TBoundValueMap<FBoneTransformAnimationAttribute>::CalculateAllocationSize(Args, NumAttributes));

		if (NumAttributes != 0)
		{
			checkf((uint32)TransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));

			GetterFun = TransformGetterFunMap[(uint8)TransformType];
			SetterFun = TransformSetterFunMap[(uint8)TransformType];

			ValuesPtr = Align(reinterpret_cast<uint8*>(this) + sizeof(TBoundValueMap<FBoneTransformAnimationAttribute>), DEFAULT_VALUE_ALIGNMENT);
			NumValues = NumAttributes;

			// Bone transforms are not default constructed, the caller is responsible for initializing the buffer
		}
	}

	inline TBoundValueMap<FBoneTransformAnimationAttribute>::TBoundValueMap(const FDefaultConstructArgs& Args, int32 InAllocatedSize)
		: FBoundValueMap(Args, InAllocatedSize)
		, TransformType(DEFAULT_BONE_TRANSFORM_TYPE)
	{
		// Default construction args will support uniform scaling with float64
		const int32 NumAttributes = Args.TypedSet.Num();

		check(InAllocatedSize == TBoundValueMap<FBoneTransformAnimationAttribute>::CalculateAllocationSize(Args, NumAttributes));

		if (NumAttributes != 0)
		{
			checkf((uint32)TransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));

			GetterFun = TransformGetterFunMap[(uint8)TransformType];
			SetterFun = TransformSetterFunMap[(uint8)TransformType];

			ValuesPtr = Align(reinterpret_cast<uint8*>(this) + sizeof(TBoundValueMap<FBoneTransformAnimationAttribute>), DEFAULT_VALUE_ALIGNMENT);
			NumValues = NumAttributes;

			// Bone transforms are not default constructed, the caller is responsible for initializing the buffer
		}
	}

	inline TBoundValueMap<FBoneTransformAnimationAttribute>::~TBoundValueMap()
	{
		if (ValuesPtr != nullptr)
		{
			// Bone transforms have a trivial destructor
			ValuesPtr = nullptr;
			NumValues = 0;
		}
	}

	inline TBoundValueMap<FBoneTransformAnimationAttribute>* TBoundValueMap<FBoneTransformAnimationAttribute>::ConvertTo(EBoneTransformType InTransformType, FReallocFun InReallocFun) const
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* Copy = MakeBoundValueMap<FBoneTransformAnimationAttribute>(FConstructArgs(*TypedSet, ValueTypeStruct, InReallocFun, InTransformType));

		if (NumValues != 0)
		{
			const uint32 SrcTransformType = (uint32)TransformType;
			const uint32 DstTransformType = (uint32)InTransformType;
			checkf(SrcTransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));
			checkf(DstTransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));

			const FCopyAssignTransformsFun ImplFun = CopyAssignTransformsFunMap[SrcTransformType][DstTransformType];
			(*ImplFun)(*this, *Copy);
		}

		return Copy;
	}

	inline FBoundValueMap* TBoundValueMap<FBoneTransformAnimationAttribute>::Duplicate(FReallocFun InReallocFun) const
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* Copy = MakeBoundValueMap<FBoneTransformAnimationAttribute>(FConstructArgs(*TypedSet, ValueTypeStruct, InReallocFun, TransformType));
		CopyTo(*Copy);
		return Copy;
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::FillWithValue(const FBoneTransformAnimationAttribute& Value)
	{
		if (NumValues != 0)
		{
			checkf((uint32)TransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));

			const FFillTransformsWithValueFun ImplFun = FillTransformsWithValueFunMap[(uint8)TransformType];
			(*ImplFun)(*this, Value);
		}
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::FillWithIdentity(bool bInIsAdditive)
	{
		FBoneTransformAnimationAttribute Identity{};

		// Transforms have a special additive identity
		if (bInIsAdditive)
		{
			Identity = FBoneTransformAnimationAttribute{ FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector) };
		}
		else
		{
			Identity = FBoneTransformAnimationAttribute{ FTransform::Identity };
		}

		FillWithValue(Identity);
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::CopyTo(FBoundValueMap& Other) const
	{
		checkf(TypedSet == &Other.GetTypedSet() && ValueTypeStruct == Other.GetValueType(), TEXT("Typed set and value type must match to allow copying."));
		check(Other.Num() == Num());	// If the typed sets match, their sizes does too

		if (NumValues != 0)
		{
			TBoundValueMap<FBoneTransformAnimationAttribute>& Copy = reinterpret_cast<TBoundValueMap<FBoneTransformAnimationAttribute>&>(Other);
			checkf(TransformType == Copy.GetTransformType(), TEXT("Bone transform types must match to allow copying."));

			checkf((uint32)TransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected format value."));

			const FCopyAssignTransformsFun ImplFun = CopyAssignTransformsFunMap[(uint8)TransformType][(uint8)TransformType];
			(*ImplFun)(*this, Copy);
		}
	}

	inline FBoneTransformAnimationAttribute TBoundValueMap<FBoneTransformAnimationAttribute>::GetValue(FAttributeSetIndex Index) const
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues); // & for one branch
		return (*GetterFun)(*this, Index);
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::SetValue(FAttributeSetIndex Index, const FBoneTransformAnimationAttribute& Transform)
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues); // & for one branch
		(*SetterFun)(*this, Index, Transform);
	}

	template<class T>
	inline T* TBoundValueMap<FBoneTransformAnimationAttribute>::GetData()
	{
		checkf(GetBoneTransformType<T>() == TransformType, TEXT("Attempting to cast to the incorrect bone transform type."));
		return reinterpret_cast<T*>(ValuesPtr);
	}

	template<class T>
	inline const T* TBoundValueMap<FBoneTransformAnimationAttribute>::GetData() const
	{
		checkf(GetBoneTransformType<T>() == TransformType, TEXT("Attempting to cast to the incorrect bone transform type."));
		return reinterpret_cast<const T*>(ValuesPtr);
	}

	inline uint8* TBoundValueMap<FBoneTransformAnimationAttribute>::GetRawData()
	{
		return ValuesPtr;
	}

	inline const uint8* TBoundValueMap<FBoneTransformAnimationAttribute>::GetRawData() const
	{
		return ValuesPtr;
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::SetValueWithSetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter)
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues); // & for one branch

		FBoneTransformAnimationAttribute TempValue;
		ValueSetter(ValueTypeStruct, reinterpret_cast<uint8*>(&TempValue));
		SetValue(Index, TempValue);
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::GetValueWithGetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, const uint8* ValuePtr)>& ValueGetter) const
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues); // & for one branch

		const FBoneTransformAnimationAttribute Value = GetValue(Index);
		ValueGetter(ValueTypeStruct, reinterpret_cast<const uint8*>(&Value));
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::SetValueImpl(FAttributeSetIndex Index, const void* ValuePtr)
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues); // & for one branch

		const FBoneTransformAnimationAttribute* Value = reinterpret_cast<const FBoneTransformAnimationAttribute*>(ValuePtr);
		SetValue(Index, *Value);
	}

	inline void TBoundValueMap<FBoneTransformAnimationAttribute>::GetValueImpl(FAttributeSetIndex Index, void* OutValuePtr) const
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues); // & for one branch

		FBoneTransformAnimationAttribute* OutValue = reinterpret_cast<FBoneTransformAnimationAttribute*>(OutValuePtr);
		*OutValue = GetValue(Index);
	}

	template<class ConstructArgsType>
	inline int32 TBoundValueMap<FBoneTransformAnimationAttribute>::CalculateAllocationSize(const ConstructArgsType& Args, int32 NumValues)
	{
		// Default construction args will support uniform scaling with float64
		EBoneTransformType TransformType = DEFAULT_BONE_TRANSFORM_TYPE;

		if constexpr (std::is_same_v<ConstructArgsType, FConstructArgs>)
		{
			TransformType = Args.TransformType;
		}

		constexpr uint32 TransformSizes[NUM_BONE_TRANSFORM_TYPES] = { sizeof(FVQSTransformf), sizeof(FVQSTransformd), sizeof(FVQVTransformf), sizeof(FVQVTransformd) };	// Indexed by EBoneTransformType
		checkf((uint32)TransformType < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));
		const uint32 TransformSize = TransformSizes[(uint8)TransformType];

		return Align(sizeof(TBoundValueMap<FBoneTransformAnimationAttribute>), DEFAULT_VALUE_ALIGNMENT) + (TransformSize * NumValues);
	}
}

#undef UE_API
