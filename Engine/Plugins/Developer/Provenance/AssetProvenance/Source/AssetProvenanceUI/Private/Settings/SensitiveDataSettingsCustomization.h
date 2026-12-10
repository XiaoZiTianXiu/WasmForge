// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class IPropertyHandle;
template<typename OptionType> class SComboBox;

namespace UE::AssetProvenanceUI
{
/** Lets FAssetProvenance_SensitiveDataSettings::StorageService be picked from the registered storage services rather than typed. */
class FSensitiveDataSettingsCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	//~ Begin IPropertyTypeCustomization Interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InUtils) override;
	//~ End IPropertyTypeCustomization Interface

private:

	/** None, then every registered service. Read again each time the combo opens, so services registered later show up. */
	TArray<FName> Options;

	TSharedPtr<SComboBox<FName>> ComboBox;

	void AddStorageServiceRow(IDetailChildrenBuilder& InChildBuilder, const TSharedRef<IPropertyHandle>& InStorageServiceHandle);
};
}
