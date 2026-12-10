// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RetargetEditor/IKRetargetQualityTierCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOps.h"
#include "RigEditor/IKRigStructViewer.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/StyleColors.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "IKRetargetQualityTierCustomization"

namespace
{
	// Finds the retarget asset being edited: the owner of the op settings in the struct viewer, or the asset itself (ie the profile panel)
	UIKRetargeter* FindRetargetAsset(const TArray<TWeakObjectPtr<UObject>>& InSelectedObjects)
	{
		if (InSelectedObjects.IsEmpty())
		{
			return nullptr;
		}

		UObject* SelectedObject = InSelectedObjects[0].Get();
		if (const UIKRigStructViewer* StructViewer = Cast<UIKRigStructViewer>(SelectedObject))
		{
			SelectedObject = StructViewer->GetStructOwner();
		}
		return Cast<UIKRetargeter>(SelectedObject);
	}
}

bool FIKRetargetQualityTierTypeIdentifier::IsPropertyTypeCustomized(const IPropertyHandle& PropertyHandle) const
{
	// asked about every int property in every details panel, so test the cheap owner pointer first
	const FProperty* Property = PropertyHandle.GetProperty();
	if (!Property || Property->GetOwnerStruct() != FIKRetargetOpSettingsBase::StaticStruct())
	{
		return false;
	}

	const FName PropertyName = Property->GetFName();
	return PropertyName == GET_MEMBER_NAME_CHECKED(FIKRetargetOpSettingsBase, MinTier)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(FIKRetargetOpSettingsBase, MaxTier);
}

void FIKRetargetQualityTierCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	TierProperty = PropertyHandle;

	if (const TSharedPtr<IPropertyUtilities> PropertyUtility = CustomizationUtils.GetPropertyUtilities())
	{
		RetargetAsset = FindRetargetAsset(PropertyUtility->GetSelectedObjects());
	}

	HeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	];

	// without named tiers the tier is just a number (the LOD), so keep the default number entry
	if (!GetQualityTiers())
	{
		HeaderRow
		.ValueContent()
		[
			PropertyHandle->CreatePropertyValueWidget()
		];
		return;
	}

	// the tier numbers are right aligned in a column wide enough for "-1" and two digits, so the labels line up
	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	TierNumberWidth = FontMeasure->Measure(TEXT("-00"), IDetailLayoutBuilder::GetDetailFont()).X;

	RefreshTierOptions();

	HeaderRow
	.ValueContent()
	.MinDesiredWidth(150.f)
	[
		SAssignNew(TierComboBox, SComboBox<TSharedPtr<int32>>)
		.OptionsSource(&TierOptions)
		.OnComboBoxOpening(this, &FIKRetargetQualityTierCustomization::RefreshTierOptions)
		.OnSelectionChanged(this, &FIKRetargetQualityTierCustomization::OnTierSelected)
		.OnGenerateWidget_Lambda([this](TSharedPtr<int32> InTier)
		{
			const int32 Tier = *InTier;
			return MakeTierWidget([Tier]() { return TOptional<int32>(Tier); });
		})
		.ToolTipText(PropertyHandle->GetToolTipText())
		[
			MakeTierWidget([this]() { return GetCurrentTier(); })
		]
	];
}

void FIKRetargetQualityTierCustomization::RefreshTierOptions()
{
	// tiers can be renamed / added on the asset while this row is visible, so rebuild every time
	TierOptions.Reset();
	TierOptions.Add(MakeShared<int32>(INDEX_NONE));
	const TArray<FIKRetargetQualityTier>* QualityTiers = GetQualityTiers();
	const int32 NumTiers = QualityTiers ? QualityTiers->Num() : 0;
	for (int32 TierIndex = 0; TierIndex < NumTiers; ++TierIndex)
	{
		TierOptions.Add(MakeShared<int32>(TierIndex));
	}

	if (!TierComboBox.IsValid())
	{
		return;
	}
	TierComboBox->RefreshOptions();

	// highlight the current value in the list (a Direct selection, which OnTierSelected ignores)
	const TOptional<int32> CurrentTier = GetCurrentTier();
	const TSharedPtr<int32>* CurrentOption = nullptr;
	if (CurrentTier.IsSet())
	{
		CurrentOption = TierOptions.FindByPredicate([&CurrentTier](const TSharedPtr<int32>& InOption) { return *InOption == CurrentTier.GetValue(); });
	}
	if (CurrentOption)
	{
		TierComboBox->SetSelectedItem(*CurrentOption);
	}
	else
	{
		TierComboBox->ClearSelection();
	}
}

