// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/NotNull.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/NonNullPointer.h"
#include "StructUtils/PropertyBag.h"
#include "Param/ParamType.h"
#include "BindableValue/UAFPropertyBinding.h"

#include "UAFBindableTypes.generated.h"

struct FUAFAssetInstance;
struct FAnimNextParamType;

namespace UE::UAF::Editor
{
	class FBindableValueCustomization;
}

/**
 * Base struct for all strongly-typed bindable value wrappers.
 *
 * Each concrete subclass (FBindableBool, FBindableFloat, etc.) co-locates a constant
 * fallback value with an optional runtime Binding. Call HasBinding() to check whether
 * a binding is set.
 *
 * To read the resolved value at runtime, call GetValue(Instance):
 *   - If Instance is null or no binding is set, returns ConstantValue (the fallback).
 *   - Otherwise resolves the binding against the given FUAFAssetInstance, falling back
 *     to ConstantValue on failure.
 */
USTRUCT(MinimalAPI, meta=(PythonType))
struct FBindableValueBase
{
	GENERATED_BODY()

	bool HasBinding() const { return Binding.IsValid(); }

	const FUAFPropertyBinding* GetBinding() const
	{
		return Binding.GetPtr();
	}

	void SetBinding(const FUAFPropertyBinding& InBinding)
	{
		if (FUAFPropertyBinding* ExistingBinding = Binding.GetMutablePtr())
		{
			// Overwrite existing binding
			*ExistingBinding = InBinding;
		}
		else
		{
			Binding.InitializeAs(InBinding);
		}
	}

	void SetBinding(FUAFPropertyBinding&& InBinding)
	{
		if (FUAFPropertyBinding* ExistingBinding = Binding.GetMutablePtr())
		{
			// Overwrite existing binding
			*ExistingBinding = MoveTemp(InBinding);
		}
		else
		{
			Binding.InitializeAs(MoveTemp(InBinding));
		}
	}

	void ClearBinding()
	{
		Binding.Reset();
	}

	// Retrieve bindable value underlying type from its UStruct, and instanced FBindableValueBase for any enum/struct/object variants
	static UAF_API FAnimNextParamType GetBindableValueType(const UScriptStruct* InBindableStruct, const FBindableValueBase* InBindableInstance);

	static UAF_API FAnimNextParamType GetBindableValueType(const TInstancedStruct<FBindableValueBase>& InBindable);

#if WITH_EDITORONLY_DATA
	// The bindable that holds a value of InType, or null when no bindable can, such as for strings, sets and maps.
	// This is the inverse of GetBindableValueType.
	static UAF_API UScriptStruct* GetBindableStructForType(const FAnimNextParamType& InType);
#endif

#if WITH_EDITOR
	// A bindable that holds InType, with no binding.
	// Its constant is InPinDefaultValue, the text of a RigVM pin default, or InType's default when that text is empty or does not import.
	// Empty when GetBindableStructForType has no bindable for InType.
	[[nodiscard]] static UAF_API TInstancedStruct<FBindableValueBase> MakeBindableForType(const FAnimNextParamType& InType, const FString& InPinDefaultValue = FString());
#endif

	/**
	 * Serialize(FArchive&) reads the legacy binary binding, which older data stores before the tagged properties.
	 * ImportTextItem also reads the legacy __Binding=(...) text field.
	 * Each concrete subclass must declare its own TStructOpsTypeTraits (UE does not inherit traits).
	 */
	UAF_API bool Serialize(FArchive& Ar);
	UAF_API bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags,
		UObject* Parent, FOutputDevice* ErrorText);

protected:
	friend class UE::UAF::Editor::FBindableValueCustomization;

	/** Shared text import helper for the concrete subclasses. InStruct is the concrete type of this bindable. */
	bool ImportBindableText(TNonNullPtr<const UScriptStruct> InStruct, const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);

	/** Optional binding. Empty = no binding; set = GetValue() resolves from the binding source at runtime. */
	UPROPERTY(EditAnywhere, Category = "Binding", meta = (Hidden))
	TInstancedStruct<FUAFPropertyBinding> Binding;
};

