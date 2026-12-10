// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFVariableTypeConversion.h"

#include "Param/ParamType.h"
#include "StructUtils/StructUtils.h"
#include "UObject/EnumProperty.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::Private
{

// Utility functions for type conversion, adapted from UE::StructUtils::Private in PropertyBag.cpp

bool CanCastTo(const UStruct* From, const UStruct* To)
{
	return From != nullptr && To != nullptr && From->IsChildOf(To);
}

EPropertyBagResult GetPropertyAsInt64(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, int64& OutValue)
{
	TValueOrError<int64, void> Result = UE::StructUtils::GetPropertyValueAsInt64(InProperty, Address);
	if (Result.HasValue())
	{
		OutValue = Result.GetValue();
		return EPropertyBagResult::Success;
	}
	return EPropertyBagResult::TypeMismatch;
}

EPropertyBagResult GetPropertyAsUInt64(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, uint64& OutValue)
{
	TValueOrError<uint64, void> Result = UE::StructUtils::GetPropertyValueAsUInt64(InProperty, Address);
	if (Result.HasValue())
	{
		OutValue = Result.GetValue();
		return EPropertyBagResult::Success;
	}
	return EPropertyBagResult::TypeMismatch;
}

EPropertyBagResult GetPropertyAsDouble(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, double& OutValue)
{
	TValueOrError<double, void> Result = UE::StructUtils::GetPropertyValueAsDouble(InProperty, Address);
	if (Result.HasValue())
	{
		OutValue = Result.GetValue();
		return EPropertyBagResult::Success;
	}
	return EPropertyBagResult::TypeMismatch;
}

// Generic property getter. Used for FName, FString, FText. 
template<typename T, typename PropT>
EPropertyBagResult GetPropertyValue(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, T& OutValue)
{
	check(Address != nullptr);
	check(InProperty != nullptr);

	if (!InProperty->IsA<PropT>())
	{
		return EPropertyBagResult::TypeMismatch;
	}

	const PropT* Property = CastFieldChecked<PropT>(InProperty);
	OutValue = Property->GetPropertyValue(Address);

	return EPropertyBagResult::Success;
}

EPropertyBagResult GetPropertyValueAsEnum(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UEnum* RequestedEnum, uint8& OutValue)
{
	check(Address != nullptr);
	check(InProperty != nullptr);

	if (InValueType != EPropertyBagPropertyType::Enum)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty))
	{
		const FNumericProperty* UnderlyingProperty = EnumProperty->GetUnderlyingProperty();
		check(UnderlyingProperty);

		if (RequestedEnum != EnumProperty->GetEnum())
		{
			return EPropertyBagResult::TypeMismatch;
		}

		OutValue = static_cast<uint8>(UnderlyingProperty->GetUnsignedIntPropertyValue(Address));
		return EPropertyBagResult::Success;
	}
	else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(InProperty))
	{
		if (RequestedEnum != ByteProperty->Enum)
		{
			return EPropertyBagResult::TypeMismatch;
		}
		OutValue = ByteProperty->GetPropertyValue(Address);
		return EPropertyBagResult::Success;
	}
	else
	{
		return EPropertyBagResult::TypeMismatch;
	}
}

EPropertyBagResult GetPropertyValueAsStruct(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UScriptStruct* RequestedStruct, uint8* OutValue)
{
	check(Address != nullptr);
	check(InProperty != nullptr);

	if (InValueType != EPropertyBagPropertyType::Struct)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	const FStructProperty* StructProperty = CastFieldChecked<FStructProperty>(InProperty);
	check(StructProperty->Struct);
	check(RequestedStruct);

	if (CanCastTo(StructProperty->Struct, RequestedStruct) == false)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	// We dont use the property here to avoid copying more than we need if we are 'casting' from derived to base
	RequestedStruct->CopyScriptStruct(OutValue, Address, 1);

	return EPropertyBagResult::Success;
}

