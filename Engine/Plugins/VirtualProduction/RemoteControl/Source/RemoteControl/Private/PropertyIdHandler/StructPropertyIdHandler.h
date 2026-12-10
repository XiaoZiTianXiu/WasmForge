// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyIdHandler.h"

class FStructPropertyIdHandler : public IPropertyIdHandler
{
public:
	//~ Begin IPropertyIdHandler
	virtual bool IsPropertySupported(const FProperty* InProperty) const override;
	virtual EPropertyBagPropertyType GetPropertyType(const FProperty* InProperty) const override;
	virtual FName GetPropertySuperTypeName(const FProperty* InProperty) const override;
	virtual FName GetPropertySubTypeName(const FProperty* InProperty) const override;
	virtual UObject* GetPropertyTypeObject(const FProperty* InProperty) const override;
	//~ End IPropertyIdHandler
};