namespace UE::UAF::Private
{
	// The ConstantValue property of the concrete bindable TBindable, found on first use.
	// It holds a value of the bindable's own type for every bindable but FBindableStruct and FBindableContainer.
	template<typename TBindable>
	const FProperty* GetConstantValueProperty()
	{
		static const FProperty* Property = TBindable::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(TBindable, ConstantValue));
		return Property;
	}

	// The ConstantValue property of InBindableStruct when GetValue returns that property's type, otherwise null.
	// Those are the bool, number, name, vector, quat and transform bindables.
	const FProperty* FindSimpleValueProperty(const UScriptStruct* InBindableStruct);

	// Resolves InBindable into OutMemory, which holds a value of InValueProperty's type, as its GetValue would.
	// InValueProperty must be what FindSimpleValueProperty returns for InBindable's struct.
	void ResolveSimpleValueToMem(const FBindableValueBase& InBindable, TNotNull<const FProperty*> InValueProperty, void* OutMemory, FUAFAssetInstance* InInstance);
}

/**
 * Declares ImportTextItem on a concrete FBindableXxx type.
 * Also grants friend access to UE::UAF::Private::GetConstantValueProperty (uses GET_MEMBER_NAME_CHECKED on ConstantValue).
 * Place inside the struct body. Implementation is provided by IMPLEMENT_BINDABLE_TEXT_SERIALIZATION in the .cpp.
 * FBindableStruct is the exception: it defines ImportTextItem by hand to convert legacy variable reference text.
 */
#define DECLARE_BINDABLE_TEXT_SERIALIZATION(StructType) \
	template<typename TBindable> \
	friend const FProperty* UE::UAF::Private::GetConstantValueProperty(); \
	bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, \
		UObject* Parent, FOutputDevice* ErrorText);

/* Only compiled in editor runtime at the moment, in case we need it for save/runtime serialization this should be removed */
#ifndef WITH_SERIALIZE_FROM_MISMATCHED_TAG
#define WITH_SERIALIZE_FROM_MISMATCHED_TAG WITH_EDITOR
#endif //  WITH_SERIALIZE_FROM_MISMATCHED_TAG

#if WITH_SERIALIZE_FROM_MISMATCHED_TAG
	#define DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG() \
	bool SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot);
#else
	#define DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()
#endif // WITH_SERIALIZE_FROM_MISMATCHED_TAG
	
/**
 * Declares TStructOpsTypeTraits for a concrete FBindableXxx type.
 * UE does not inherit traits from base structs, so each subclass must declare its own.
 * Extra traits may follow the struct name, e.g. DECLARE_BINDABLE_STRUCT_OPS(FBindableContainer, WithPostSerialize = true).
 */
#define DECLARE_BINDABLE_STRUCT_OPS(StructType, ...) \
	template<> \
	struct TStructOpsTypeTraits<StructType> : public TStructOpsTypeTraitsBase2<StructType> \
	{ \
		enum \
		{ \
			WithSerializer = true, \
			WithImportTextItem = true, \
			WithStructuredSerializeFromMismatchedTag = WITH_SERIALIZE_FROM_MISMATCHED_TAG, \
			__VA_ARGS__ \
		}; \
	};

template<>
struct TStructOpsTypeTraits<FBindableValueBase> : public TStructOpsTypeTraitsBase2<FBindableValueBase>
{
	enum
	{
		WithSerializer = true,
		WithImportTextItem = true,
	};
};

//------------------------------------------------------------------------------
// FBindableBool
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableBool : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableBool)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableBool() = default;
	FBindableBool(bool InValue) : ConstantValue(InValue) {}

	/** Resolve the binding against Instance (may be null), falling back to ConstantValue. */
	UAF_API bool GetValue(FUAFAssetInstance* Instance) const;

	bool GetConstantValue() const { return ConstantValue; }
	void SetConstantValue(bool InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	bool ConstantValue = false;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableBool)