EPropertyBagResult GetPropertyValueAsObject(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UClass* RequestedClass, UObject*& OutValue)
{
	check(Address != nullptr);
	check(InProperty != nullptr);

	if (InValueType != EPropertyBagPropertyType::Object
		&& InValueType != EPropertyBagPropertyType::SoftObject
		&& InValueType != EPropertyBagPropertyType::Class
		&& InValueType != EPropertyBagPropertyType::SoftClass)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	const FObjectPropertyBase* ObjectProperty = CastFieldChecked<FObjectPropertyBase>(InProperty);
	check(ObjectProperty->PropertyClass);

	if (RequestedClass != nullptr && CanCastTo(ObjectProperty->PropertyClass, RequestedClass) == false)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	OutValue = ObjectProperty->GetObjectPropertyValue(Address);

	return EPropertyBagResult::Success;
}

// Soft values are stored as FSoftObjectPtr and only upcast within the same kind.
EPropertyBagResult GetPropertyValueAsSoftObject(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, EPropertyBagPropertyType InRequestedType, const UClass* RequestedClass, FSoftObjectPtr& OutValue)
{
	check(Address != nullptr);
	check(InProperty != nullptr);

	if (InValueType != InRequestedType)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	const FSoftObjectProperty* SoftObjectProperty = CastFieldChecked<FSoftObjectProperty>(InProperty);
	const FSoftClassProperty* SoftClassProperty = CastField<FSoftClassProperty>(InProperty);
	const UClass* SourceClass = SoftClassProperty ? SoftClassProperty->MetaClass.Get() : SoftObjectProperty->PropertyClass.Get();
	if (RequestedClass != nullptr && CanCastTo(SourceClass, RequestedClass) == false)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	OutValue = SoftObjectProperty->GetPropertyValue(Address);

	return EPropertyBagResult::Success;
}

EPropertyBagResult GetValueBool(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, bool& OutValue)
{
	int64 ReturnValue = 0;
	const EPropertyBagResult Result = GetPropertyAsInt64(InProperty, InValueType, Address, ReturnValue);
	if (Result == EPropertyBagResult::Success)
	{
		OutValue = ReturnValue != 0;
	}
	return Result;
}

EPropertyBagResult GetValueByte(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, uint8& OutValue)
{
	uint64 ReturnValue = 0;
	const EPropertyBagResult Result = GetPropertyAsUInt64(InProperty, InValueType, Address, ReturnValue);
	if (Result == EPropertyBagResult::Success)
	{
		OutValue = static_cast<uint8>(ReturnValue);
	}
	return Result;
}

EPropertyBagResult GetValueInt32(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, int32& OutValue)
{
	int64 ReturnValue = 0;
	const EPropertyBagResult Result = GetPropertyAsInt64(InProperty, InValueType, Address, ReturnValue);
	if (Result == EPropertyBagResult::Success)
	{
		OutValue = static_cast<int32>(ReturnValue);
	}
	return Result;
}

EPropertyBagResult GetValueUInt32(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, uint32& OutValue)
{
	uint64 ReturnValue = 0;
	const EPropertyBagResult Result = GetPropertyAsUInt64(InProperty, InValueType, Address, ReturnValue);
	if (Result == EPropertyBagResult::Success)
	{
		OutValue = static_cast<uint32>(ReturnValue);
	}
	return Result;
}

EPropertyBagResult GetValueInt64(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, int64& OutValue)
{
	return GetPropertyAsInt64(InProperty, InValueType, Address, OutValue);
}

EPropertyBagResult GetValueUInt64(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, uint64& OutValue)
{
	return GetPropertyAsUInt64(InProperty, InValueType, Address, OutValue);
}

EPropertyBagResult GetValueFloat(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, float& OutValue)
{
	double ReturnValue = 0;
	const EPropertyBagResult Result = GetPropertyAsDouble(InProperty, InValueType, Address, ReturnValue);
	if (Result == EPropertyBagResult::Success)
	{
		OutValue = static_cast<float>(ReturnValue);
	}
	return Result;
}

EPropertyBagResult GetValueDouble(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, double& OutValue)
{
	return GetPropertyAsDouble(InProperty, InValueType, Address, OutValue);
}

EPropertyBagResult GetValueName(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, FName& OutValue)
{
	return GetPropertyValue<FName, FNameProperty>(InProperty, InValueType, Address, OutValue);
}

EPropertyBagResult GetValueString(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, FString& OutValue)
{
	return GetPropertyValue<FString, FStrProperty>(InProperty, InValueType, Address, OutValue);
}

EPropertyBagResult GetValueText(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, FText& OutValue)
{
	return GetPropertyValue<FText, FTextProperty>(InProperty, InValueType, Address, OutValue);
}

