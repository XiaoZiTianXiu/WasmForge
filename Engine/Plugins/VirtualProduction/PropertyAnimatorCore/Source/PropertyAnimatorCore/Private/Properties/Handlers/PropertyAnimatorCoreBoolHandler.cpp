// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Properties/Handlers/PropertyAnimatorCoreBoolHandler.h"

bool UPropertyAnimatorCoreBoolHandler::IsPropertySupported(const FPropertyAnimatorCoreData& InPropertyData) const
{
	if (InPropertyData.IsA<FBoolProperty>())
	{
		return true;
	}

	return Super::IsPropertySupported(InPropertyData);
}

bool UPropertyAnimatorCoreBoolHandler::GetValue(const FPropertyAnimatorCoreData& InPropertyData, FInstancedPropertyBag& OutValue)
{
	const FName PropertyHash(InPropertyData.GetLocatorPathHash());
	OutValue.AddProperty(PropertyHash, EPropertyBagPropertyType::Bool);

	bool bValue;
	InPropertyData.GetPropertyValuePtr(&bValue);

	OutValue.SetValueBool(PropertyHash, bValue);

	return true;
}

bool UPropertyAnimatorCoreBoolHandler::SetValue(const FPropertyAnimatorCoreData& InPropertyData, const FInstancedPropertyBag& InValue)
{
	const FName PropertyHash(InPropertyData.GetLocatorPathHash());
	TValueOrError<bool, EPropertyBagResult> ValueResult = InValue.GetValueBool(PropertyHash);
	if (!ValueResult.HasValue())
	{
		return false;
	}

	bool& bNewValue = ValueResult.GetValue();
	InPropertyData.SetPropertyValuePtr(&bNewValue);

	return true;
}

bool UPropertyAnimatorCoreBoolHandler::GetDefaultValue(const FPropertyAnimatorCoreData& InPropertyData, FInstancedPropertyBag& OutValue)
{
	const FName PropertyHash(InPropertyData.GetLocatorPathHash());
	OutValue.AddProperty(PropertyHash, EPropertyBagPropertyType::Bool);
	OutValue.SetValueBool(PropertyHash, false);
	return true;
}