//------------------------------------------------------------------------------
// FBindableFloat
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableFloat : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableFloat)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableFloat() = default;
	FBindableFloat(float InValue) : ConstantValue(InValue) {}

	UAF_API float GetValue(FUAFAssetInstance* Instance) const;

	float GetConstantValue() const { return ConstantValue; }
	void  SetConstantValue(float InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	float ConstantValue = 0.f;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableFloat)

//------------------------------------------------------------------------------
// FBindableDouble
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableDouble : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableDouble)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableDouble() = default;
	FBindableDouble(double InValue) : ConstantValue(InValue) {}

	UAF_API double GetValue(FUAFAssetInstance* Instance) const;

	double GetConstantValue() const { return ConstantValue; }
	void   SetConstantValue(double InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	double ConstantValue = 0.0;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableDouble)

//------------------------------------------------------------------------------
// FBindableInt32
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableInt32 : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableInt32)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableInt32() = default;
	FBindableInt32(int32 InValue) : ConstantValue(InValue) {}

	UAF_API int32 GetValue(FUAFAssetInstance* Instance) const;

	int32 GetConstantValue() const { return ConstantValue; }
	void  SetConstantValue(int32 InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	int32 ConstantValue = 0;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableInt32)

//------------------------------------------------------------------------------
// FBindableInt64
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableInt64 : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableInt64)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableInt64() = default;
	FBindableInt64(int64 InValue) : ConstantValue(InValue) {}

	UAF_API int64 GetValue(FUAFAssetInstance* Instance) const;

	int64 GetConstantValue() const { return ConstantValue; }
	void  SetConstantValue(int64 InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	int64 ConstantValue = 0;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableInt64)

//------------------------------------------------------------------------------
// FBindableByte
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableByte : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableByte)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableByte() = default;
	FBindableByte(uint8 InValue) : ConstantValue(InValue) {}

	UAF_API uint8 GetValue(FUAFAssetInstance* Instance) const;

	uint8 GetConstantValue() const { return ConstantValue; }
	void  SetConstantValue(uint8 InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	uint8 ConstantValue = 0;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableByte)

//------------------------------------------------------------------------------
// FBindableName
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableName : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableName)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableName() = default;
	FBindableName(FName InValue) : ConstantValue(InValue) {}

	UAF_API FName GetValue(FUAFAssetInstance* Instance) const;

	const FName& GetConstantValue() const { return ConstantValue; }
	void         SetConstantValue(const FName& InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	FName ConstantValue;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableName)

//------------------------------------------------------------------------------
// FBindableVector
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableVector : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableVector)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableVector() = default;
	FBindableVector(const FVector& InValue) : ConstantValue(InValue) {}

	UAF_API FVector GetValue(FUAFAssetInstance* Instance) const;

	const FVector& GetConstantValue() const { return ConstantValue; }
	void           SetConstantValue(const FVector& InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	FVector ConstantValue = FVector::ZeroVector;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableVector)

//------------------------------------------------------------------------------
// FBindableQuat
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableQuat : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableQuat)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableQuat() = default;
	FBindableQuat(const FQuat& InValue) : ConstantValue(InValue) {}

	UAF_API FQuat GetValue(FUAFAssetInstance* Instance) const;

	const FQuat& GetConstantValue() const { return ConstantValue; }
	void         SetConstantValue(const FQuat& InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	FQuat ConstantValue = FQuat::Identity;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableQuat)

//------------------------------------------------------------------------------
// FBindableTransform
//------------------------------------------------------------------------------

USTRUCT(BlueprintType, MinimalAPI)
struct FBindableTransform : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableTransform)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableTransform() = default;
	FBindableTransform(const FTransform& InValue) : ConstantValue(InValue) {}

	UAF_API FTransform GetValue(FUAFAssetInstance* Instance) const;

	const FTransform& GetConstantValue() const { return ConstantValue; }
	void              SetConstantValue(const FTransform& InValue) { ConstantValue = InValue; }

