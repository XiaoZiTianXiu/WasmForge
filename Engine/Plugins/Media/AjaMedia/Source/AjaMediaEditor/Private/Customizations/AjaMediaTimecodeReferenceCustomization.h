// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/MediaIOCustomizationBase.h"

#include "AjaDeviceProvider.h"
#include "Input/Reply.h"

/**
 * Implements a details view customization for the FAjaMediaTimecodeReferenceConfiguration
 */
class FAjaMediaTimecodeReferenceCustomization : public FMediaIOCustomizationBase
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShareable(new FAjaMediaTimecodeReferenceCustomization); }

private:
	virtual TAttribute<FText> GetContentText() override;
	virtual TSharedRef<SWidget> HandleSourceComboButtonMenuContent() override;

	void OnSelectionChanged(FAjaMediaTimecodeReference SelectedItem);
	FReply OnButtonClicked() const;

	TWeakPtr<SWidget> PermutationSelector;
	FAjaMediaTimecodeReference SelectedConfiguration;
};
