// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Controller/RCStatelessEventController.h"

#include "UObject/UnrealType.h"
#include "RCVirtualProperty.h"

bool FRCStatelessEventController::IsStatelessEventController(const URCVirtualPropertyBase* InController)
{
	if (InController->GetValueType() != EPropertyBagPropertyType::Struct)
	{
		return false;
	}

	const FStructProperty* StructProperty = CastField<FStructProperty>(InController->GetProperty());

	if (!StructProperty)
	{
		return false;
	}

	return StructProperty->Struct == FRCStatelessEventController::StaticStruct();
}