private:
	UPROPERTY(EditAnywhere, Category = "Value")
	FTransform ConstantValue = FTransform::Identity;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableTransform)

//------------------------------------------------------------------------------
// FBindableEnum
//------------------------------------------------------------------------------

/**
 * Bindable enum value. Stores the raw int32 fallback alongside the UEnum class so that
 * the editor binding picker can filter compatible enum variables.
 *
 * The declaring node data type should initialize EnumClass and ConstantValue in its
 * default constructor, e.g.:
 *   LoopMode.SetConstantValue((int32)EAnimAssetLoopMode::Auto);
 *   LoopMode.EnumClass = StaticEnum<EAnimAssetLoopMode>();
 *
 * Enums whose underlying type exceeds 32 bits are not supported; a runtime ensure
 * will fire if such an enum is bound.
 */
USTRUCT(BlueprintType, MinimalAPI)
struct FBindableEnum : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableEnum)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableEnum() = default;
	explicit FBindableEnum(UEnum* InEnumClass) : EnumClass(InEnumClass) {}

	/** Constructs with EnumClass and ConstantValue both derived from the enum value. */
	template<typename T> requires (bool(TIsUEnumClass<T>::Value))
	explicit FBindableEnum(T InValue)
		: EnumClass(StaticEnum<T>())
		, ConstantValue(static_cast<int32>(InValue))
	{
		static_assert(sizeof(T) <= sizeof(int32),
			"FBindableEnum only supports enums with underlying types up to 32 bits.");
	}

	UAF_API int32 GetValue(FUAFAssetInstance* Instance) const;

	/** Type-safe getter — T must be a UENUM. */
	template<typename T> requires (bool(TIsUEnumClass<T>::Value))
	T GetValue(FUAFAssetInstance* Instance) const
	{
		static_assert(sizeof(T) <= sizeof(int32),
			"FBindableEnum only supports enums with underlying types up to 32 bits.");
		return static_cast<T>(GetValue(Instance));
	}

	int32 GetConstantValue() const { return ConstantValue; }
	void  SetConstantValue(int32 InValue) { ConstantValue = InValue; }

	/** Type-safe constant value getter — T must be a UENUM. */
	template<typename T> requires (bool(TIsUEnumClass<T>::Value))
	T GetConstantValue() const
	{
		static_assert(sizeof(T) <= sizeof(int32),
			"FBindableEnum only supports enums with underlying types up to 32 bits.");
		return static_cast<T>(ConstantValue);
	}

	/** Type-safe constant value setter — T must be a UENUM. */
	template<typename T> requires (bool(TIsUEnumClass<T>::Value))
	void SetConstantValue(T InValue)
	{
		static_assert(sizeof(T) <= sizeof(int32),
			"FBindableEnum only supports enums with underlying types up to 32 bits.");
		ConstantValue = static_cast<int32>(InValue);
	}

	UEnum* GetEnumClass() const { return EnumClass; }

	// Sets the enum filter. Resets ConstantValue when switching between two different enum types
	bool SetEnumClass(UEnum* InEnumClass)
	{
		const bool bResetConstant = InEnumClass != nullptr && EnumClass != nullptr && EnumClass != InEnumClass;
		const bool bChanged = GetEnumClass() != InEnumClass;
		EnumClass = InEnumClass;
		if (bResetConstant)
		{
			ConstantValue = 0;
		}

		return bChanged;
	}

private:

	/** Enum class for variable-picker filtering. Set by the declaring node's constructor. */
	UPROPERTY(EditAnywhere, Category = "Value")
	TObjectPtr<UEnum> EnumClass = nullptr;
	
	UPROPERTY(EditAnywhere, Category = "Value")
	int32 ConstantValue = 0;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableEnum)

//------------------------------------------------------------------------------
// FBindableStruct
//------------------------------------------------------------------------------