EPropertyBagResult GetValueEnum(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UEnum* RequestedEnum, uint8& OutValue)
{
	return GetPropertyValueAsEnum(InProperty, InValueType, Address, RequestedEnum, OutValue);
}

EPropertyBagResult GetValueStruct(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UScriptStruct* RequestedStruct, uint8* OutValue)
{
	return GetPropertyValueAsStruct(InProperty, InValueType, Address, RequestedStruct, OutValue);
}

EPropertyBagResult GetValueObject(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UClass* RequestedClass, UObject*& OutValue)
{
	return GetPropertyValueAsObject(InProperty, InValueType, Address, RequestedClass, OutValue);
}

EPropertyBagResult GetValueClass(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const UClass* RequestedClass, UClass*& OutValue)
{
	UObject* ReturnValue = nullptr;
	const EPropertyBagResult Result = GetPropertyValueAsObject(InProperty, InValueType, Address, nullptr, ReturnValue);
	if (Result != EPropertyBagResult::Success)
	{
		return Result;
	}
	UClass* Class = Cast<UClass>(ReturnValue);
	if (Class == nullptr && ReturnValue != nullptr)
	{
		return EPropertyBagResult::TypeMismatch;
	}
	if (Class != nullptr && CanCastTo(Class, RequestedClass) == false)
	{
		return EPropertyBagResult::TypeMismatch;
	}
	OutValue = Class;
	return Result;
}

EPropertyBagResult GetValueSoftObject(const FProperty* InProperty, EPropertyBagPropertyType InValueType, const void* Address, const FAnimNextParamType& InDestType, FSoftObjectPtr& OutValue)
{
	return GetPropertyValueAsSoftObject(InProperty, InValueType, Address, InDestType.GetValueType(), Cast<UClass>(InDestType.GetValueTypeObject()), OutValue);
}

EPropertyBagResult GetVariableFromMismatchedValueType(const FProperty* InProperty, const FAnimNextParamType& InSrcType, const FAnimNextParamType& InDestType, const uint8* InAddress, uint8* OutResult)
{
	check(InSrcType != InDestType);	// Function assumes that types are mismatched

	if (!InSrcType.IsValid() || !InDestType.IsValid())
	{
		return EPropertyBagResult::TypeMismatch;
	}

	switch (InDestType.GetValueType())
	{
	case EPropertyBagPropertyType::Bool:
		return GetValueBool(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<bool*>(OutResult));
	case EPropertyBagPropertyType::Byte:
		return GetValueByte(InProperty, InSrcType.GetValueType(), InAddress, *OutResult);
	case EPropertyBagPropertyType::Int32:
		return GetValueInt32(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<int32*>(OutResult));
	case EPropertyBagPropertyType::Int64:
		return GetValueInt64(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<int64*>(OutResult));
	case EPropertyBagPropertyType::Float:
		return GetValueFloat(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<float*>(OutResult));
	case EPropertyBagPropertyType::Double:
		return GetValueDouble(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<double*>(OutResult));
	case EPropertyBagPropertyType::Name:
		return GetValueName(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<FName*>(OutResult));
	case EPropertyBagPropertyType::String:
		return GetValueString(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<FString*>(OutResult));
	case EPropertyBagPropertyType::Text:
		return GetValueText(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<FText*>(OutResult));
	case EPropertyBagPropertyType::Enum:
		return GetValueEnum(InProperty, InSrcType.GetValueType(), InAddress, CastChecked<UEnum>(InDestType.GetValueTypeObject()), *OutResult);
	case EPropertyBagPropertyType::Struct:
		return GetValueStruct(InProperty, InSrcType.GetValueType(), InAddress, CastChecked<UScriptStruct>(InDestType.GetValueTypeObject()), OutResult);
	case EPropertyBagPropertyType::Object:
		return GetValueObject(InProperty, InSrcType.GetValueType(), InAddress, CastChecked<UClass>(InDestType.GetValueTypeObject()), *reinterpret_cast<UObject**>(OutResult));
	case EPropertyBagPropertyType::SoftObject:
		return GetValueSoftObject(InProperty, InSrcType.GetValueType(), InAddress, InDestType, *reinterpret_cast<FSoftObjectPtr*>(OutResult));
	case EPropertyBagPropertyType::Class:
		return GetValueClass(InProperty, InSrcType.GetValueType(), InAddress, CastChecked<UClass>(InDestType.GetValueTypeObject()), *reinterpret_cast<UClass**>(OutResult));
	case EPropertyBagPropertyType::SoftClass:
		return GetValueSoftObject(InProperty, InSrcType.GetValueType(), InAddress, InDestType, *reinterpret_cast<FSoftObjectPtr*>(OutResult));
	case EPropertyBagPropertyType::UInt32:
		return GetValueUInt32(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<uint32*>(OutResult));
	case EPropertyBagPropertyType::UInt64:
		return GetValueUInt64(InProperty, InSrcType.GetValueType(), InAddress, *reinterpret_cast<uint64*>(OutResult));
	default:
		return EPropertyBagResult::TypeMismatch;
	}
}

