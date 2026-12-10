// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMPythonUtilsInternal.h"
#include "Containers/Array.h"
#include "RigVMCore/RigVMScriptErrors.h"
#include "RigVMDeveloperModule.h"
#include "UObject/EnumProperty.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrProperty.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

#if WITH_PYTHON
#include "PyGenUtilAccessor.h"
#endif

FString RigVMPythonUtils::StructToPythonName(const UScriptStruct* InStruct)
{
#if WITH_PYTHON
	return TEXT("unreal.") + PyGenUtilAccessor::GetStructPythonName(InStruct);
#else
	return FString();
#endif
}

FString RigVMPythonUtils::ClassToPythonName(const UClass* InClass)
{
#if WITH_PYTHON
	return TEXT("unreal.") + PyGenUtilAccessor::GetClassPythonName(InClass);
#else
	return FString();
#endif
}

FString RigVMPythonUtils::FunctionToPythonName(const UClass* InClass, const FName& InFunctionName)
{
	const UFunction* Function = InClass->FindFunctionByName(InFunctionName);
	if (!ensureMsgf(Function, TEXT("%s has no UFunction %s"), *InClass->GetName(), *InFunctionName.ToString()))
	{
		return FString();
	}

#if WITH_PYTHON
	return PyGenUtilAccessor::GetFunctionPythonName(Function);
#else
	return FString();
#endif
}

FString RigVMPythonUtils::PropertyToPythonName(const UStruct* InStruct, const FName& InPropertyName)
{
	const FProperty* Property = FindFProperty<FProperty>(InStruct, InPropertyName);
	if (!ensureMsgf(Property, TEXT("%s has no property %s"), *InStruct->GetName(), *InPropertyName.ToString()))
	{
		return FString();
	}

#if WITH_PYTHON
	return PyGenUtilAccessor::GetPropertyPythonName(Property);
#else
	return FString();
#endif
}

namespace RigVMPythonUtils
{
	FString PropertyValueToPythonString(
		const FProperty* InProperty,
		const void* InValue,
		TFunctionRef<TOptional<FString>(const UScriptStruct*, const void*)> InStructWriter)
	{
		if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(InProperty))
		{
			return BoolProperty->GetPropertyValue(InValue) ? TEXT("True") : TEXT("False");
		}

		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty))
		{
			const FNumericProperty* UnderlyingProperty = EnumProperty->GetUnderlyingProperty();
			const int64 EnumValue = UnderlyingProperty->GetSignedIntPropertyValue(InValue);
			return EnumValueToPythonString(EnumProperty->GetEnum(), EnumValue);
		}

		const FByteProperty* ByteProperty = CastField<FByteProperty>(InProperty);
		const bool bIsByteEnum = ByteProperty && ByteProperty->Enum;
		if (bIsByteEnum)
		{
			const int64 EnumValue = ByteProperty->GetPropertyValue(InValue);
			return EnumValueToPythonString(ByteProperty->Enum, EnumValue);
		}

		if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(InProperty))
		{
			return FloatToPythonString(FloatProperty->GetPropertyValue(InValue));
		}

		if (const FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(InProperty))
		{
			return FloatToPythonString(DoubleProperty->GetPropertyValue(InValue));
		}

		const FNumericProperty* NumericProperty = CastField<FNumericProperty>(InProperty);
		const bool bIsInteger = NumericProperty && NumericProperty->IsInteger();
		if (bIsInteger)
		{
			return NumericProperty->GetNumericPropertyValueToString(InValue);
		}

		if (const FNameProperty* NameProperty = CastField<FNameProperty>(InProperty))
		{
			return StringToPythonString(NameProperty->GetPropertyValue(InValue).ToString());
		}

		if (const FStrProperty* StrProperty = CastField<FStrProperty>(InProperty))
		{
			return StringToPythonString(StrProperty->GetPropertyValue(InValue));
		}

		if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(InProperty))
		{
			const UObject* Object = ObjectProperty->GetObjectPropertyValue(InValue);
			if (!Object)
			{
				return TEXT("None");
			}

			const FString ObjectPathString = StringToPythonString(Object->GetPathName());
			return FString::Printf(TEXT("unreal.load_object(name=%s, outer=None)"), *ObjectPathString);
		}

		if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(InProperty))
		{
			const FSoftObjectPtr SoftObject = SoftObjectProperty->GetPropertyValue(InValue);
			if (SoftObject.IsNull())
			{
				return TEXT("None");
			}

			// When the object doesn't load here, the script's load_object returns None too, so the replay holds a null reference
			const bool bLoadsObject = SoftObject.LoadSynchronous() != nullptr;
			if (!bLoadsObject)
			{
				const FString WarningMessage = FString::Printf(
					TEXT("Soft object path '%s' doesn't load. The script's load_object returns None for it, ")
					TEXT("because Python sets a soft reference only from a loaded object."),
					*SoftObject.ToString());
				UE::RigVM::RaiseScriptWarningOrLog(WarningMessage, LogRigVMDeveloper);
			}

			const FString ObjectPathString = StringToPythonString(SoftObject.ToString());
			return FString::Printf(TEXT("unreal.load_object(name=%s, outer=None)"), *ObjectPathString);
		}

		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(InProperty))
		{
			FScriptArrayHelper ArrayHelper(ArrayProperty, InValue);
			TArray<FString> ElementStrings;
			for (int32 ElementIndex = 0; ElementIndex < ArrayHelper.Num(); ++ElementIndex)
			{
				const FString ElementString = PropertyValueToPythonString(
					ArrayProperty->Inner,
					ArrayHelper.GetRawPtr(ElementIndex),
					InStructWriter);

				// When an element can't be written, leave out the list, so the replay never holds a shorter one
				if (ElementString.IsEmpty())
				{
					return FString();
				}

				ElementStrings.Add(ElementString);
			}

			return TEXT("[") + FString::Join(ElementStrings, TEXT(", ")) + TEXT("]");
		}

		if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
		{
			return StructValueToPythonString(StructProperty->Struct, InValue, InStructWriter);
		}

		ensureMsgf(
			false,
			TEXT("RigVMPythonUtils can't write property '%s' of type '%s' as Python."),
			*InProperty->GetPathName(),
			*InProperty->GetCPPType());
		return FString();
	}
}

