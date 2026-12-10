// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/IngestJobSettingsCustomization.h"

#include "UI/SIngestSelectableUnrealEndpoint.h"
#include "IngestManagement/UIngestJobSettings.h"

#include "DetailWidgetRow.h"

FIngestJobSettingsCustomization::FIngestJobSettingsCustomization() = default;
FIngestJobSettingsCustomization::~FIngestJobSettingsCustomization() = default;

TSharedRef<IDetailCustomization> FIngestJobSettingsCustomization::MakeInstance()
{
	return MakeShareable(new FIngestJobSettingsCustomization);
}

void FIngestJobSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	TSharedRef<IPropertyHandle> PropertyHandle = DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UIngestJobSettings, UploadHostName));
	IDetailPropertyRow* PropertyRow = DetailLayout.EditDefaultProperty(PropertyHandle);
	check(PropertyRow);

	if (PropertyRow)
	{
		PropertyRow->CustomWidget()
			.NameContent()
			[
				PropertyHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			[
				SNew(SIngestSelectableUnrealEndpoint)
					.PropertyHandle(PropertyHandle.ToSharedPtr())
			];
	}
}
