// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectPropertyIdHandler.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

bool FObjectPropertyIdHandler::IsPropertySupported(const FProperty* InProperty) const
{
	if (InProperty)
	{
		const FProperty* Property = GetPropertyInsideContainer(InProperty);
		return Property->GetClass()->IsChildOf(FObjectProperty::StaticClass());
	}
	return false;
}

EPropertyBagPropertyType FObjectPropertyIdHandler::GetPropertyType(const FProperty* InProperty) const
{
	return EPropertyBagPropertyType::Object;
}

FName FObjectPropertyIdHandler::GetPropertySuperTypeName(const FProperty* InProperty) const
{
	return NAME_ObjectProperty;
}

FName FObjectPropertyIdHandler::GetPropertySubTypeName(const FProperty* InProperty) const
{
	if (InProperty)
	{
		const FProperty* Property = GetPropertyInsideContainer(InProperty);
		if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
		{
			if (ObjectProperty->PropertyClass)
			{
				return ObjectProperty->PropertyClass->GetFName();
			}
		}
	}
	return NAME_None;
}

UObject* FObjectPropertyIdHandler::GetPropertyTypeObject(const FProperty* InProperty) const
{
	return nullptr;
}
