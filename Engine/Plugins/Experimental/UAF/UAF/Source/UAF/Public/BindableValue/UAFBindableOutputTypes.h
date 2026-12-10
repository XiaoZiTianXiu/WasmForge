// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFOutputPropertyBinding.h"
#include "Serialization/StructuredArchive.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFBindableOutputTypes.generated.h"

struct FUAFAssetInstance;

// Node output destination. Unlike FBindableValueBase, there is no constant value.
// Reflected optional storage supplies binary/text serialization, deep copy,
// equality/delta serialization and GC without a hidden non-UPROPERTY allocation.
USTRUCT(MinimalAPI)
struct FBindableOutputBase
{
	GENERATED_BODY()

	bool HasBinding() const
	{
		return Binding.IsValid();
	}

	const FUAFOutputPropertyBinding* GetBinding() const
	{
		return Binding.GetPtr<FUAFOutputPropertyBinding>();
	}

	void SetBinding(const FUAFOutputPropertyBinding& InBinding)
	{
		Binding.InitializeAs<FUAFOutputPropertyBinding>(InBinding);
	}

	void ClearBinding()
	{
		Binding.Reset();
	}

	static UAF_API FAnimNextParamType GetBindableOutputType(const UScriptStruct* InStruct, const FBindableOutputBase* InValue);

	// Sets the enum, struct or object class declared by an InStruct wrapper. Other wrappers have no class to set.
	static UAF_API void SetBindableOutputTypeObject(const UScriptStruct* InStruct, FBindableOutputBase& InValue, const UObject* InTypeObject);

	// Sets InBinding and takes the wrapper's class from its destination.
	// Returns false and leaves InValue unchanged if the destination doesn't resolve.
	static UAF_API bool SetResolvedBinding(const UScriptStruct* InStruct, FBindableOutputBase& InValue, const FUAFOutputPropertyBinding& InBinding);

protected:
	template<typename T>
	bool WriteValue(FUAFAssetInstance* InInstance, const FAnimNextParamType& InType, const T& InValue) const
	{
		return SetValueInternal(InInstance, InType, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InValue), sizeof(T))) == EPropertyBagResult::Success;
	}

private:
	UAF_API EPropertyBagResult SetValueInternal(FUAFAssetInstance* InInstance, const FAnimNextParamType& InType, TConstArrayView<uint8> InValue) const;

	UPROPERTY()
	TInstancedStruct<FUAFOutputPropertyBinding> Binding;
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputBool : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const bool& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<bool>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputFloat : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const float& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<float>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputDouble : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const double& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<double>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputInt32 : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const int32& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<int32>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputInt64 : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const int64& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<int64>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputByte : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const uint8& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<uint8>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputName : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const FName& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<FName>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputVector : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const FVector& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<FVector>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputQuat : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const FQuat& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<FQuat>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputTransform : public FBindableOutputBase
{
	GENERATED_BODY()

	bool SetValue(FUAFAssetInstance* InInstance, const FTransform& InValue) const
	{
		return WriteValue(InInstance, FAnimNextParamType::GetType<FTransform>(), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputEnum : public FBindableOutputBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Binding")
	TObjectPtr<UEnum> EnumClass;

	// Fails when the destination's underlying integer type can't hold InValue.
	bool SetValue(FUAFAssetInstance* InInstance, int64 InValue) const
	{
		if (!EnumClass)
		{
			return false;
		}
		return WriteValue(InInstance, FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, EnumClass), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputObject : public FBindableOutputBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Binding")
	TObjectPtr<UClass> ObjectClass;

	bool SetValue(FUAFAssetInstance* InInstance, UObject* InValue) const
	{
		const UClass* Class = ObjectClass ? ObjectClass.Get() : UObject::StaticClass();
		if (InValue && !InValue->IsA(Class))
		{
			return false;
		}
		return WriteValue(InInstance, FAnimNextParamType(EPropertyBagPropertyType::Object, EPropertyBagContainerType::None, Class), InValue);
	}
};

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableOutputStruct : public FBindableOutputBase
{
	GENERATED_BODY()

	FBindableOutputStruct() = default;
	explicit FBindableOutputStruct(UScriptStruct* InStruct)
		: StructClass(InStruct)
	{
	}

	UPROPERTY(EditAnywhere, Category = "Binding")
	TObjectPtr<UScriptStruct> StructClass;

	template<typename T>
	bool SetValue(FUAFAssetInstance* InInstance, const T& InValue) const
	{
		const FAnimNextParamType Type(EPropertyBagPropertyType::Struct, EPropertyBagContainerType::None, TBaseStructure<T>::Get());
		if (StructClass && Type.GetValueTypeObject() != StructClass)
		{
			return false;
		}
		return WriteValue(InInstance, Type, InValue);
	}

	// Converts a raw FAnimNextVariableReference into a binding, so properties retyped to this struct keep their data.
	UAF_API bool SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot);
	UAF_API bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
};

template<>
struct TStructOpsTypeTraits<FBindableOutputStruct> : TStructOpsTypeTraitsBase2<FBindableOutputStruct>
{
	enum
	{
		WithStructuredSerializeFromMismatchedTag = true,
		WithImportTextItem = true,
	};
};
