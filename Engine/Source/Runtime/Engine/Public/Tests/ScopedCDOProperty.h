// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/EnumProperty.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::Automation::Private
{
	/** Reads a CDO property value safely, handling FBoolProperty bitfields via GetPropertyValue_InContainer.
	 * @param Prop		Property to read from
	 * @param Container	Pointer to the container of the property value
	 *
	 * @return the current value of the property
	 */
	template<typename PropertyType>
	PropertyType ReadCDOProperty(const FProperty* Prop, const void* Container)
	{
		if constexpr (std::is_same_v<PropertyType, bool>)
		{
			const FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop);
			if (ensureMsgf(BoolProp, TEXT("ReadCDOProperty: bool read on non-FBoolProperty '%s'"), *Prop->GetName()))
			{
				return BoolProp->GetPropertyValue_InContainer(Container);
			}
			return false;
		}
		else
		{
			return *Prop->ContainerPtrToValuePtr<PropertyType>(Container);
		}
	}

	/** Writes a CDO property value safely, handling FBoolProperty bitfields via SetPropertyValue_InContainer.
	 * @param Prop		Property to write to
	 * @param Container	Pointer to the container of the property value
	 * @param Value		New value to be set in the container
	 */
	template<typename PropertyType>
	void WriteCDOProperty(FProperty* Prop, void* Container, const PropertyType& Value)
	{
		if constexpr (std::is_same_v<PropertyType, bool>)
		{
			FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop);
			if (ensureMsgf(BoolProp, TEXT("WriteCDOProperty: bool write on non-FBoolProperty '%s'"), *Prop->GetName()))
			{
				BoolProp->SetPropertyValue_InContainer(Container, Value);
			}
		}
		else
		{
			*Prop->ContainerPtrToValuePtr<PropertyType>(Container) = Value;
		}
	}

	/** Maps C++ value types to their FProperty subclass for exact type validation. Unmapped types resolve to FProperty (no check). */
	template<typename T> struct TFPropertyType           { using Type = FProperty; };
	template<> struct TFPropertyType<bool>               { using Type = FBoolProperty; };
	template<> struct TFPropertyType<int8>               { using Type = FInt8Property; };
	template<> struct TFPropertyType<uint8>              { using Type = FByteProperty; };
	template<> struct TFPropertyType<int16>              { using Type = FInt16Property; };
	template<> struct TFPropertyType<uint16>             { using Type = FUInt16Property; };
	template<> struct TFPropertyType<int32>              { using Type = FIntProperty; };
	template<> struct TFPropertyType<uint32>             { using Type = FUInt32Property; };
	template<> struct TFPropertyType<int64>              { using Type = FInt64Property; };
	template<> struct TFPropertyType<uint64>             { using Type = FUInt64Property; };
	template<> struct TFPropertyType<float>              { using Type = FFloatProperty; };
	template<> struct TFPropertyType<double>             { using Type = FDoubleProperty; };
	template<> struct TFPropertyType<FString>            { using Type = FStrProperty; };
	template<> struct TFPropertyType<FName>              { using Type = FNameProperty; };
	template<> struct TFPropertyType<FText>              { using Type = FTextProperty; };

	/**
	 * Validates that Prop's runtime type matches PropertyType via reflection.
	 * - USTRUCT types:    checks FStructProperty::Struct == TBaseStructure<PropertyType>::Get() (exact struct identity).
	 * - UENUM types:      checks FByteProperty::Enum or FEnumProperty::GetEnum() == StaticEnum<PropertyType>().
	 * - Mapped types:     checks CastField<TFPropertyType<PropertyType>::Type> succeeds (exact property class).
	 * - UObject pointers: checks FObjectPropertyBase::PropertyClass->IsChildOf(T::StaticClass()).
	 * - All other types:  no check.
	 *
	 * @param Prop			Property to validate
	 * @param PropertyName	Name of the property
	 */
	template<typename PropertyType>
	void ValidateCDOPropertyType(FProperty* Prop, FName PropertyName)
	{
		if constexpr (requires { TBaseStructure<PropertyType>::Get(); })
		{
			const FStructProperty* StructProp = CastField<FStructProperty>(Prop);
			ensureMsgf(
				StructProp && StructProp->Struct == TBaseStructure<PropertyType>::Get(),
				TEXT("CDO property '%s': struct type mismatch — expected %s, property has %s"),
				*PropertyName.ToString(), *TBaseStructure<PropertyType>::Get()->GetName(),
				StructProp && StructProp->Struct ? *StructProp->Struct->GetName() : *Prop->GetClass()->GetName());
		}
		else if constexpr (requires { StaticEnum<PropertyType>(); })
		{
			UEnum* const ExpectedEnum = StaticEnum<PropertyType>();
			if (const FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
			{
				ensureMsgf(ByteProp->Enum == ExpectedEnum,
					TEXT("CDO property '%s': enum type mismatch — expected %s, property has enum %s"),
					*PropertyName.ToString(), *ExpectedEnum->GetName(),
					ByteProp->Enum ? *ByteProp->Enum->GetName() : TEXT("(none)"));
			}
			else if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				ensureMsgf(EnumProp->GetEnum() == ExpectedEnum,
					TEXT("CDO property '%s': enum type mismatch — expected %s, property has enum %s"),
					*PropertyName.ToString(), *ExpectedEnum->GetName(),
					EnumProp->GetEnum() ? *EnumProp->GetEnum()->GetName() : TEXT("(none)"));
			}
			else
			{
				ensureMsgf(false,
					TEXT("CDO property '%s': expected an enum property for %s, got %s"),
					*PropertyName.ToString(), *ExpectedEnum->GetName(), *Prop->GetClass()->GetName());
			}
		}
		else if constexpr (!std::is_same_v<typename TFPropertyType<PropertyType>::Type, FProperty>)
		{
			using ExpectedFieldType = typename TFPropertyType<PropertyType>::Type;
			const ExpectedFieldType* TypedProp = CastField<ExpectedFieldType>(Prop);
			ensureMsgf(TypedProp != nullptr,
				TEXT("CDO property '%s': type mismatch — expected %s, property is %s"),
				*PropertyName.ToString(),
				*ExpectedFieldType::StaticClass()->GetName(),
				*Prop->GetClass()->GetName());
			// FByteProperty is shared between plain uint8 fields and uint8-based enums; reject the latter.
			if constexpr (std::is_same_v<ExpectedFieldType, FByteProperty>)
			{
				if (TypedProp)
				{
					ensureMsgf(TypedProp->Enum == nullptr,
						TEXT("CDO property '%s': expected plain uint8 but property is a uint8-based enum"),
						*PropertyName.ToString());
				}
			}
		}
		else if constexpr (std::is_pointer_v<PropertyType> &&
			std::is_base_of_v<UObject, std::remove_pointer_t<PropertyType>>)
		{
			const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop);
			ensureMsgf(
				ObjProp && ObjProp->PropertyClass &&
				ObjProp->PropertyClass->IsChildOf(std::remove_pointer_t<PropertyType>::StaticClass()),
				TEXT("CDO property '%s': object type mismatch — expected %s, property is %s"),
				*PropertyName.ToString(),
				*std::remove_pointer_t<PropertyType>::StaticClass()->GetName(),
				*Prop->GetClass()->GetName());
		}
	}
}

