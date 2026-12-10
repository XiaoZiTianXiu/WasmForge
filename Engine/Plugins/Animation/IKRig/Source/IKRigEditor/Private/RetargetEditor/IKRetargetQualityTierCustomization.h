// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IPropertyTypeCustomization.h"
#include "PropertyEditorModule.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"

class SWidget;
class UIKRetargeter;
struct FIKRetargetQualityTier;
template <typename OptionType> class SComboBox;

// Shows an op's MinTier / MaxTier as a combo box of the tiers named in the retarget asset's Quality Settings, so that "1" reads as
// "1: Reduced". Registered for IntProperty and applied only to those two properties (see FIKRetargetQualityTierTypeIdentifier),
// so it shows up inside every op's own detail customization. Falls back to the default number entry when there is no retarget asset
// (ie a profile on an anim node) or the asset defines no tiers (the tier is the LOD).
class FIKRetargetQualityTierCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShared<FIKRetargetQualityTierCustomization>();
	}

	// IPropertyTypeCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override {}
	// IPropertyTypeCustomization interface

private:

	// Rebuilds the combo options from the asset's current tiers and selects the current value (called when the combo opens)
	void RefreshTierOptions();

	// Writes the tier picked by the user back through the property handle
	void OnTierSelected(TSharedPtr<int32> InTier, ESelectInfo::Type InSelectInfo) const;

	// Makes the "1: Reduced" display for a tier: the number right aligned in a fixed column so the labels line up
	TSharedRef<SWidget> MakeTierWidget(TFunction<TOptional<int32>()> InGetTier) const;

	// The current value of the property, unset if there are multiple values
	TOptional<int32> GetCurrentTier() const;

	// The number column ie "1", empty for multiple values
	FText GetTierNumberText(TOptional<int32> InTier) const;

	// The label column ie ": Reduced", ": Any" for -1
	FText GetTierLabelText(TOptional<int32> InTier) const;

	// True for a tier number past the tiers defined on the asset (ie set before the tier list was shortened)
	bool IsTierUndefined(TOptional<int32> InTier) const;

	// The tiers defined on the retarget asset, or null if there is no asset or it defines none
	const TArray<FIKRetargetQualityTier>* GetQualityTiers() const;

	TSharedPtr<IPropertyHandle> TierProperty;
	TWeakObjectPtr<UIKRetargeter> RetargetAsset;
	TArray<TSharedPtr<int32>> TierOptions;
	TSharedPtr<SComboBox<TSharedPtr<int32>>> TierComboBox;
	float TierNumberWidth = 0.f;
};

// Selects the int properties that are shown by FIKRetargetQualityTierCustomization: MinTier / MaxTier of FIKRetargetOpSettingsBase
// (inherited by every op's settings). Kept narrow because the first identifier that claims an int property wins.
class FIKRetargetQualityTierTypeIdentifier : public IPropertyTypeIdentifier
{
public:
	virtual bool IsPropertyTypeCustomized(const IPropertyHandle& PropertyHandle) const override;
};