// Property describing a value of InType, from the property bag generated for that single-property layout.
// UPropertyBag::GetOrCreateFromDescs finds an existing bag by layout hash, creating it on first use.
const FProperty* FindOrCreateProperty(const FAnimNextParamType& InType)
{
	static const FName ValueName(TEXT("Value"));
	const UPropertyBag* Bag = UPropertyBag::GetOrCreateFromDescs({ FPropertyBagPropertyDesc(ValueName, InType.GetContainerType(), InType.GetValueType(), InType.GetValueTypeObject()) });
	const FPropertyBagPropertyDesc* Desc = Bag ? Bag->FindPropertyDescByName(ValueName) : nullptr;
	return Desc ? Desc->CachedProperty : nullptr;
}

EPropertyBagResult GetVariableFromMismatchedArrayType(const FProperty* InProperty, const FAnimNextParamType& InSrcType, const FAnimNextParamType& InDestType, const uint8* InAddress, uint8* OutResult, const FProperty* InDestProperty)
{
	if(!InSrcType.IsValid() || !InDestType.IsValid())
	{
		return EPropertyBagResult::TypeMismatch;
	}

	const FArrayProperty* ArrayProperty = CastFieldChecked<FArrayProperty>(InProperty);
	const FProperty* ElementProperty = ArrayProperty->Inner;
	FAnimNextParamType SrcValueType(InSrcType.GetValueType(), FAnimNextParamType::EContainerType::None, InSrcType.GetValueTypeObject());
	FAnimNextParamType DestValueType(InDestType.GetValueType(), FAnimNextParamType::EContainerType::None, InDestType.GetValueTypeObject());
	check(SrcValueType != DestValueType);	// Function assumes that types are mismatched

	const TScriptArray<FHeapAllocator>* SrcArray = reinterpret_cast<const TScriptArray<FHeapAllocator>*>(InAddress);

	const int32 NumElements = SrcArray->Num();
	const size_t SrcValueTypeSize = InSrcType.GetValueTypeSize();
	const size_t DestValueTypeSize = InDestType.GetValueTypeSize();

	// Resize dest array through FScriptArrayHelper wrapping the property so we correctly call ctors & dtors.
	// The caller's property is only used if it describes exactly InDestType: a different inner of the same size
	// would construct and destroy the elements as the wrong type.
	const FArrayProperty* DestArrayProperty = CastField<FArrayProperty>(InDestProperty);
	if (!DestArrayProperty || FAnimNextParamType::FromProperty(DestArrayProperty) != InDestType)
	{
		// Caller did not provide a matching destination property: build one from the type (slower, cached by the engine per type)
		DestArrayProperty = CastField<FArrayProperty>(FindOrCreateProperty(InDestType));
		if (DestArrayProperty == nullptr)
		{
			return EPropertyBagResult::TypeMismatch;
		}
	}
	// Convert into a temporary so a failed element leaves the destination untouched
	FScriptArray Converted;
	FScriptArrayHelper ConvertedHelper(DestArrayProperty, &Converted);
	ConvertedHelper.Resize(NumElements);

	// Perform per-element conversion
	bool bSucceeded = true;
	const uint8* SrcElement = static_cast<const uint8*>(SrcArray->GetData());
	uint8* DestElement = static_cast<uint8*>(Converted.GetData());
	for (int32 Index = 0; Index < NumElements && bSucceeded; ++Index)
	{
		bSucceeded = (GetVariableFromMismatchedValueType(ElementProperty, SrcValueType, DestValueType, SrcElement, DestElement) == EPropertyBagResult::Success);
		SrcElement += SrcValueTypeSize;
		DestElement += DestValueTypeSize;
	}

	if (bSucceeded)
	{
		DestArrayProperty->CopyCompleteValue(OutResult, &Converted);
	}
	ConvertedHelper.EmptyValues();
	return bSucceeded ? EPropertyBagResult::Success : EPropertyBagResult::TypeMismatch;
}

