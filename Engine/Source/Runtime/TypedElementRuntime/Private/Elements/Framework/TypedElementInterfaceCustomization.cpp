// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Framework/TypedElementInterfaceCustomization.h"
#include "Elements/Framework/TypedElementRegistry.h"

FTypedHandleTypeId FTypedElementInterfaceCustomizationRegistryBase::GetElementTypeIdFromName(const FName InElementTypeName) const
{
	return UTypedElementRegistry::GetInstance()->GetRegisteredElementTypeId(InElementTypeName);
}

FTypedHandleTypeId FTypedElementInterfaceCustomizationRegistryBase::GetElementTypeIdFromNameChecked(const FName InElementTypeName) const
{
	const FTypedHandleTypeId ElementTypeId = GetElementTypeIdFromName(InElementTypeName);
	checkf(ElementTypeId > 0, TEXT("Element type '%s' has not been registered!"), *InElementTypeName.ToString());
	return ElementTypeId;
}