/**
 * Bindable struct value.
 *
 * Call GetValue<T>(Instance, OutValue) to resolve the binding into caller-provided storage:
 *   - No binding (or null Instance): copies ConstantValue into OutValue, or resets OutValue to its default value if ConstantValue is empty.
 *   - Variable binding: reads the named variable from Instance into OutValue.
 *   - SubProperty binding: reads the leaf sub-property from a struct variable into OutValue.
 *   - Function binding: calls the function with the binding's arguments and copies its return value into OutValue.
 * A binding that fails falls back the same way as having no binding.
 *
 * T must be a USTRUCT.
 * A source or constant of a struct derived from T is read as its T part.
 * A source of an unrelated struct type falls back to ConstantValue, and fires an ensure when it is a sub-property leaf.
 * A ConstantValue of an unrelated struct type fires an ensure and leaves OutValue unchanged.
 *
 * Type restriction: for a single property, set StructClass in the declaring node's constructor.
 * For a TArray<FBindableStruct> (whose elements are default-constructed), restrict the element type
 * with the property meta tag meta=(BindableStructType="/Script/Module.StructName") instead.
 */
USTRUCT(BlueprintType, MinimalAPI)
struct FBindableStruct : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableStruct)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableStruct() = default;
	explicit FBindableStruct(UScriptStruct* InStructClass) : StructClass(InStructClass) {}

	/** Constructs with StructClass and ConstantValue both derived from T. */
	template<typename T>
	explicit FBindableStruct(const T& InValue)
		: StructClass(TBaseStructure<T>::Get())
		, ConstantValue(FInstancedStruct::Make(InValue))
	{
	}

	/**
	 * Resolves the binding into OutValue, falling back to ConstantValue on failure.
	 * T must be a USTRUCT, and ConstantValue must be T or derived from T.
	 */
	template<typename T>
	void GetValue(FUAFAssetInstance* Instance, T& OutValue) const
	{
		GetValueToMem(Instance, TBaseStructure<T>::Get(), &OutValue);
	}

	/**
	 * Resolves the binding into OutValue without the ConstantValue fallback.
	 * Returns false when there is no binding, Instance is null or the binding does not resolve. OutValue is then unspecified.
	 */
	template<typename T>
	bool TryGetBoundValue(FUAFAssetInstance* Instance, T& OutValue) const
	{
		return TryGetBoundValueToMem(Instance, TBaseStructure<T>::Get(), &OutValue);
	}

	/** Non-templated resolve for callers that only know the struct type at runtime; also called by GetValue<T>. */
	UAF_API void GetValueToMem(FUAFAssetInstance* Instance, const UScriptStruct* ExpectedStruct, void* OutMem) const;

	/** Non-templated TryGetBoundValue; also called by GetValueToMem. */
	UAF_API bool TryGetBoundValueToMem(FUAFAssetInstance* Instance, const UScriptStruct* ExpectedStruct, void* OutMem) const;

	const FInstancedStruct& GetConstantValue() const { return ConstantValue; }
	void SetConstantValue(const FInstancedStruct& InValue) { ConstantValue = InValue; }
	void SetConstantValue(FInstancedStruct&& InValue) { ConstantValue = MoveTemp(InValue); }

	UScriptStruct* GetStructClass() const { return StructClass; }

	/** The struct of the value: StructClass, or the constant's struct when StructClass is unset. */
	const UScriptStruct* GetValueStruct() const
	{
		return StructClass != nullptr ? StructClass.Get() : ConstantValue.GetScriptStruct();
	}

	// Sets the type filter; returns whether anything changed. Reinitializes ConstantValue for new non-compatible types
	bool SetStructClass(UScriptStruct* InStructClass)
	{
		const bool bReinitConstant = InStructClass != nullptr && (!ConstantValue.IsValid() || !ConstantValue.GetScriptStruct()->IsChildOf(InStructClass));
		const bool bChanged = GetStructClass() != InStructClass || bReinitConstant;

		StructClass = InStructClass;
		if (bReinitConstant)
		{
			ConstantValue.InitializeAs(InStructClass);
		}

		return bChanged;
	}

