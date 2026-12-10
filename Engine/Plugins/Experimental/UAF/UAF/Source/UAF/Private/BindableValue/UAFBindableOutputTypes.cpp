// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFBindableOutputTypes.h"
#include "UObject/PropertyTag.h"
#include "UAFAssetInstance.h"
#include "Variables/UAFVariableTypeConversion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBindableOutputTypes)

EPropertyBagResult FBindableOutputBase::SetValueInternal(FUAFAssetInstance* InInstance, const FAnimNextParamType& InType, TConstArrayView<uint8> InValue) const
{
	const FUAFOutputPropertyBinding* Destination = GetBinding();
	if (!Destination || !InInstance || Destination->TargetVariable.IsNone())
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	switch (Destination->TargetType)
	{
	case EUAFBindingTargetType::Variable:
		if (Destination->SubPropertyPath.NumSegments() != 0)
		{
			return EPropertyBagResult::PropertyNotFound;
		}
		return InInstance->SetVariable(Destination->TargetVariable, InType, InValue);
	case EUAFBindingTargetType::SubProperty:
		{
			EPropertyBagResult Result = EPropertyBagResult::PropertyNotFound;
			InInstance->AccessVariableProperty(Destination->TargetVariable, [Destination, &Result, &InType, InValue](const FProperty* Root, TArrayView<uint8> Memory)
			{
				uint8* Address = Memory.GetData();
				if (const FProperty* Leaf = Destination->ResolveTargetProperty(Root, &Address))
				{
					Result = UE::UAF::Private::CopyVariableToProperty(InType, InValue, Leaf, Address);
				}
			});
			return Result;
		}
	}
	return EPropertyBagResult::PropertyNotFound;
}

FAnimNextParamType FBindableOutputBase::GetBindableOutputType(const UScriptStruct* InStruct, const FBindableOutputBase* InValue)
{
	if (InStruct == FBindableOutputBool::StaticStruct())
	{
		return FAnimNextParamType::GetType<bool>();
	}
	if (InStruct == FBindableOutputFloat::StaticStruct())
	{
		return FAnimNextParamType::GetType<float>();
	}
	if (InStruct == FBindableOutputDouble::StaticStruct())
	{
		return FAnimNextParamType::GetType<double>();
	}
	if (InStruct == FBindableOutputInt32::StaticStruct())
	{
		return FAnimNextParamType::GetType<int32>();
	}
	if (InStruct == FBindableOutputInt64::StaticStruct())
	{
		return FAnimNextParamType::GetType<int64>();
	}
	if (InStruct == FBindableOutputByte::StaticStruct())
	{
		return FAnimNextParamType::GetType<uint8>();
	}
	if (InStruct == FBindableOutputName::StaticStruct())
	{
		return FAnimNextParamType::GetType<FName>();
	}
	if (InStruct == FBindableOutputVector::StaticStruct())
	{
		return FAnimNextParamType::GetType<FVector>();
	}
	if (InStruct == FBindableOutputQuat::StaticStruct())
	{
		return FAnimNextParamType::GetType<FQuat>();
	}
	if (InStruct == FBindableOutputTransform::StaticStruct())
	{
		return FAnimNextParamType::GetType<FTransform>();
	}
	if (InValue)
	{
		if (InStruct == FBindableOutputStruct::StaticStruct())
		{
			if (UScriptStruct* Struct = static_cast<const FBindableOutputStruct*>(InValue)->StructClass)
			{
				return FAnimNextParamType(EPropertyBagPropertyType::Struct, EPropertyBagContainerType::None, Struct);
			}
		}
		if (InStruct == FBindableOutputObject::StaticStruct())
		{
			UClass* Class = static_cast<const FBindableOutputObject*>(InValue)->ObjectClass;
			return FAnimNextParamType(EPropertyBagPropertyType::Object, EPropertyBagContainerType::None, Class ? Class : UObject::StaticClass());
		}
		if (InStruct == FBindableOutputEnum::StaticStruct())
		{
			if (UEnum* Enum = static_cast<const FBindableOutputEnum*>(InValue)->EnumClass)
			{
				return FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, Enum);
			}
		}
	}
	return FAnimNextParamType();
}

