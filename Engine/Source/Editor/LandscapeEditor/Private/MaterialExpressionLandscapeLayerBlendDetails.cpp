// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialExpressionLandscapeLayerBlendDetails.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Materials/MaterialExpressionLandscapeLayerBlend.h"
#include "PropertyHandle.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MaterialExpressionLandscapeLayerBlendDetails"

TSharedRef<IDetailCustomization> FMaterialExpressionLandscapeLayerBlendDetails::MakeInstance()
{
	return MakeShareable(new FMaterialExpressionLandscapeLayerBlendDetails);
}

void FMaterialExpressionLandscapeLayerBlendDetails::CustomizeDetails( IDetailLayoutBuilder& DetailLayout )
{
	LegacyBlendBehaviorHandle = DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UMaterialExpressionLandscapeLayerBlend, LegacyBlendBehavior));
	DetailLayout.HideProperty(LegacyBlendBehaviorHandle);

	// Customize the LegacyBlendBehavior property to make it look/act like a checkbox if the CVar allows to expose it
	if (UMaterialExpressionLandscapeLayerBlend::IsLegacyBlendBehaviorUserOverridable())
	{
		CustomizedObjects = DetailLayout.GetObjectsOfTypeBeingCustomized<UMaterialExpressionLandscapeLayerBlend>();

		IDetailCategoryBuilder& Category = DetailLayout.EditCategory(LegacyBlendBehaviorHandle->GetDefaultCategoryName());
		Category.AddCustomRow(LOCTEXT("UseLegacyBlendBehaviorFilterString", "Use Legacy Blend Behavior"), /*bForAdvanced = */true)
			.NameContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(LOCTEXT("UseLegacyBlendBehaviorName", "Use Legacy Blend Behavior"))
				.ToolTipText(LegacyBlendBehaviorHandle->GetToolTipText())
			]
			.ValueContent()
			[
				SNew(SCheckBox)
				.ToolTipText(LegacyBlendBehaviorHandle->GetToolTipText())
				.IsChecked(this, &FMaterialExpressionLandscapeLayerBlendDetails::IsUseLegacyBlendBehaviorChecked)
				.OnCheckStateChanged(this, &FMaterialExpressionLandscapeLayerBlendDetails::OnUseLegacyBlendBehaviorCheckStateChanged)
			];
	}
}

ECheckBoxState FMaterialExpressionLandscapeLayerBlendDetails::IsUseLegacyBlendBehaviorChecked() const
{
	TOptional<bool> Value;
	for (const TWeakObjectPtr<UMaterialExpressionLandscapeLayerBlend>& Object : CustomizedObjects)
	{
		if (const UMaterialExpressionLandscapeLayerBlend* Expression = Object.Get())
		{
			const bool bUseLegacyBlendBehavior = Expression->UseLegacyBlendBehavior();
			if (Value.IsSet() && (Value.GetValue() != bUseLegacyBlendBehavior))
			{
				return ECheckBoxState::Undetermined;
			}
			Value = bUseLegacyBlendBehavior;
		}
	}

	if (!Value.IsSet())
	{
		return ECheckBoxState::Undetermined;
	}

	return Value.GetValue() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void FMaterialExpressionLandscapeLayerBlendDetails::OnUseLegacyBlendBehaviorCheckStateChanged(ECheckBoxState InNewState)
{
	if (InNewState == ECheckBoxState::Undetermined)
	{
		return;
	}

	const ELandscapeLayerBlendLegacyBehavior NewValue = (InNewState == ECheckBoxState::Checked) ? ELandscapeLayerBlendLegacyBehavior::UseLegacy : ELandscapeLayerBlendLegacyBehavior::UseNew;
	LegacyBlendBehaviorHandle->SetValue(static_cast<uint8>(NewValue));
}

#undef LOCTEXT_NAMESPACE