private:
	/** Struct class for variable-picker filtering and the constant's type. Set in the declaring node's constructor; SetStructClass resets ConstantValue on an incompatible type change. */
	UPROPERTY(EditAnywhere, Category = "Value")
	TObjectPtr<UScriptStruct> StructClass = nullptr;

	UPROPERTY(EditAnywhere, Category = "Value")
	FInstancedStruct ConstantValue;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableStruct)

//------------------------------------------------------------------------------
// FBindableObject
//------------------------------------------------------------------------------

/**
 * Bindable UObject reference. Stores a hard TObjectPtr<UObject> constant alongside
 * an optional ObjectClass filter for the editor variable picker.
 *
 * The declaring node data type should set ObjectClass in its constructor to restrict
 * which object variables are shown in the picker.
 *
 * For a TArray<FBindableObject> (whose elements are default-constructed), restrict the element type
 * with the property meta tag meta=(BindableObjectType="/Script/Module.ClassName") instead; subclasses
 * of the named class are permitted (IsChildOf semantics).
 */
USTRUCT(BlueprintType, MinimalAPI)
struct FBindableObject : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableObject)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableObject() = default;
	explicit FBindableObject(UObject* InValue) : ConstantValue(InValue) {}
	explicit FBindableObject(UClass* InObjectClass) : ObjectClass(InObjectClass) {}
	FBindableObject(UObject* InValue, UClass* InObjectClass)
		: ObjectClass(InObjectClass)
		, ConstantValue(InValue)
	{
	}

	UAF_API UObject* GetValue(FUAFAssetInstance* Instance) const;

	template<class T> requires(std::is_base_of_v<UObject, std::decay_t<T>>)
	T* GetValue(FUAFAssetInstance* Instance) const
	{
		checkf(ObjectClass == nullptr || ObjectClass->IsChildOf(T::StaticClass()), TEXT("Attempting to cast to incompatible object type."));
		return static_cast<T*>(GetValue(Instance));
	}

	UObject* GetConstantValue() const { return ConstantValue; }
	void     SetConstantValue(UObject* InValue) { ConstantValue = InValue; }

	UClass* GetObjectClass() const { return ObjectClass; }

	// Sets the class filter; returns whether anything changed. Drops a ConstantValue that's no longer compatible with the new class.
	bool SetObjectClass(UClass* InClass)
	{
		const bool bClearConstant = InClass != nullptr && ConstantValue != nullptr && !ConstantValue->IsA(InClass);
		const bool bChanged = GetObjectClass() != InClass || bClearConstant;
		ObjectClass = InClass;
		if (bClearConstant)
		{
			ConstantValue = nullptr;
		}
		
		return bChanged;
	}

private:
	/** Class filter for variable-picker. Set by the declaring node's constructor. */
	UPROPERTY(EditAnywhere, Category = "Value")
	TObjectPtr<UClass> ObjectClass = nullptr;

	UPROPERTY(EditAnywhere, Category = "Value")
	TObjectPtr<UObject> ConstantValue = nullptr;
};

DECLARE_BINDABLE_STRUCT_OPS(FBindableObject)

//------------------------------------------------------------------------------
// FBindableContainer
//------------------------------------------------------------------------------

/**
 * Bindable container value (currently arrays) of any element type, including structs holding object
 * pointers. The declaring node fixes the type in its constructor, e.g.
 *     FBindableContainer Databases = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();
 * The whole container binds to one source: a variable, a compatible struct sub-property, or a function
 * returning the container. The constant lives in a single-property bag, which provides construction,
 * GC reporting of nested object references, serialization and details editing for the element type.
 */
USTRUCT(BlueprintType, MinimalAPI)
struct FBindableContainer : public FBindableValueBase
{
	GENERATED_BODY()
	DECLARE_BINDABLE_TEXT_SERIALIZATION(FBindableContainer)
	DECLARE_BINDABLE_SERIALIZE_FROM_MISMATCHED_TAG()

	FBindableContainer() = default;

	// InType must be a container type (e.g. an array)
	UAF_API explicit FBindableContainer(const FAnimNextParamType& InType);

	template<typename ContainerType>
	static FBindableContainer Make()
	{
		return FBindableContainer(FAnimNextParamType::GetType<ContainerType>());
	}

