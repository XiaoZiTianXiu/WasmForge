// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogWidgetRefCustomization.h"
#include "NavLogUI.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyHandle.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NavLogWidgetRefCustomization"

TSharedRef<IPropertyTypeCustomization> FNavLogWidgetRefCustomization::MakeInstance()
{
	return MakeShared<FNavLogWidgetRefCustomization>();
}

void FNavLogWidgetRefCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& Utils)
{
	FString ClassName, DebugName, WidgetId;
	if (TSharedPtr<IPropertyHandle> H = PropertyHandle->GetChildHandle("ClassName")) { H->GetValue(ClassName); }
	if (TSharedPtr<IPropertyHandle> H = PropertyHandle->GetChildHandle("DebugName")) { H->GetValue(DebugName); }
	if (TSharedPtr<IPropertyHandle> H = PropertyHandle->GetChildHandle("WidgetId"))  { H->GetValue(WidgetId); }

	const FString SummaryStr = NavLogUI::WidgetRefSummary(ClassName, DebugName);
	const FText Summary = FText::FromString(SummaryStr);
	const FText Tip = WidgetId.IsEmpty()
		? Summary
		: FText::FromString(FString::Printf(TEXT("%s\nid: %s"), *SummaryStr, *WidgetId));

	HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(200.0f)
		[
			SNew(STextBlock)
			.Text(Summary)
			.ToolTipText(Tip)
			.Font(IPropertyTypeCustomizationUtils::GetRegularFont())
		];
}

void FNavLogWidgetRefCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& Utils)
{
	// Keep the raw fields available (expandable) beneath the one-line summary.
	uint32 NumChildren = 0;
	PropertyHandle->GetNumChildren(NumChildren);
	for (uint32 i = 0; i < NumChildren; ++i)
	{
		if (TSharedPtr<IPropertyHandle> Child = PropertyHandle->GetChildHandle(i))
		{
			ChildBuilder.AddProperty(Child.ToSharedRef());
		}
	}
}

#undef LOCTEXT_NAMESPACE