EPropertyBagResult GetVariableFromMismatchedType(const FProperty* InProperty, const FAnimNextParamType& InSrcType, const FAnimNextParamType& InDestType, const uint8* InAddress, uint8* OutResult, const FProperty* InDestProperty)
{
	switch (InSrcType.GetContainerType())
	{
	case EPropertyBagContainerType::None:
		if (InDestType.GetContainerType() == EPropertyBagContainerType::None)
		{
			return GetVariableFromMismatchedValueType(InProperty, InSrcType, InDestType, InAddress, OutResult);
		}
		return EPropertyBagResult::TypeMismatch;
	case EPropertyBagContainerType::Array:
		if (InDestType.GetContainerType() == EPropertyBagContainerType::Array)
		{
			return GetVariableFromMismatchedArrayType(InProperty, InSrcType, InDestType, InAddress, OutResult, InDestProperty);
		}
		return EPropertyBagResult::TypeMismatch;
	default:
		return EPropertyBagResult::TypeMismatch;
	}
}

bool CopyPropertyValueCoerced(const FProperty* InSrcProperty, const void* InSrcAddress, const FProperty* InDestProperty, void* OutDestAddress)
{
	// FProperty::SameType treats a bitfield bool like a native one, but the copy assumes both sides share one bit layout
	const FBoolProperty* SrcBool = CastField<FBoolProperty>(InSrcProperty);
	const FBoolProperty* DestBool = CastField<FBoolProperty>(InDestProperty);
	const bool bHasBitfieldBool = (SrcBool && !SrcBool->IsNativeBool()) || (DestBool && !DestBool->IsNativeBool());

	// Do default property copy. Neither side is a bitfield bool & the types match. 
	if (!bHasBitfieldBool && InSrcProperty->SameType(InDestProperty))
	{
		InDestProperty->CopyCompleteValue(OutDestAddress, InSrcAddress);
		return true;
	}

	// Conversion needed.
	{
		// Types a variable can hold convert through the variable path: numbers, bool, enums (as source), arrays, and struct / object upcasts
		const FAnimNextParamType SrcType = FAnimNextParamType::FromProperty(InSrcProperty);
		const FAnimNextParamType DestType = FAnimNextParamType::FromProperty(InDestProperty);
		if (!bHasBitfieldBool && SrcType.IsValid() && DestType.IsValid() && SrcType != DestType)
		{
			return GetVariableFromMismatchedType(InSrcProperty, SrcType, DestType, static_cast<const uint8*>(InSrcAddress),
				static_cast<uint8*>(OutDestAddress), InDestProperty) == EPropertyBagResult::Success;
		}

		// As in the variable path, an enum destination only takes its own enum.
		if (DestType.GetValueType() == EPropertyBagPropertyType::Enum && SrcType != DestType)
		{
			return false;
		}

		// Floating point destinations read the source as double
		const FNumericProperty* DestNumeric = CastField<FNumericProperty>(InDestProperty);
		if (DestNumeric && DestNumeric->IsFloatingPoint())
		{
			const TValueOrError<double, void> Value = UE::StructUtils::GetPropertyValueAsDouble(InSrcProperty, InSrcAddress);
			return Value.HasValue() && UE::StructUtils::SetPropertyValueFromDouble(InDestProperty, OutDestAddress, Value.GetValue());
		}

		// Everything else reads it as int64 (including bitfield bools). Floating points truncate toward zero like BPs
		const TValueOrError<int64, void> Value = UE::StructUtils::GetPropertyValueAsInt64(InSrcProperty, InSrcAddress);
		return Value.HasValue() && UE::StructUtils::SetPropertyValueFromInt64(InDestProperty, OutDestAddress, Value.GetValue());
	}
}