void FIKRetargetQualityTierCustomization::OnTierSelected(TSharedPtr<int32> InTier, ESelectInfo::Type InSelectInfo) const
{
	// Direct selections come from code (syncing the list to the current value), not from the user
	if (!InTier.IsValid() || InSelectInfo == ESelectInfo::Direct)
	{
		return;
	}

	// set through the handle so the owning panel's undo / reinitialize callbacks run, same as the number entry
	TierProperty->SetValue(*InTier);
}

TSharedRef<SWidget> FIKRetargetQualityTierCustomization::MakeTierWidget(TFunction<TOptional<int32>()> InGetTier) const
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SBox)
			.MinDesiredWidth(TierNumberWidth)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Text_Lambda([this, InGetTier]() { return GetTierNumberText(InGetTier()); })
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this, InGetTier]() { return GetTierLabelText(InGetTier()); })
			.ColorAndOpacity_Lambda([this, InGetTier]()
			{
				return IsTierUndefined(InGetTier()) ? FStyleColors::Warning : FSlateColor::UseForeground();
			})
			.ToolTipText_Lambda([this, InGetTier]()
			{
				const TArray<FIKRetargetQualityTier>* QualityTiers = GetQualityTiers();
				if (!QualityTiers || !IsTierUndefined(InGetTier()))
				{
					return FText::GetEmpty();
				}
				return FText::Format(
					LOCTEXT("UndefinedTierTooltip", "This asset only defines tiers 0 to {0}, and the quality tier never goes past the last one."),
					FText::AsNumber(QualityTiers->Num() - 1));
			})
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];
}

TOptional<int32> FIKRetargetQualityTierCustomization::GetCurrentTier() const
{
	int32 CurrentTier;
	if (TierProperty->GetValue(CurrentTier) != FPropertyAccess::Success)
	{
		return {}; // multiple values, or not readable
	}
	return CurrentTier;
}

FText FIKRetargetQualityTierCustomization::GetTierNumberText(const TOptional<int32> InTier) const
{
	return InTier.IsSet() ? FText::AsNumber(InTier.GetValue()) : FText::GetEmpty();
}

FText FIKRetargetQualityTierCustomization::GetTierLabelText(const TOptional<int32> InTier) const
{
	if (!InTier.IsSet())
	{
		return LOCTEXT("MultipleValues", "Multiple Values");
	}

	const int32 Tier = InTier.GetValue();
	if (Tier == INDEX_NONE)
	{
		return LOCTEXT("AnyTier", ": Any");
	}

	if (IsTierUndefined(Tier))
	{
		// keep a stale value readable, ie after tiers are removed from the asset
		return LOCTEXT("UndefinedTier", ": (not defined)");
	}

	const FName TierName = (*GetQualityTiers())[Tier].Name;
	return TierName.IsNone() ? FText::GetEmpty() : FText::Format(LOCTEXT("NamedTier", ": {0}"), FText::FromName(TierName));
}

bool FIKRetargetQualityTierCustomization::IsTierUndefined(const TOptional<int32> InTier) const
{
	if (!InTier.IsSet() || InTier.GetValue() == INDEX_NONE)
	{
		return false;
	}
	const TArray<FIKRetargetQualityTier>* QualityTiers = GetQualityTiers();
	return !QualityTiers || !QualityTiers->IsValidIndex(InTier.GetValue());
}

const TArray<FIKRetargetQualityTier>* FIKRetargetQualityTierCustomization::GetQualityTiers() const
{
	const UIKRetargeter* Asset = RetargetAsset.Get();
	if (!Asset || Asset->QualitySettings.QualityTiers.IsEmpty())
	{
		return nullptr;
	}
	return &Asset->QualitySettings.QualityTiers;
}

#undef LOCTEXT_NAMESPACE
