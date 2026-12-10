// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationToolDefines.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::SequenceNavigator
{

class IColorExtension;
class INavigationToolView;
class SNavigationToolTreeRow;

class SNavigationToolColor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNavigationToolColor) {}
	SLATE_END_ARGS()

	virtual ~SNavigationToolColor() override = default;

	void Construct(const FArguments& InArgs
		, const FNavigationToolViewModelPtr& InItem
		, const TSharedRef<INavigationToolView>& InView
		, const TSharedRef<SNavigationToolTreeRow>& InRowWidget);

	FLinearColor GetColorBlockColor() const;

	FSlateColor GetBorderColor() const;
	FLinearColor GetStateColorAndOpacity() const;

	virtual FReply OnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual void OnDragEnter(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent) override;

protected:
	FReply OnColorMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InEvent);

	void OpenColorPickerDialog();

	void OnColorPickerCommitted(const FLinearColor InNewColor);
	void OnColorPickerCancelled(const FLinearColor InNewColor, const FLinearColor InPreviousColor);

	/** @return The item when it is still alive and editable, otherwise an unset pointer */
	FNavigationToolViewModelPtr GetEditableItem() const;

	/** Writes a color to the item's color extension, re-checking editability because color drag-and-drop
	 * and the modeless picker both reach this outside the swatch's enabled state */
	bool TrySetItemColor(const FColor& InColor) const;

	FNavigationToolViewModelWeakPtr WeakItem;

	TWeakPtr<INavigationToolView> WeakView;

	TWeakPtr<SNavigationToolTreeRow> WeakRowWidget;

	mutable FColor ItemColor = FColor();

	bool bIsPressed = false;
};

} // namespace UE::SequenceNavigator
