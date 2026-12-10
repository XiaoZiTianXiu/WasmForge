// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRCControllerIdCustomization.h"
#include "AvaRCControllerId.h"
#include "DetailWidgetRow.h"
#include "Widgets/SAvaRCControllerPicker.h"
#include "Widgets/SBoxPanel.h"

TSharedRef<IPropertyTypeCustomization> FAvaRCControllerIdCustomization::MakeInstance()
{
	return MakeShared<FAvaRCControllerIdCustomization>();
}

void FAvaRCControllerIdCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	TSharedPtr<IPropertyHandle> NamePropertyHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAvaRCControllerId, Name));
	check(NamePropertyHandle);

	InHeaderRow
		.NameContent()
		[
			InPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Fill)
			.FillWidth(1.f)
			[
				SNew(SAvaRCControllerPicker, InPropertyHandle)
			]
		];
}
