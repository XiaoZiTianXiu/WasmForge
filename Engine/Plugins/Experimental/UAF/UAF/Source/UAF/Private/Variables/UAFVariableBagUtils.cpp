// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFVariableBagUtils.h"

#include "Param/ParamType.h"
#include "Variables/UAFVariableTypeConversion.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::Private
{

// Compatible reads use the same converter as instance storage.
EPropertyBagResult CopyValueFromBagSlot(const FInstancedPropertyBag& InBag, int32 InVariableIndex, const FAnimNextParamType& InType, TArrayView<uint8> OutValue, const FProperty* InDestProperty)
{
	const UPropertyBag* PropertyBagStruct = InBag.GetPropertyBagStruct();
	check(PropertyBagStruct != nullptr);
	const FPropertyBagPropertyDesc& Desc = PropertyBagStruct->GetPropertyDescs()[InVariableIndex];

	const FAnimNextParamType StoredType = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);
	if (StoredType != InType)
	{
		// Container storage reads convert compatible types, so bag reads must too.
		const uint8* MismatchedSrcMemory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(InBag.GetValue().GetMemory());
		return GetVariableFromMismatchedType(Desc.CachedProperty, StoredType, InType, MismatchedSrcMemory, OutValue.GetData(), InDestProperty);
	}

	const uint8* SrcMemory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(InBag.GetValue().GetMemory());
	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Desc.CachedProperty))
	{
		// A destination bool can be a bitfield sharing its byte, so write through it when given
		if (const FBoolProperty* DestBoolProperty = CastField<FBoolProperty>(InDestProperty))
		{
			DestBoolProperty->SetPropertyValue(OutValue.GetData(), BoolProperty->GetPropertyValue(SrcMemory));
		}
		else
		{
			*reinterpret_cast<bool*>(OutValue.GetData()) = BoolProperty->GetPropertyValue(SrcMemory);
		}
	}
	else
	{
		Desc.CachedProperty->CopyCompleteValue(OutValue.GetData(), SrcMemory);
	}
	return EPropertyBagResult::Success;
}

// Returns a view over a bag slot's value memory after a strict type check
EPropertyBagResult GetBagSlotView(const FInstancedPropertyBag& InBag, int32 InVariableIndex, const FAnimNextParamType& InType, TArrayView<uint8>& OutView)
{
	const UPropertyBag* PropertyBagStruct = InBag.GetPropertyBagStruct();
	check(PropertyBagStruct != nullptr);
	const FPropertyBagPropertyDesc& Desc = PropertyBagStruct->GetPropertyDescs()[InVariableIndex];

	if (FAnimNextParamType::FromPropertyBagPropertyDesc(Desc) != InType)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	// The const_cast stays confined here; const callers wrap the view back to const
	uint8* Memory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(const_cast<FInstancedPropertyBag&>(InBag).GetMutableValue().GetMemory());
	OutView = TArrayView<uint8>(Memory, Desc.CachedProperty->GetElementSize());
	return EPropertyBagResult::Success;
}

int32 FindVariableIndex(const FInstancedPropertyBag& InBag, FName InName)
{
	const UPropertyBag* PropertyBagStruct = InBag.GetPropertyBagStruct();
	if (PropertyBagStruct == nullptr)
	{
		return INDEX_NONE;
	}

	TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBagStruct->GetPropertyDescs();
	for (int32 DescIndex = 0; DescIndex < Descs.Num(); ++DescIndex)
	{
		if (Descs[DescIndex].Name == InName)
		{
			return DescIndex;
		}
	}
	return INDEX_NONE;
}

EPropertyBagResult ReadValueFromBagSlot(
	const FInstancedPropertyBag& InBag,
	int32 InVariableIndex,
	const FAnimNextParamType& InType,
	TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
{
	TArrayView<uint8> View;
	const EPropertyBagResult Result = GetBagSlotView(InBag, InVariableIndex, InType, View);
	if (Result == EPropertyBagResult::TypeMismatch)
	{
		// Only fixed-size value kinds can use unconstructed stack storage.
		if (InType.GetContainerType() == FAnimNextParamType::EContainerType::None)
		{
			switch (InType.GetValueType())
			{
			case EPropertyBagPropertyType::Bool:
			case EPropertyBagPropertyType::Byte:
			case EPropertyBagPropertyType::Int32:
			case EPropertyBagPropertyType::Int64:
			case EPropertyBagPropertyType::Float:
			case EPropertyBagPropertyType::Double:
			case EPropertyBagPropertyType::Name:
			case EPropertyBagPropertyType::Enum:
			{
				alignas(16) uint8 Converted[16] = { 0 };
				check(InType.GetValueTypeSize() <= sizeof(Converted));
				const FPropertyBagPropertyDesc& Desc = InBag.GetPropertyBagStruct()->GetPropertyDescs()[InVariableIndex];
				const uint8* SrcMemory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(InBag.GetValue().GetMemory());
				const EPropertyBagResult ConvertResult = GetVariableFromMismatchedType(Desc.CachedProperty, FAnimNextParamType::FromPropertyBagPropertyDesc(Desc), InType, SrcMemory, Converted);
				if (ConvertResult != EPropertyBagResult::Success)
				{
					return ConvertResult;
				}
				InFunction(TConstArrayView<uint8>(Converted, InType.GetValueTypeSize()));
				return EPropertyBagResult::Success;
			}
			default:
				break;
			}
		}
		return Result;
	}
	if (Result != EPropertyBagResult::Success)
	{
		return Result;
	}

	InFunction(TConstArrayView<uint8>(View.GetData(), View.Num()));
	return EPropertyBagResult::Success;
}

} // namespace UE::UAF::Private
