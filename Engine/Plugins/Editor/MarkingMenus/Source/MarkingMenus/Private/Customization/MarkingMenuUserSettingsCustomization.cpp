// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customization/MarkingMenuUserSettingsCustomization.h"

#include "Customization/SMarkingMenuCustomizationPanel.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Internationalization/Internationalization.h"
#include "MarkingMenuSettings.h"
#include "Misc/AssertionMacros.h"
#include "UObject/NameTypes.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

#define LOCTEXT_NAMESPACE "MarkingMenuUserSettingsCustomization"

TSharedRef<IDetailCustomization> FMarkingMenuUserSettingsCustomization::MakeInstance()
{
	return MakeShared<FMarkingMenuUserSettingsCustomization>();
}

void FMarkingMenuUserSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// The arrays stay the saved data; the panel edits them, so showing them raw as well would offer two editors for one value.
	DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UMarkingMenuUserSettings, Menus));
	DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UMarkingMenuUserSettings, CustomMenus));
	DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UMarkingMenuUserSettings, Triggers));

	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory("Customization", LOCTEXT("CustomizationCategory", "Menus"));
	Category.AddCustomRow(LOCTEXT("PanelFilterText", "Marking Menus Customization"))
		.WholeRowContent()
		[
			SNew(SMarkingMenuCustomizationPanel)
		];
}

#undef LOCTEXT_NAMESPACE
