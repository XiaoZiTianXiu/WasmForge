// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "PropertyEditorModule.h"

class SWidget;
class UScriptStruct;

namespace UE::UAF::Editor
{

// Matches UScriptStruct properties with meta = (CustomWidget = "UAFNativeSharedVariablesStruct")
class FNativeSharedVariablesStructPropertyTypeIdentifier : public IPropertyTypeIdentifier
{
	virtual bool IsPropertyTypeCustomized(const IPropertyHandle& InPropertyHandle) const override;
};

// Picks a struct from the native shared variable structs, as the variables outliner does
class FNativeSharedVariablesStructCustomization : public IPropertyTypeCustomization
{
private:
	// IPropertyTypeCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils) override {}

	TSharedRef<SWidget> MakePicker();
	void OnStructPicked(const UScriptStruct* InStruct);
	FText GetValueText() const;

	TSharedPtr<IPropertyHandle> PropertyHandle;
};

}
