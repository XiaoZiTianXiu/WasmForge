// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class FText;
class IPropertyHandle;
class SComboButton;
struct FAssetData;

class SAvaTagCollectionPicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaTagCollectionPicker) {}
		SLATE_EVENT(FSimpleDelegate, OnTagCollectionChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<IPropertyHandle>& InTagCollectionPropertyHandle);

	bool IsOpen() const;

	void SetIsOpen(bool bInIsOpen);

private:
	FText GetTagCollectionTitleText() const;

	FText GetTagCollectionTooltipText() const;

	TSharedRef<SWidget> MakeTagCollectionPicker();

	void OnTagCollectionMenuOpenChanged(bool bInIsOpened);

	DLLEXPORT void OnTagCollectionSelected(const FAssetData& InAssetData);

	void CloseTagCollectionPicker();

	TSharedPtr<IPropertyHandle> TagCollectionPropertyHandle;

	TSharedPtr<SComboButton> TagCollectionPickerButton;

	FSimpleDelegate OnTagCollectionChanged;

	friend class UAvaTagCollectionHelper;
};
