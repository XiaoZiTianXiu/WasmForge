// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class IPropertyHandle;
class UDynamicMaterialInstance;
class UDynamicMaterialModel;

class SAvaDynamicMaterialWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaDynamicMaterialWidget) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedRef<IPropertyHandle> InPropertyHandle);

protected:
	TSharedPtr<IPropertyHandle> PropertyHandle;

	UObject* GetAsset() const;
	void SetAsset(UObject* NewAsset);

	UDynamicMaterialInstance* GetDynamicMaterialInstance() const;
	void SetDynamicMaterialInstance(UDynamicMaterialInstance* NewInstance);

	FReply OnButtonClicked();
	FReply CreateDynamicMaterialInstance();
	FReply ClearDynamicMaterialInstance();
	FReply OpenDynamicMaterialInstanceTab();

	EVisibility GetButtonVisibility() const;
	EVisibility GetPickerVisibility() const;
	FString GetAssetPath() const;
	void OnAssetChanged(const FAssetData& AssetData);
};
