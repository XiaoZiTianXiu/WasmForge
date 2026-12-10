// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanInstanceStructAdapter.h"

#include "Kismet/KismetSystemLibrary.h"
#include "MetaHumanSessionHandleBase.h"
#include "MetaHumanInstance.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

namespace
{
// Keep transport conversion here so native property-bag Python support can replace this file outright.
bool CanConvertProperty(const FProperty* Property, FString& OutError)
{
	if (Property->ArrayDim != 1)
	{
		OutError = FString::Printf(TEXT("Fixed arrays are unsupported in temporary parameter structs: %s."), *Property->GetPathName());
		return false;
	}

	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		for (TFieldIterator<FProperty> NestedProperty(StructProperty->Struct); NestedProperty; ++NestedProperty)
		{
			if (!CanConvertProperty(*NestedProperty, OutError))
			{
				return false;
			}
		}
		return true;
	}

	const FByteProperty* ByteProperty = CastField<FByteProperty>(Property);
	if (CastField<FBoolProperty>(Property)
		|| CastField<FIntProperty>(Property)
		|| CastField<FFloatProperty>(Property)
		|| CastField<FDoubleProperty>(Property)
		|| CastField<FStrProperty>(Property)
		|| CastField<FNameProperty>(Property)
		|| CastField<FEnumProperty>(Property)
		|| (ByteProperty && ByteProperty->Enum)
		|| (CastField<FObjectProperty>(Property) && !CastField<FClassProperty>(Property)))
	{
		return true;
	}

	OutError = FString::Printf(TEXT("Unsupported field type in temporary parameter struct: %s. Containers, class, soft and weak references are not supported."), *Property->GetPathName());
	return false;
}

bool CopyPropertyValue(const FProperty* SourceProperty, const void* SourceContainer, const FProperty* TargetProperty, void* TargetContainer, FString& OutError)
{
	if (!SourceProperty->SameType(TargetProperty))
	{
		OutError = FString::Printf(TEXT("Parameter '%s' does not match the requested reflected type."), *TargetProperty->GetName());
		return false;
	}

	// Native bool masks and object-pointer representation need their reflected accessors, not raw storage copies.
	if (const FBoolProperty* SourceBool = CastField<FBoolProperty>(SourceProperty))
	{
		const FBoolProperty* TargetBool = CastFieldChecked<FBoolProperty>(TargetProperty);
		TargetBool->SetPropertyValue_InContainer(TargetContainer, SourceBool->GetPropertyValue_InContainer(SourceContainer));
	}
	else if (const FObjectProperty* SourceObject = CastField<FObjectProperty>(SourceProperty))
	{
		const FObjectProperty* TargetObject = CastFieldChecked<FObjectProperty>(TargetProperty);
		TargetObject->SetObjectPropertyValue_InContainer(TargetContainer, SourceObject->GetObjectPropertyValue_InContainer(SourceContainer));
	}
	else
	{
		TargetProperty->CopyCompleteValue(
			TargetProperty->ContainerPtrToValuePtr<void>(TargetContainer),
			SourceProperty->ContainerPtrToValuePtr<void>(SourceContainer));
	}
	return true;
}

bool CollectStructProperties(const FInstancedStruct& Struct, TArray<const FProperty*>& OutProperties, FString& OutError)
{
	if (!Struct.IsValid())
	{
		OutError = TEXT("Provide an initialized FInstancedStruct containing a reflected parameter struct.");
		return false;
	}

	for (TFieldIterator<FProperty> Property(Struct.GetScriptStruct()); Property; ++Property)
	{
		if (!CanConvertProperty(*Property, OutError))
		{
			return false;
		}
		OutProperties.Add(*Property);
	}
	if (OutProperties.IsEmpty())
	{
		OutError = TEXT("The temporary parameter struct must contain at least one reflected field.");
		return false;
	}
	return true;
}

