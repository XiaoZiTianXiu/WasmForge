// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/MediaIOCustomizationBase.h"
#include "MediaIOCoreDefinitions.h"
#include "Misc/Optional.h"
#include "Input/Reply.h"

/**
 * Implements a details view customization for the video timecode configuration.
 */
class FMediaIOVideoTimecodeConfigurationCustomization : public FMediaIOCustomizationBase
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShared<FMediaIOVideoTimecodeConfigurationCustomization>(); }
	
private:
	virtual TAttribute<FText> GetContentText() override;
	virtual TSharedRef<SWidget> HandleSourceComboButtonMenuContent() override;

	void OnSelectionChanged(FMediaIOVideoTimecodeConfiguration SelectedItem);
	FReply OnButtonClicked();
	ECheckBoxState GetAutoCheckboxState() const;
	void SetAutoCheckboxState(ECheckBoxState CheckboxState);
	bool ShowAdvancedColumns(FName ColumnName, const TArray<FMediaIOVideoTimecodeConfiguration>& UniquePermutationsForThisColumn) const;
	bool IsAutoDetected() const;
	void SetIsAutoDetected(bool Value);

private:
	TWeakPtr<SWidget> PermutationSelector;
	FMediaIOVideoTimecodeConfiguration SelectedConfiguration;
	bool bAutoDetectFormat = false;

	/** The saved device when it isn't listed. Its entry in the selector has UnlistedDeviceIdentifier, and Apply saves this device. */
	TOptional<FMediaIODevice> UnlistedDevice;

	/** The identifier of the unlisted saved device's entry in the selector, which no listed device has. */
	int32 UnlistedDeviceIdentifier = INDEX_NONE;
};
