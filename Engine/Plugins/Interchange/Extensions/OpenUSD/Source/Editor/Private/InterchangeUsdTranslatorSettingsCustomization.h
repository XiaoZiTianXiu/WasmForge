// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "IDetailCustomization.h"
#include "Widgets/Input/SComboBox.h"

class UInterchangeUsdTranslatorSettings;
class IDetailLayoutBuilder;

class FInterchangeUsdTranslatorSettingsCustomization : public IDetailCustomization
{
public:
	FInterchangeUsdTranslatorSettingsCustomization();
	static TSharedRef<IDetailCustomization> MakeInstance();

	// IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;
	// End of IDetailCustomization interface

private:

	// Structure to hold onto the different lambdas created during the customization
	// need to use beyond the life time of the FInterchangeUsdTranslatorSettingsCustomization
	// Otherwise, if FInterchangeUsdTranslatorSettingsCustomization is temporarily used to
	// fill up a shared IDetailLayoutBuilder then deleted, those data become stale.
	struct FCustomizationContext
	{
		TWeakObjectPtr<UInterchangeUsdTranslatorSettings> CurrentOptions;
		TArray<TSharedPtr<FString>> MaterialPurposeComboBoxItems;
	};
};

#endif	  // WITH_EDITOR
