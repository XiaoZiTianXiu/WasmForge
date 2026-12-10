// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTagTagMapBuilder.h"
#include "AvaTag.h"
#include "AvaTagElementHelper.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

FAvaTagTagMapBuilder::FAvaTagTagMapBuilder(const TSharedRef<IPropertyHandle>& InMapProperty)
	: FAvaTagMapBuilder(InMapProperty)
	, TagElementHelper(MakeShared<FAvaTagElementHelper>())
{
}

void FAvaTagTagMapBuilder::GenerateChildContent(IDetailChildrenBuilder& InChildrenBuilder)
{
	ForEachChildProperty(
		[&InChildrenBuilder, this](const TSharedRef<IPropertyHandle>& InChildHandle)
		{
			TSharedPtr<IPropertyHandle> TagNameHandle = InChildHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAvaTag, TagName));
			check(TagNameHandle.IsValid());

			InChildrenBuilder.AddProperty(InChildHandle)
				.CustomWidget(/*bShowChildren*/false)
				.WholeRowContent()
				.HAlign(HAlign_Left)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.MinDesiredWidth(150.f)
						[
							TagNameHandle->CreatePropertyValueWidget()
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.HAlign(HAlign_Right)
					.VAlign(VAlign_Center)
					[
						TagElementHelper->CreatePropertyButtonsWidget(InChildHandle)
					]
				];
		});
}
