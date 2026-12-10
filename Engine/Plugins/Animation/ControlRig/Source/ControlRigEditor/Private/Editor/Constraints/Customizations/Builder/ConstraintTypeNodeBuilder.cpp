// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintTypeNodeBuilder.h"

#include "DetailWidgetRow.h"
#include "DetailLayoutBuilder.h"
#include "Editor/Constraints/Data/ConstraintInfo.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "TransformConstraintTypeCustomization"

namespace UE::ControlRigEditor
{
FConstraintTypeNodeBuilder::FConstraintTypeNodeBuilder(TSharedPtr<IPropertyHandle> InTypeHandle)
	: TypeHandle(InTypeHandle)
{}

FName FConstraintTypeNodeBuilder::GetName() const
{
	if (TypeHandle.IsValid())
	{
		if (const FProperty* Property = TypeHandle->GetProperty())
		{
			return Property->GetFName();
		}
	}
	return NAME_None;
}

void FConstraintTypeNodeBuilder::GenerateHeaderRowContent(FDetailWidgetRow& WidgetRow)
{
	TSharedRef<SSegmentedControl<ETransformConstraintType>> TypePanel =
		SNew(SSegmentedControl<ETransformConstraintType>)
		.Value(this, &FConstraintTypeNodeBuilder::GetActiveType)
		.OnValueChanged(this, &FConstraintTypeNodeBuilder::OnTypeChanged);

	// One icon button per constraint type, using the same brushes the constraints UI uses elsewhere.
	const UEnum* TypeEnum = StaticEnum<ETransformConstraintType>();
	const auto AddConstraint = [TypeEnum, &TypePanel](ETransformConstraintType Type)
	{
		const int32 Index = TypeEnum->GetIndexByValue(static_cast<int64>(Type));

		TypePanel->AddSlot(Type)
		.Icon(FConstraintInfo::GetBrush(static_cast<uint8>(Type)))
		.ToolTip(TypeEnum->GetDisplayNameTextByIndex(Index));
	};
	
	static_assert(static_cast<int32>(ETransformConstraintType::Count) == 5, "Update this location");
	// Feedback was that Parent should be first as that is the mostly used. In the future, we can consider making this a user option.
	AddConstraint(ETransformConstraintType::Parent);
	AddConstraint(ETransformConstraintType::Translation);
	AddConstraint(ETransformConstraintType::Rotation);
	AddConstraint(ETransformConstraintType::Scale);
	AddConstraint(ETransformConstraintType::LookAt);

	TypePanel->RebuildChildren();

	WidgetRow
	.NameContent()
	[
		TypeHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MaxDesiredWidth(0)
	[
		TypePanel
	]
	.FilterString(TypeHandle->GetPropertyDisplayName());
}

ETransformConstraintType FConstraintTypeNodeBuilder::GetActiveType() const
{
	if (TypeHandle.IsValid())
	{
		uint8 TypeByte = 0;
		if (TypeHandle->GetValue(TypeByte) == FPropertyAccess::Success)
		{
			return static_cast<ETransformConstraintType>(TypeByte);
		}
	}
	return ETransformConstraintType::Parent;
}

void FConstraintTypeNodeBuilder::OnTypeChanged(ETransformConstraintType InType)
{
	if (TypeHandle.IsValid())
	{
		TypeHandle->SetValue(static_cast<uint8>(InType));
	}
}
}

#undef LOCTEXT_NAMESPACE