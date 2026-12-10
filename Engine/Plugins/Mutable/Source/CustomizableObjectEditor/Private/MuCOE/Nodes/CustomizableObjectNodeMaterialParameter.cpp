// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CustomizableObjectNodeMaterialParameter.h"

#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeMaterialParameter)


void UCustomizableObjectNodeMaterialParameter::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	Super::AllocateDefaultPins(RemapPins);

	MaterialObjectPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material_Object);
}


void UCustomizableObjectNodeMaterialParameter::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MaterialObjectPin)
	{
		MaterialObjectPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material_Object);
	}
}


FName UCustomizableObjectNodeMaterialParameter::GetCategory() const
{
	return UEdGraphSchema_CustomizableObject::PC_Material;
}
