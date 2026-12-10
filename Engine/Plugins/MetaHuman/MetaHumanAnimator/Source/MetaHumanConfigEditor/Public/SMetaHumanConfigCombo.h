// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanConfig.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"
#include "PropertyHandle.h"

#define UE_API METAHUMANCONFIGEDITOR_API



class SMetaHumanConfigCombo : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SMetaHumanConfigCombo)
	{
	}
	SLATE_END_ARGS()

	typedef TSharedPtr<FAssetData> FComboItemType;

	UE_API void Construct(const FArguments& InArgs, EMetaHumanConfigType InMetaHumanConfigType, TObjectPtr<UObject> InPropertyOwner, TSharedPtr<IPropertyHandle> InProperty);

	UE_API TSharedRef<SWidget> MakeWidgetForOption(FComboItemType InOption);

	UE_API void OnSelectionChanged(FComboItemType InNewValue, ESelectInfo::Type);

	UE_API FText GetCurrentItemLabel() const;

	UE_API bool IsEnabled() const;

private:

	TArray<TSharedPtr<FAssetData>> OptionsSource;
	TObjectPtr<UObject> PropertyOwner;
	TSharedPtr<IPropertyHandle> Property;
	TSharedPtr<SComboBox<FComboItemType>> Combo;
};

#undef UE_API