FString RigVMPythonUtils::PropertyValueToPythonString(
	const FProperty* InProperty,
	const void* InValue)
{
	const auto WriteNoStruct = [](const UScriptStruct*, const void*)
	{
		return TOptional<FString>();
	};

	return PropertyValueToPythonString(InProperty, InValue, WriteNoStruct);
}

FString RigVMPythonUtils::StructValueToPythonString(
	const UScriptStruct* InStruct,
	const void* InValue)
{
	const auto WriteNoStruct = [](const UScriptStruct*, const void*)
	{
		return TOptional<FString>();
	};

	return StructValueToPythonString(InStruct, InValue, WriteNoStruct);
}

FString RigVMPythonUtils::StructValueToPythonString(
	const UScriptStruct* InStruct,
	const void* InValue,
	TFunctionRef<TOptional<FString>(const UScriptStruct*, const void*)> InStructWriter)
{
	const TOptional<FString> WrittenValue = InStructWriter(InStruct, InValue);
	if (WrittenValue.IsSet())
	{
		return WrittenValue.GetValue();
	}

	if (InStruct == TBaseStructure<FTransform>::Get())
	{
		return TransformToPythonString(*static_cast<const FTransform*>(InValue));
	}

	if (InStruct == TBaseStructure<FVector2D>::Get())
	{
		return Vector2DToPythonString(*static_cast<const FVector2D*>(InValue));
	}

	if (InStruct == TBaseStructure<FLinearColor>::Get())
	{
		return LinearColorToPythonString(*static_cast<const FLinearColor*>(InValue));
	}

#if WITH_PYTHON
	static const FName DeprecatedPropertyMetaDataKey("DeprecatedProperty");

	const FStructOnScope DefaultValue(InStruct);
	TArray<FString> Arguments;
	for (TFieldIterator<FProperty> PropertyIterator(InStruct); PropertyIterator; ++PropertyIterator)
	{
		const FProperty* Property = *PropertyIterator;
		const bool bIsWritable = PyGenUtilAccessor::ShouldExportProperty(Property) &&
			!Property->HasMetaData(DeprecatedPropertyMetaDataKey) &&
			!Property->HasAnyPropertyFlags(CPF_Transient);
		if (!bIsWritable)
		{
			continue;
		}

		// Leave out a fixed-size array, so the replay never holds only its first element
		if (Property->ArrayDim > 1)
		{
			ensureMsgf(
				false,
				TEXT("RigVMPythonUtils can't write the fixed-size array property '%s' as Python."),
				*Property->GetPathName());
			continue;
		}

		const void* PropertyValue = Property->ContainerPtrToValuePtr<void>(InValue);
		const void* PropertyDefaultValue = Property->ContainerPtrToValuePtr<void>(
			DefaultValue.GetStructMemory());

		// Skip a field at its default value, so the call lists only changed fields
		if (Property->Identical(PropertyValue, PropertyDefaultValue))
		{
			continue;
		}

		const FString ValueString = PropertyValueToPythonString(
			Property,
			PropertyValue,
			InStructWriter);
		if (ValueString.IsEmpty())
		{
			continue;
		}

		const FString PropertyPythonName = PyGenUtilAccessor::GetPropertyPythonName(Property);
		Arguments.Add(FString::Printf(TEXT("%s=%s"), *PropertyPythonName, *ValueString));
	}

	const FString ArgumentsString = FString::Join(Arguments, TEXT(", "));
	return FString::Printf(TEXT("%s(%s)"), *StructToPythonName(InStruct), *ArgumentsString);
#else
	return FString();
#endif
}