/**
 * Utility for setting and restoring a CDO property value located by name via reflection.
 *
 * Note: The property address is resolved fresh on each call rather than cached, so the guard remains
 * correct across CDO reinstancing (e.g. hot-reload in editor flows).
 *
 * Note: PropertyType must match the actual UPROPERTY type. For struct, enum, numeric, and UObject
 * pointer types the match is verified at construction via reflection and triggers an ensure on mismatch.
 *
 * Note: Values are written directly into CDO memory without triggering PostEditChangeProperty or
 * any UObject notification. This is intentional for test use cases where the CDO value is read
 * directly (e.g. Iris config objects), but is unsafe for CDOs with PostEditChangeProperty listeners.
 */
template<typename UObjectType, typename PropertyType>
struct TScopedCDOProperty : FNoncopyable
{
	[[nodiscard]] explicit TScopedCDOProperty(FName InPropertyName)
		: PropertyName(InPropertyName)
	{
		check(IsInGameThread());

		// Validate existence and type at construction time so misconfigured guards fail loudly.
		FProperty* Prop = FindFProperty<FProperty>(UObjectType::StaticClass(), InPropertyName);
		if (ensureMsgf(Prop, TEXT("TScopedCDOProperty: property '%s' not found on %s"),
				*InPropertyName.ToString(), *UObjectType::StaticClass()->GetName()))
		{
			UE::Automation::Private::ValidateCDOPropertyType<PropertyType>(Prop, InPropertyName);
		}
	}

