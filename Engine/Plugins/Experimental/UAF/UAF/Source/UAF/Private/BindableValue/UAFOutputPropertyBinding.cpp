// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFOutputPropertyBinding.h"

#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFOutputPropertyBinding)

FUAFOutputPropertyBinding FUAFOutputPropertyBinding::Make(const FAnimNextVariableReference& InVariable, TConstArrayView<FName> InFieldPath)
{
	FUAFOutputPropertyBinding Binding;
	Binding.TargetVariable = InVariable;
	if (!InFieldPath.IsEmpty())
	{
		Binding.TargetType = EUAFBindingTargetType::SubProperty;
		for (const FName Field : InFieldPath)
		{
			Binding.SubPropertyPath.AddPathSegment(Field);
		}
	}
	return Binding;
}

const FProperty* FUAFOutputPropertyBinding::ResolveTargetProperty() const
{
	return ResolveTargetProperty(TargetVariable.ResolveProperty());
}

const FProperty* FUAFOutputPropertyBinding::ResolveTargetProperty(const FProperty* InRootProperty, uint8** InOutMemory) const
{
	if (!InRootProperty)
	{
		return nullptr;
	}
	if (TargetType == EUAFBindingTargetType::Variable)
	{
		return SubPropertyPath.NumSegments() == 0 ? InRootProperty : nullptr;
	}
	if (TargetType != EUAFBindingTargetType::SubProperty || SubPropertyPath.NumSegments() == 0)
	{
		return nullptr;
	}
	const FStructProperty* RootStruct = CastField<FStructProperty>(InRootProperty);
	if (RootStruct == nullptr || InRootProperty->ArrayDim != 1)
	{
		return nullptr;
	}
	return ResolveTargetSubProperty(RootStruct->Struct, InOutMemory);
}

const FProperty* FUAFOutputPropertyBinding::ResolveTargetSubProperty(const UStruct* InVariableStruct, uint8** InOutMemory) const
{
	if (TargetType != EUAFBindingTargetType::SubProperty || SubPropertyPath.NumSegments() == 0
		|| InVariableStruct == nullptr || !InVariableStruct->IsA<UScriptStruct>()
		|| InVariableStruct == FInstancedStruct::StaticStruct())
	{
		return nullptr;
	}
	for (const FPropertyBindingPathSegment& Segment : SubPropertyPath.GetSegments())
	{
		if (Segment.GetArrayIndex() != INDEX_NONE || Segment.GetInstanceStruct() != nullptr)
		{
			return nullptr;
		}
	}
	TArray<FPropertyBindingPathIndirection> Indirections;
	if (!SubPropertyPath.ResolveIndirections(InVariableStruct, Indirections) || Indirections.IsEmpty())
	{
		return nullptr;
	}
	int32 Offset = 0;
	for (const FPropertyBindingPathIndirection& Indirection : Indirections)
	{
		const FProperty* Property = Indirection.GetProperty();
		if (Property == nullptr || Property->ArrayDim != 1
			|| Indirection.GetAccessType() != EPropertyBindingPropertyAccessType::Offset
			|| !Indirection.GetContainerStruct()->IsA<UScriptStruct>()
			|| Indirection.GetContainerStruct() == FInstancedStruct::StaticStruct())
		{
			return nullptr;
		}
		Offset += Indirection.GetPropertyOffset();
	}
	if (InOutMemory != nullptr)
	{
		*InOutMemory += Offset;
	}
	return Indirections.Last().GetProperty();
}
