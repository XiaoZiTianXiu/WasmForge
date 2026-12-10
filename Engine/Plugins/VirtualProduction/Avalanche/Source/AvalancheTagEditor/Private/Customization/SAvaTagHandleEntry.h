// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTagHandle.h"
#include "Delegates/Delegate.h"
#include "Widgets/SCompoundWidget.h"

enum class ECheckBoxState : uint8;

class SAvaTagHandleEntry : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaTagHandleEntry) {}
		SLATE_ARGUMENT(bool, ShowCheckBox)
		SLATE_ATTRIBUTE(bool, IsSelected)
		SLATE_EVENT(TDelegate<void(const FAvaTagHandle&, bool)>, OnSelectionChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FAvaTagHandle& InTagHandle);

private:
	//~ Begin SWidget
	virtual FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	//~ End SWidget

	FText GetTagText() const;

	ECheckBoxState GetCheckState() const;

	void OnCheckStateChanged(ECheckBoxState InState);

	TAttribute<bool> IsSelected;

	TDelegate<void(const FAvaTagHandle&, bool)> OnSelectionChanged;

	FAvaTagHandle TagHandle;

	bool bIsPressed = true;
};
