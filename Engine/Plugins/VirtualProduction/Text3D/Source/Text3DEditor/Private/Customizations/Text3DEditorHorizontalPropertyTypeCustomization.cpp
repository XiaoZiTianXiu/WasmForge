// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/Text3DEditorHorizontalPropertyTypeCustomization.h"

#include "DetailWidgetRow.h"
#include "Widgets/SText3DEditorHorizontalAlignment.h"

TSharedRef<IPropertyTypeCustomization> FText3DEditorHorizontalPropertyTypeCustomization::MakeInstance()
{
	return MakeShared<FText3DEditorHorizontalPropertyTypeCustomization>();
}

void FText3DEditorHorizontalPropertyTypeCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InRow, IPropertyTypeCustomizationUtils& InUtils)
{
	InRow.NameContent()
	[
		InPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		SNew(SText3DEditorHorizontalAlignment, InPropertyHandle)
	];
}

void FText3DEditorHorizontalPropertyTypeCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InBuilder, IPropertyTypeCustomizationUtils& InUtils)
{
	
}
