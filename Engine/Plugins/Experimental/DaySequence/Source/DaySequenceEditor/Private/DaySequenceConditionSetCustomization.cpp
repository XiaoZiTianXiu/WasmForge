// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DaySequenceConditionSetCustomization.h"

#include "DetailWidgetRow.h"
#include "EditableDaySequenceConditionSet.h" // IWYU pragma: keep
#include "PropertyHandle.h"
#include "SDaySequenceConditionSetCombo.h"
#include "Widgets/Layout/SBox.h"

#define LOCTEXT_NAMESPACE "FDaySequenceTrackConditionSetCustomization"

TSharedRef<IPropertyTypeCustomization> FDaySequenceConditionSetCustomization::MakeInstance()
{
	return MakeShareable(new FDaySequenceConditionSetCustomization);
}

void FDaySequenceConditionSetCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	HeaderRow
	.NameContent()
	[
		StructPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.VAlign(VAlign_Center)
	[
		SNew(SBox)
		[
			SNew(SDaySequenceConditionSetCombo)
			.StructPropertyHandle(StructPropertyHandle)
		]
	];
}

void FDaySequenceConditionSetCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{}

#undef LOCTEXT_NAMESPACE