void FBindableOutputBase::SetBindableOutputTypeObject(const UScriptStruct* InStruct, FBindableOutputBase& InValue, const UObject* InTypeObject)
{
	if (InStruct == FBindableOutputStruct::StaticStruct())
	{
		static_cast<FBindableOutputStruct&>(InValue).StructClass = const_cast<UScriptStruct*>(Cast<UScriptStruct>(InTypeObject));
	}
	else if (InStruct == FBindableOutputEnum::StaticStruct())
	{
		static_cast<FBindableOutputEnum&>(InValue).EnumClass = const_cast<UEnum*>(Cast<UEnum>(InTypeObject));
	}
	else if (InStruct == FBindableOutputObject::StaticStruct())
	{
		static_cast<FBindableOutputObject&>(InValue).ObjectClass = const_cast<UClass*>(Cast<UClass>(InTypeObject));
	}
}

bool FBindableOutputBase::SetResolvedBinding(const UScriptStruct* InStruct, FBindableOutputBase& InValue, const FUAFOutputPropertyBinding& InBinding)
{
	const FProperty* Destination = InBinding.ResolveTargetProperty();
	if (Destination == nullptr)
	{
		return false;
	}
	// A typed wrapper takes its class from the destination, so the destination must be of its kind.
	const FAnimNextParamType DestinationType = FAnimNextParamType::FromProperty(Destination);
	const bool bIsSingleValue = DestinationType.GetContainerType() == EPropertyBagContainerType::None;
	if ((InStruct == FBindableOutputEnum::StaticStruct() && (!bIsSingleValue || DestinationType.GetValueType() != EPropertyBagPropertyType::Enum))
		|| (InStruct == FBindableOutputStruct::StaticStruct() && (!bIsSingleValue || DestinationType.GetValueType() != EPropertyBagPropertyType::Struct))
		|| (InStruct == FBindableOutputObject::StaticStruct() && (!bIsSingleValue || DestinationType.GetValueType() != EPropertyBagPropertyType::Object)))
	{
		return false;
	}
	InValue.SetBinding(InBinding);
	SetBindableOutputTypeObject(InStruct, InValue, DestinationType.GetValueTypeObject());
	return true;
}

bool FBindableOutputStruct::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	if (!Tag.GetType().IsStruct(FAnimNextVariableReference::StaticStruct()->GetFName()))
	{
		return false;
	}
	FAnimNextVariableReference Previous;
	FAnimNextVariableReference::StaticStruct()->SerializeItem(Slot, &Previous, nullptr);
	ClearBinding();
	if (!Previous.IsNone())
	{
		FUAFOutputPropertyBinding Destination;
		Destination.TargetVariable = Previous;
		SetBinding(Destination);
	}
	return true;
}

bool FBindableOutputStruct::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
{
	const TCHAR* Start = Buffer;
	while (FChar::IsWhitespace(*Start))
	{
		++Start;
	}
	const bool bLegacy = FCString::Strnicmp(Start, TEXT("(Name="), 6) == 0
		|| FCString::Strnicmp(Start, TEXT("(Object="), 8) == 0
		|| FCString::Strnicmp(Start, TEXT("(CachedGuid="), 12) == 0;
	if (bLegacy)
	{
		FAnimNextVariableReference Previous;
		const TCHAR* End = FAnimNextVariableReference::StaticStruct()->ImportText(Start, &Previous, Parent, PortFlags, ErrorText, TEXT("LegacyOutputReference"));
		if (!End)
		{
			return false;
		}
		ClearBinding();
		if (!Previous.IsNone())
		{
			FUAFOutputPropertyBinding Destination;
			Destination.TargetVariable = Previous;
			SetBinding(Destination);
		}
		Buffer = End;
		return true;
	}
	const TCHAR* End = StaticStruct()->ImportText(Buffer, this, Parent, PortFlags, ErrorText, TEXT("FBindableOutputStruct"), false);
	if (!End)
	{
		return false;
	}
	Buffer = End;
	return true;
}