	/** Construct and immediately set an initial value. Equivalent to constructing then calling Set(). */
	[[nodiscard]] TScopedCDOProperty(FName InPropertyName, const PropertyType& InitialValue)
		: TScopedCDOProperty(InPropertyName)
	{
		Set(InitialValue);
	}

	// Non-movable: moving a RAII guard would leave the source in an ambiguous restore state.
	TScopedCDOProperty(TScopedCDOProperty&&) = delete;
	TScopedCDOProperty& operator=(TScopedCDOProperty&&) = delete;

	~TScopedCDOProperty()
	{
		Restore();
	}

	/**
	 * Sets the CDO property to the specified value. Will keep a reference to the original value regardless of how many times the value has been set.
	 * @param NewValue	Value to set on the CDO
	 */
	void Set(const PropertyType& NewValue)
	{
		check(IsInGameThread());

		FProperty* Prop = FindFProperty<FProperty>(UObjectType::StaticClass(), PropertyName);
		if (!ensureMsgf(Prop, TEXT("TScopedCDOProperty: property '%s' not found during Set() on %s"),
				*PropertyName.ToString(), *UObjectType::StaticClass()->GetName()))
		{
			return;
		}
		void* Container = GetMutableDefault<UObjectType>();
		if (!OriginalValue.IsSet())
		{
			OriginalValue = UE::Automation::Private::ReadCDOProperty<PropertyType>(Prop, Container);
		}
		UE::Automation::Private::WriteCDOProperty<PropertyType>(Prop, Container, NewValue);
	}

	/** Returns the current value of the CDO property. */
	PropertyType Get() const
	{
		check(IsInGameThread());

		const FProperty* Prop = FindFProperty<FProperty>(UObjectType::StaticClass(), PropertyName);
		if (!ensureMsgf(Prop, TEXT("TScopedCDOProperty: property '%s' not found during Get() on %s"),
				*PropertyName.ToString(), *UObjectType::StaticClass()->GetName()))
		{
			return PropertyType{};
		}
		return UE::Automation::Private::ReadCDOProperty<PropertyType>(Prop, GetDefault<UObjectType>());
	}

	/** Restores the CDO property to the original value. Safe to call multiple times. */
	void Restore()
	{
		check(IsInGameThread());

		if (OriginalValue.IsSet())
		{
			FProperty* Prop = FindFProperty<FProperty>(UObjectType::StaticClass(), PropertyName);
			ensureMsgf(Prop, TEXT("TScopedCDOProperty: property '%s' not found during Restore() on %s - original value lost"),
				*PropertyName.ToString(), *UObjectType::StaticClass()->GetName());

			if (Prop)
			{
				UE::Automation::Private::WriteCDOProperty<PropertyType>(Prop, GetMutableDefault<UObjectType>(), OriginalValue.GetValue());
			}
		}
		OriginalValue.Reset();
	}

private:
	FName PropertyName;
	TOptional<PropertyType> OriginalValue;
};
