// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/MediaIOCustomizationBase.h"
#include "Input/Reply.h"
#include "MediaIOCoreDefinitions.h"
#include "Misc/Optional.h"

#define UE_API MEDIAIOEDITOR_API

/**
 * Implements a details view customization for the FMediaIOConfiguration
 */
class FMediaIOConfigurationCustomization : public FMediaIOCustomizationBase
{
public:
	static UE_API TSharedRef<IPropertyTypeCustomization> MakeInstance();

protected:
	//~ FMediaIOCustomizationBase interface
	virtual void OnCustomizeObjects(const TArray<UObject*>& InCustomizedObjects) override;

private:
	UE_API virtual TAttribute<FText> GetContentText() override;
	UE_API virtual TSharedRef<SWidget> HandleSourceComboButtonMenuContent() override;

	UE_API ECheckBoxState GetAutoCheckboxState() const;
	UE_API void SetAutoCheckboxState(ECheckBoxState CheckboxState);
	UE_API void OnSelectionChanged(FMediaIOConfiguration SelectedItem);
	UE_API FReply OnButtonClicked();
	UE_API bool ShowAdvancedColumns(FName ColumnName, const TArray<FMediaIOConfiguration>& UniquePermutationsForThisColumn) const;
	UE_API bool IsAutoDetected() const;
	UE_API void SetIsAutoDetected(bool Value);

private:
	TWeakPtr<SWidget> PermutationSelector;
	FMediaIOConfiguration SelectedConfiguration;
	bool bAutoDetectFormat = false;

	/** The saved device when it isn't listed. Its entry in the selector has UnlistedDeviceIdentifier, and Apply saves this device. */
	TOptional<FMediaIODevice> UnlistedDevice;

	/** The identifier of the unlisted saved device's entry in the selector, which no listed device has. */
	int32 UnlistedDeviceIdentifier = INDEX_NONE;
	/** List of customized objects. */
	TArray<TWeakObjectPtr<UObject>> Objects;
};

#undef UE_API
