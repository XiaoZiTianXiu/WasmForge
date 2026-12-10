// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleEditorColor.h"
#include "Widgets/SCompoundWidget.h"

class ITableRow;
class STableViewBase;
template <typename ItemType> class SListView;

namespace UE::Doodle
{

/** An editor color as an item in the color bar list view */
struct FEditorColorItem
{
	FLinearColor GetColor() const
	{
		return Color.GetColor();
	}

	/** Actual color to represent */
	FDoodleEditorColor Color;

	/** Whether this item's color can ever change (e.g. via a color picker) */
	bool bAllowCustomizing = false;
};

/**
 * Widget displaying the colors in the toolbar.
 * A maximum number of colors defined by UDoodleEditorSettings::MaxColorNum are displayed. 
 */
class SEditorColorBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEditorColorBar) {}
		/** Color to start with. Selects the first preset of that color, or the custom color otherwise. The first preset is selected if unset. */
		SLATE_ARGUMENT(TOptional<FLinearColor>, InitialColor)
		SLATE_EVENT(TDelegate<void(const FDoodleEditorColor&)>, OnColorChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	/** Called to re-gather the available colors and active color */
	void Refresh();

	/** Sets the color to start with as the active color, as the first preset matching it or the custom color otherwise */
	void SetInitialColor(const FLinearColor& InColor);

	bool IsColorActive(TSharedRef<FEditorColorItem> InItem) const;

	/** Called when a new color has been selected as active */
	void OnSelectionChanged(TSharedPtr<FEditorColorItem> InItem, ESelectInfo::Type InSelectInfo);

	/** Sets the given color item as active */
	void SetColorActive(TSharedRef<FEditorColorItem> InItem);

	/** Called to generate the widget for the color block */
	TSharedRef<ITableRow> OnGenerateRow(TSharedRef<FEditorColorItem> InItem, const TSharedRef<STableViewBase>& InOwner);

	/** Opens the color picker for the given color item */
	FReply OpenColorPicker(TWeakPtr<FEditorColorItem> InItemWeak);

	/** List view widget to display the color blocks */
	TSharedPtr<SListView<TSharedRef<FEditorColorItem>>> ColorListView;

	/** All the colors available */
	TArray<TSharedRef<FEditorColorItem>> ColorItems;

	/** Item for the custom color */
	FEditorColorItem CustomColorItem;

	/** Current active color */
	TOptional<FDoodleEditorColor> ActiveColor;

	/** Called when the active color has changed */
	TDelegate<void(const FDoodleEditorColor&)> OnColorChanged;
};

} // UE::Doodle