namespace
{

// A wide enum value can be negative or exceed a byte, so it only writes into the same enum.
EPropertyBagResult CopyEnumValueToProperty(const FAnimNextParamType& InType, TConstArrayView<uint8> InValue, const FProperty* InDestination, uint8* OutMemory)
{
	if (FAnimNextParamType::FromProperty(InDestination) != InType)
	{
		return EPropertyBagResult::TypeMismatch;
	}
	const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InDestination);
	const FNumericProperty* Storage = EnumProperty ? EnumProperty->GetUnderlyingProperty() : CastField<FNumericProperty>(InDestination);
	if (Storage == nullptr || !Storage->IsInteger())
	{
		return EPropertyBagResult::TypeMismatch;
	}

	// A native-width value shares its signedness with the storage, since both follow the enum's underlying type.
	const bool bIsUnsigned = !Storage->CanHoldValue(-1);
	int64 Value = 0;
	switch (InValue.Num())
	{
	case sizeof(int16):
		Value = bIsUnsigned ? static_cast<int64>(*reinterpret_cast<const uint16*>(InValue.GetData())) : *reinterpret_cast<const int16*>(InValue.GetData());
		break;
	case sizeof(int32):
		Value = bIsUnsigned ? static_cast<int64>(*reinterpret_cast<const uint32*>(InValue.GetData())) : *reinterpret_cast<const int32*>(InValue.GetData());
		break;
	case sizeof(int64):
		Value = *reinterpret_cast<const int64*>(InValue.GetData());
		break;
	default:
		return EPropertyBagResult::TypeMismatch;
	}
	if (!Storage->CanHoldValue(Value))
	{
		return EPropertyBagResult::OutOfBounds;
	}
	Storage->SetIntPropertyValue(OutMemory, Value);
	return EPropertyBagResult::Success;
}

} // namespace

EPropertyBagResult CopyVariableToProperty(const FAnimNextParamType& InType, TConstArrayView<uint8> InValue, const FProperty* InDestination, uint8* OutMemory)
{
	if (!InType.IsValid() || !InDestination || !OutMemory)
	{
		return EPropertyBagResult::TypeMismatch;
	}
	// Typed callers pass a native enum at its own width; one-byte values take the paths below.
	if (InType.GetValueType() == EPropertyBagPropertyType::Enum && InType.GetContainerType() == EPropertyBagContainerType::None && InValue.Num() != sizeof(uint8))
	{
		return CopyEnumValueToProperty(InType, InValue, InDestination, OutMemory);
	}
	if (InValue.Num() != InType.GetSize())
	{
		return EPropertyBagResult::TypeMismatch;
	}
	const FAnimNextParamType DestinationType = FAnimNextParamType::FromProperty(InDestination);
	if (InType == DestinationType)
	{
		if (const FBoolProperty* Bool = CastField<FBoolProperty>(InDestination))
		{
			Bool->SetPropertyValue(OutMemory, *reinterpret_cast<const bool*>(InValue.GetData()));
		}
		else if (const FEnumProperty* Enum = CastField<FEnumProperty>(InDestination))
		{
			// Enum values arrive as bytes, but the destination may use a wider underlying type.
			Enum->GetUnderlyingProperty()->SetIntPropertyValue(OutMemory, static_cast<uint64>(*InValue.GetData()));
		}
		else
		{
			InDestination->CopyCompleteValue(OutMemory, InValue.GetData());
		}
		return EPropertyBagResult::Success;
	}

	// Native and Chooser callers supply enum values as bytes.
	if (InType == FAnimNextParamType::GetType<uint8>() && DestinationType.GetValueType() == EPropertyBagPropertyType::Enum
		&& DestinationType.GetContainerType() == EPropertyBagContainerType::None)
	{
		return StructUtils::SetPropertyValueFromUInt64(InDestination, OutMemory, *InValue.GetData())
			? EPropertyBagResult::Success : EPropertyBagResult::TypeMismatch;
	}

	// The value's memory follows InType, so a property built from InType can read it.
	const FProperty* SourceProperty = FindOrCreateProperty(InType);
	return SourceProperty && CopyPropertyValueCoerced(SourceProperty, InValue.GetData(), InDestination, OutMemory)
		? EPropertyBagResult::Success : EPropertyBagResult::TypeMismatch;
}

} // namespace UE::UAF::Private
