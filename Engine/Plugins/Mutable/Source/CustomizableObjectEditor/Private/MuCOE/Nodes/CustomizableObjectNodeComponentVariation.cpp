// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeComponentVariation.h"

#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/CustomizableObjectEditor_Deprecated.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeComponentVariation)



FName UCustomizableObjectNodeComponentVariation::GetCategory() const
{
	return UEdGraphSchema_CustomizableObject::PC_Component;
}


bool UCustomizableObjectNodeComponentVariation::IsInputPinArray() const
{
	return true;
}


bool UCustomizableObjectNodeComponentVariation::IsSingleOutputNode() const
{
	return true;
}
