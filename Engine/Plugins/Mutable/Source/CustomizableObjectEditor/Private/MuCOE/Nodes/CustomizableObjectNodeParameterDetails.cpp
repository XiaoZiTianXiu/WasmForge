// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeParameterDetails.h"

#include "CustomizableObjectNodeParameter.h"
#include "DetailLayoutBuilder.h"
#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibrary.h"


TSharedRef<IDetailCustomization> FCustomizableObjectNodeParameterDetails::MakeInstance()
{
	return MakeShareable(new FCustomizableObjectNodeParameterDetails);
}

void FCustomizableObjectNodeParameterDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	FCustomizableObjectNodeDetails::CustomizeDetails(DetailBuilder);
	
	DetailBuilder.HideProperty("ParameterName", UCustomizableObjectNodeParameter::StaticClass());
}