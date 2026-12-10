// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Views/STableViewBase.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SListView.h"

class SMenuAnchor;

/** The set of destination presets shown in the dropdown, as (value, path) pairs. */
using FDestinationPresetArray = TArray<TPair<FString, FString>>;

/** Returns the (value, path) presets to populate the dropdown with. Called fresh on each open. */
DECLARE_DELEGATE_RetVal(FDestinationPresetArray, FOnGetDestinationPresets)

/**
 * An editable combobox for the build Destination field.
 *
 * Presents as a single combobox: a freely-editable text box with a preset list anchored
 * directly beneath it (width-matched). The list is summoned only via the dropdown arrow, and
 * filters as the user types (case-insensitive match on either the preset value or its path).
 * Selecting a row commits that preset's value; the user may also type any value and commit it
 * directly. When AutoSelectLabel is set, a trailing row with that label commits an empty value.
 */
class SDestinationComboBox : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDestinationComboBox)
		: _HintText()
		, _Text()
	{}
		/** Hint text shown when the box is empty (typically the default destination). */
		SLATE_ATTRIBUTE(FText, HintText)

		/** The current committed value to display. */
		SLATE_ATTRIBUTE(FText, Text)

		/** Called when a value is committed, whether typed or chosen from the list. */
		SLATE_EVENT(FOnTextCommitted, OnTextCommitted)

		/** Supplies the preset list; invoked fresh each time the dropdown opens. */
		SLATE_EVENT(FOnGetDestinationPresets, OnGetPresets)

		/** When set, a final row with this label is shown that commits an empty value (clears the field). */
		SLATE_ARGUMENT(FText, AutoSelectLabel)
	SLATE_END_ARGS()

	SDestinationComboBox();
	virtual ~SDestinationComboBox();

	void Construct(const FArguments& InArgs);

	// SWidget overrides
	virtual bool SupportsKeyboardFocus() const override;

private:
	struct FPresetItem
	{
		FString Value;
		FString Path;
		/** True for the synthetic trailing row that clears the field (e.g. "Auto-selection"). */
		bool bIsAutoSelect = false;
	};

	/** Fetches presets via the delegate, (re)builds the (unfiltered) list and opens the popup. */
	void OpenMenu();
	void CloseMenu();
	/** Rebuilds FilteredItems from AllItems using the given filter and refreshes the list view. */
	void RefreshFilter(const FString& FilterText);
	void FocusTextBox();

	FReply HandleArrowClicked();
	void HandleTextChanged(const FText& InText);
	void HandleTextCommitted(const FText& InText, ETextCommit::Type CommitInfo);
	TSharedRef<ITableRow> HandleGenerateRow(TSharedPtr<FPresetItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void HandleSelectionChanged(TSharedPtr<FPresetItem> Item, ESelectInfo::Type SelectInfo);
	void OnGlobalFocusChanging(const FFocusEvent& FocusEvent, const FWeakWidgetPath& OldFocusedWidgetPath, const TSharedPtr<SWidget>& OldFocusedWidget, const FWidgetPath& NewFocusedWidgetPath, const TSharedPtr<SWidget>& NewFocusedWidget);

	TSharedPtr<SMenuAnchor> MenuAnchor;
	TSharedPtr<SEditableTextBox> TextBox;
	TSharedPtr<SListView<TSharedPtr<FPresetItem>>> ListView;
	/** The widget wrapping the popup content; used to test focus containment. */
	TSharedPtr<SWidget> MenuContentBox;

	TArray<TSharedPtr<FPresetItem>> AllItems;
	TArray<TSharedPtr<FPresetItem>> FilteredItems;

	/** Label for the trailing clear-the-field row; empty disables it. */
	FText AutoSelectLabel;
	/** The synthetic trailing item (created when AutoSelectLabel is set); always appended last. */
	TSharedPtr<FPresetItem> AutoSelectItem;

	/** Guards re-entrancy while committing a row selection (suppresses focus-loss/text-changed handling). */
	bool bSelectingFromList = false;

	FOnTextCommitted OnTextCommittedDelegate;
	FOnGetDestinationPresets OnGetPresetsDelegate;
};