	// The type declared in code wins over loaded data: saved values convert into it (WithSerializer / WithPostSerialize)
	UAF_API bool Serialize(FArchive& Ar);
	UAF_API void PostSerialize(const FArchive& Ar);

	// The declared container type; invalid when default-constructed
	UAF_API FAnimNextParamType GetValueType() const;

	// Redeclares the type, converting the constant or resetting it if it can't convert. Returns whether the type changed.
	UAF_API bool SetDeclaredType(const FAnimNextParamType& InType);

	// Property describing a value of GetValueType() (the constant's bag property), null when untyped or non-recoverable serialize type mismatches
	UAF_API const FProperty* GetValueProperty() const;

	// Whether the value can be read as InType (TArray<UUAFSystem*> reads into TArray<UObject*>)
	UAF_API bool IsReadCompatibleType(const FAnimNextParamType& InType) const;

	// Whether InType can be written as the constant (TArray<UObject*> can't be written to TArray<UUAFSystem*>)
	UAF_API bool IsWriteCompatibleType(const FAnimNextParamType& InType) const;

	// Writes the bound value, or the constant when unbound or resolution fails, into OutMem
	UAF_API void GetValueToMem(FUAFAssetInstance* Instance, void* OutMem) const;

	// Resolved value as ValueType (e.g. TArray<FMyStruct>); a default ValueType when the types don't match
	template<typename ValueType>
	ValueType GetValue(FUAFAssetInstance* Instance) const
	{
		ValueType Out{};
		if (ensureMsgf(IsReadCompatibleType(FAnimNextParamType::GetType<ValueType>()), TEXT("FBindableContainer: requested type %s, container holds %s"),
			*FAnimNextParamType::GetType<ValueType>().ToString(), *GetValueType().ToString()))
		{
			GetValueToMem(Instance, &Out);
		}
		return Out;
	}

	// Constant value viewed as ValueType, or nullptr when the types don't match
	template<typename ValueType>
	const ValueType* GetConstantValuePtr() const
	{
		return IsReadCompatibleType(FAnimNextParamType::GetType<ValueType>()) ? static_cast<const ValueType*>(GetConstantValueMemory()) : nullptr;
	}

	template<typename ValueType>
	void SetConstantValue(const ValueType& InValue)
	{
		if (ensureMsgf(IsWriteCompatibleType(FAnimNextParamType::GetType<ValueType>()), TEXT("FBindableContainer: cannot set %s, container holds %s"),
			*FAnimNextParamType::GetType<ValueType>().ToString(), *GetValueType().ToString()))
		{
			*static_cast<ValueType*>(GetMutableConstantValueMemory()) = InValue;
		}
	}

	UAF_API const void* GetConstantValueMemory() const;
	UAF_API void* GetMutableConstantValueMemory();

private:
	// Sets the container's type without touching the constant. Used during serialize / text import.
	void SetValueType(const FAnimNextParamType& InType);

	// Replaces the constant with an empty value of the container's type (no bag when untyped)
	void ResetConstantValue();

	// Rebuilds the constant as a value of the container's type, converting the stored value into it. Resets on failure.
	bool TryConvertConstantValue();

	// The declared type while loading: remembered in Serialize, restored and cleared in PostSerialize
	FAnimNextParamType TypeBeforeLoad;

	UPROPERTY()
	EPropertyBagContainerType ContainerType = EPropertyBagContainerType::None;

	UPROPERTY()
	EPropertyBagPropertyType ValueType = EPropertyBagPropertyType::None;

	UPROPERTY()
	TObjectPtr<const UObject> ValueTypeObject = nullptr;

	// Holds exactly one property of the declared type.
	// Its text import ignores the bag's layout struct and reads the values into a bag of the imported type.
	UPROPERTY(EditAnywhere, Category = "Value")
	FInstancedPropertyBag ConstantValue;
};

// WithPostSerialize reconciles a loaded bag with the declared type
DECLARE_BINDABLE_STRUCT_OPS(FBindableContainer, WithPostSerialize = true)