bool ConvertStructToBag(const FInstancedStruct& Values, FInstancedPropertyBag& OutBag, FString& OutError)
{
	TArray<const FProperty*> Properties;
	if (!CollectStructProperties(Values, Properties, OutError))
	{
		return false;
	}

	TArray<FPropertyBagPropertyDesc> Descriptors;
	Descriptors.Reserve(Properties.Num());
	for (const FProperty* Property : Properties)
	{
		Descriptors.Emplace(Property->GetFName(), Property);
	}
	if (OutBag.AddProperties(Descriptors) != EPropertyBagAlterationResult::Success)
	{
		OutError = TEXT("Unable to create a property-bag schema from the temporary parameter struct.");
		return false;
	}

	for (const FProperty* Property : Properties)
	{
		const FPropertyBagPropertyDesc* Descriptor = OutBag.FindPropertyDescByName(Property->GetFName());
		if (!Descriptor || !Descriptor->CachedProperty
			|| !CopyPropertyValue(Property, Values.GetMemory(), Descriptor->CachedProperty, OutBag.GetMutableValue().GetMemory(), OutError))
		{
			if (OutError.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Unable to convert temporary parameter '%s'."), *Property->GetName());
			}
			return false;
		}
	}
	return true;
}

FInstancedStruct ConvertBagToStruct(const FInstancedPropertyBag& Bag, const FInstancedStruct& Shape)
{
	TArray<const FProperty*> Properties;
	FString Error;
	if (!CollectStructProperties(Shape, Properties, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(*Error);
		return FInstancedStruct();
	}

	// Build the result locally; a missing or mismatched field never returns a partial struct.
	FInstancedStruct Result = Shape;
	for (const FProperty* Property : Properties)
	{
		const FPropertyBagPropertyDesc* Descriptor = Bag.FindPropertyDescByName(Property->GetFName());
		if (!Descriptor || !Descriptor->CachedProperty)
		{
			Error = FString::Printf(TEXT("Parameter '%s' is absent from the property bag."), *Property->GetName());
			UKismetSystemLibrary::RaiseScriptError(*Error);
			return FInstancedStruct();
		}
		if (!CopyPropertyValue(Descriptor->CachedProperty, Bag.GetValue().GetMemory(), Property, Result.GetMutableMemory(), Error))
		{
			UKismetSystemLibrary::RaiseScriptError(*Error);
			return FInstancedStruct();
		}
	}
	return Result;
}

bool IsValidTarget(UMetaHumanInstance* Instance)
{
	if (!IsValid(Instance) || Instance->IsTemplate())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Provide a valid MetaHuman Instance, not a class default or archetype."));
		return false;
	}
	return true;
}
}

bool UMetaHumanInstanceStructAdapter::SetInstanceParameterOverridesFromStruct(UMetaHumanSessionHandleBase* Session, const FMetaHumanPaletteItemPath& ItemPath, const FInstancedStruct& Values)
{
	if (!IsValid(Session))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Provide a valid MetaHuman Collection or Instance session handle."));
		return false;
	}
	FInstancedPropertyBag Bag;
	FString Error;
	if (!ConvertStructToBag(Values, Bag, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(*Error);
		return false;
	}
	return Session->SetInstanceParameterOverrides(ItemPath, Bag);
}

FInstancedStruct UMetaHumanInstanceStructAdapter::GetInstanceParameterOverridesAsStruct(UMetaHumanInstance* Instance, const FMetaHumanPaletteItemPath& ItemPath, const FInstancedStruct& Shape)
{
	if (!IsValidTarget(Instance))
	{
		return FInstancedStruct();
	}
	return ConvertBagToStruct(Instance->GetInstanceParameterOverrides(ItemPath), Shape);
}

FInstancedStruct UMetaHumanInstanceStructAdapter::GetCurrentInstanceParametersAsStruct(UMetaHumanInstance* Instance, const FMetaHumanPaletteItemPath& ItemPath, const FInstancedStruct& Shape)
{
	if (!IsValidTarget(Instance))
	{
		return FInstancedStruct();
	}
	return ConvertBagToStruct(Instance->GetCurrentInstanceParametersForItem(ItemPath), Shape);
}
