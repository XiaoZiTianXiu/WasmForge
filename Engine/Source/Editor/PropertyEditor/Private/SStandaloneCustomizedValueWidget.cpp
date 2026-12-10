// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SStandaloneCustomizedValueWidget.h"

#include "DetailCategoryBuilderImpl.h"
#include "IPropertyTypeCustomization.h"
	
void SStandaloneCustomizedValueWidget::Construct( const FArguments& InArgs,
	TSharedPtr<IPropertyTypeCustomization> InCustomizationInterface, TSharedRef<IPropertyHandle> InPropertyHandle)
{
	ParentCategory = InArgs._ParentCategory;
	
	CustomizationInterface = InCustomizationInterface;
	PropertyHandle = InPropertyHandle;
	CustomPropertyWidget = MakeShared<FDetailWidgetRow>();

	CustomizationInterface->CustomizeHeader(InPropertyHandle, *CustomPropertyWidget, *this);

	ChildSlot
	[
		CustomPropertyWidget->ValueWidget.Widget
	];
}

TSharedPtr<FAssetThumbnailPool> SStandaloneCustomizedValueWidget::GetThumbnailPool() const
{
	TSharedPtr<FDetailCategoryImpl> ParentCategoryPinned = ParentCategory.Pin();
	return ParentCategoryPinned.IsValid() ? ParentCategoryPinned->GetParentLayout().GetThumbnailPool() : nullptr;
}
