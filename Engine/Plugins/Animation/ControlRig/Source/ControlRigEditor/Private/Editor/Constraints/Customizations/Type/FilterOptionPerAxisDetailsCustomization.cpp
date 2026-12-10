// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FilterOptionPerAxisDetailsCustomization.h"

#include "Constraint.h"
#include "DetailWidgetRow.h"
#include "PropertyHandle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FilterOptionPerAxisDetails"

namespace UE::ControlRigEditor::FilterOptionPerAxisDetail
{
static TSharedRef<SWidget> MakeAxisCell(const TSharedRef<IPropertyHandle>& InAxisHandle, const FText& InLabel)
{
	return SNew(SHorizontalBox)

		+SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 4.f, 0.f)
		[
			SNew(STextBlock)
			.Text(InLabel)
		]

		+SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			InAxisHandle->CreatePropertyValueWidget(false)
		];
}
}

namespace UE::ControlRigEditor
{
TSharedRef<IPropertyTypeCustomization> FFilterOptionPerAxisDetailsCustomization::MakeInstance()
{
	return MakeShared<FFilterOptionPerAxisDetailsCustomization>();
}

void FFilterOptionPerAxisDetailsCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// GET_MEMBER_NAME_CHECKED needs a literal member, so the three axes are fetched explicitly rather than looped.
	const TSharedPtr<IPropertyHandle> AxisXHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFilterOptionPerAxis, bX));
	const TSharedPtr<IPropertyHandle> AxisYHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFilterOptionPerAxis, bY));
	const TSharedPtr<IPropertyHandle> AxisZHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFilterOptionPerAxis, bZ));
	if (!AxisXHandle.IsValid() || !AxisYHandle.IsValid() || !AxisZHandle.IsValid())
	{
		return;
	}

	using namespace FilterOptionPerAxisDetail;

	HeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		SNew(SHorizontalBox)

		+SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.f, 0.f, 12.f, 0.f)
		[
			MakeAxisCell(AxisXHandle.ToSharedRef(), LOCTEXT("AxisX", "X"))
		]

		+SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.f, 0.f, 12.f, 0.f)
		[
			MakeAxisCell(AxisYHandle.ToSharedRef(), LOCTEXT("AxisY", "Y"))
		]

		+SHorizontalBox::Slot()
		.AutoWidth()
		[
			MakeAxisCell(AxisZHandle.ToSharedRef(), LOCTEXT("AxisZ", "Z"))
		]
	];
}

void FFilterOptionPerAxisDetailsCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// The X / Y / Z row is the entire editor for this struct; the bX / bY / bZ sub-rows are intentionally hidden
	// so the struct collapses to a single row with no disclosure arrow.
}
}

#undef LOCTEXT_NAMESPACE
