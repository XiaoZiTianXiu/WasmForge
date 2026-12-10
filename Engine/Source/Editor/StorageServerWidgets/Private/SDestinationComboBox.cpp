// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDestinationComboBox.h"

#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMenuAnchor.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "StorageServerBuild"

SDestinationComboBox::SDestinationComboBox()
{
}

SDestinationComboBox::~SDestinationComboBox()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnFocusChanging().RemoveAll(this);
	}
}

void SDestinationComboBox::Construct(const FArguments& InArgs)
{
	OnTextCommittedDelegate = InArgs._OnTextCommitted;
	OnGetPresetsDelegate = InArgs._OnGetPresets;

	AutoSelectLabel = InArgs._AutoSelectLabel;
	if (!AutoSelectLabel.IsEmpty())
	{
		AutoSelectItem = MakeShared<FPresetItem>();
		AutoSelectItem->bIsAutoSelect = true; // empty Value: selecting it clears the field
	}

	// Used to keep the field flush against the dropdown arrow so the two read as one control.
	const FComboButtonStyle& ComboButtonStyle = FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton");

	FSlateApplication::Get().OnFocusChanging().AddSP(this, &SDestinationComboBox::OnGlobalFocusChanging);

	ChildSlot
	[
		SAssignNew(MenuAnchor, SMenuAnchor)
		.Placement(MenuPlacement_ComboBox) // popup width-matches the anchor and sits directly below it
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(TextBox, SEditableTextBox)
				.OverflowPolicy(ETextOverflowPolicy::MiddleEllipsis)
				.MinDesiredWidth(200.0f)
				.RevertTextOnEscape(true)
				.HintText(InArgs._HintText)
				.Text(InArgs._Text)
				.OnTextChanged(this, &SDestinationComboBox::HandleTextChanged)
				.OnTextCommitted(this, &SDestinationComboBox::HandleTextCommitted)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.IsFocusable(false) // do not steal keyboard focus from the text box when toggling
				// Fire on mouse-down (like SComboButton) so the open/close decision happens in the
				// same tick as the popup's click-outside dismissal; otherwise ShouldOpenDueToClick()
				// (which only flags dismissal for one tick) would re-open the list on mouse-up.
				.ClickMethod(EButtonClickMethod::MouseDown)
				.ContentPadding(FMargin(2.0f, 0.0f))
				.ToolTipText(LOCTEXT("DestinationComboBox_ArrowTooltip", "Show destination presets"))
				.OnClicked(this, &SDestinationComboBox::HandleArrowClicked)
				[
					SNew(SImage)
					.Image(&ComboButtonStyle.DownArrowImage)
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		]
		.MenuContent
		(
			SAssignNew(MenuContentBox, SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("Menu.Background"))
			.Padding(FMargin(2.0f))
			[
				SNew(SBox)
				.MaxDesiredHeight(250.0f)
				// Force the popup to the field's width so long "<value> (<path>)" rows ellipsize
				// rather than ballooning the popup (and so the width is stable on the first open).
				.WidthOverride_Lambda([this]()
				{
					const float FieldWidth = MenuAnchor.IsValid() ? MenuAnchor->GetCachedGeometry().GetLocalSize().X : 0.0f;
					return FOptionalSize(FieldWidth > 1.0f ? FieldWidth : 200.0f);
				})
				[
					SNew(SVerticalBox)

					// Shown when no real presets match. The Auto-selection row (if any) is always
					// present below, so this message reflects the real-preset count, not total rows.
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(LOCTEXT("BuildSelection_DestinationNoPresets", "No matching presets"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.Margin(FMargin(8.0f, 4.0f))
						.Visibility_Lambda([this]()
						{
							const int32 RealItemCount = FilteredItems.Num() - (AutoSelectItem.IsValid() ? 1 : 0);
							return RealItemCount <= 0 ? EVisibility::Visible : EVisibility::Collapsed;
						})
					]

					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SAssignNew(ListView, SListView<TSharedPtr<FPresetItem>>)
						.ListItemsSource(&FilteredItems)
						.SelectionMode(ESelectionMode::Single)
						.OnGenerateRow(this, &SDestinationComboBox::HandleGenerateRow)
						.OnSelectionChanged(this, &SDestinationComboBox::HandleSelectionChanged)
					]
				]
			]
		)
	];
}

bool SDestinationComboBox::SupportsKeyboardFocus() const
{
	return true;
}

void SDestinationComboBox::OpenMenu()
{
	AllItems.Reset();

	if (OnGetPresetsDelegate.IsBound())
	{
		const FDestinationPresetArray Presets = OnGetPresetsDelegate.Execute();
		AllItems.Reserve(Presets.Num());
		for (const TPair<FString, FString>& Preset : Presets)
		{
			TSharedPtr<FPresetItem> Item = MakeShared<FPresetItem>();
			Item->Value = Preset.Key;
			Item->Path = Preset.Value;
			AllItems.Add(MoveTemp(Item));
		}
	}

	// The arrow always opens the full (unfiltered) list; typing thereafter filters it.
	RefreshFilter(FString());

	// Start with no row selected/highlighted. SListView (Single mode) only fires OnSelectionChanged
	// when the selection actually changes, so if a row were pre-selected, clicking it would be a
	// no-op and the list wouldn't dismiss. Clearing here guarantees the first click on any row is a
	// real selection change that commits and closes the list.
	if (ListView.IsValid())
	{
		ListView->ClearSelection();
	}

	MenuAnchor->SetIsOpen(true, /*bFocusMenu=*/false); // keep the text box focused while the list is shown
}

void SDestinationComboBox::CloseMenu()
{
	if (MenuAnchor.IsValid())
	{
		MenuAnchor->SetIsOpen(false);
	}
}

void SDestinationComboBox::RefreshFilter(const FString& FilterText)
{
	FilteredItems.Reset();

	if (FilterText.IsEmpty())
	{
		FilteredItems = AllItems;
	}
	else
	{
		for (const TSharedPtr<FPresetItem>& Item : AllItems)
		{
			// Case-insensitive (FString::Contains defaults to IgnoreCase) match on value or path.
			if (Item->Value.Contains(FilterText) || Item->Path.Contains(FilterText))
			{
				FilteredItems.Add(Item);
			}
		}
	}

	// The clear-the-field row always appears last, regardless of the filter.
	if (AutoSelectItem.IsValid())
	{
		FilteredItems.Add(AutoSelectItem);
	}

	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

void SDestinationComboBox::FocusTextBox()
{
	if (!TextBox.IsValid())
	{
		return;
	}

	FWidgetPath TextBoxPath;
	FSlateApplication::Get().GeneratePathToWidgetUnchecked(TextBox.ToSharedRef(), TextBoxPath);
	if (TextBoxPath.IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(TextBoxPath, EFocusCause::SetDirectly);
	}
}

FReply SDestinationComboBox::HandleArrowClicked()
{
	// Use ShouldOpenDueToClick() rather than IsOpen(): when the list is open, clicking the arrow
	// (which is outside the popup window) dismisses the popup on mouse-down before this OnClicked
	// fires, so IsOpen() is already false. ShouldOpenDueToClick() accounts for that same-click
	// dismissal so the arrow toggles correctly instead of re-opening.
	if (MenuAnchor->ShouldOpenDueToClick())
	{
		OpenMenu();
		FocusTextBox();
	}
	else
	{
		CloseMenu();
	}

	return FReply::Handled();
}

void SDestinationComboBox::HandleTextChanged(const FText& InText)
{
	if (bSelectingFromList)
	{
		return; // text was set by a row selection, not user typing
	}

	// Only filter the list while it is already open; typing never opens it. The list is summoned
	// exclusively via the dropdown arrow.
	if (MenuAnchor->IsOpen())
	{
		RefreshFilter(InText.ToString());
	}
}

void SDestinationComboBox::HandleTextCommitted(const FText& InText, ETextCommit::Type CommitInfo)
{
	if (bSelectingFromList)
	{
		return; // the selection handler performs the commit
	}

	switch (CommitInfo)
	{
	case ETextCommit::OnEnter:
		OnTextCommittedDelegate.ExecuteIfBound(InText, CommitInfo);
		CloseMenu();
		break;

	case ETextCommit::OnUserMovedFocus:
		// Commit only when the menu is closed. While it is open this focus loss is either a row
		// click (HandleSelectionChanged commits the row value) or a click outside the control
		// (OnGlobalFocusChanging closes the menu first, so this then runs with the menu closed and
		// is the single path that commits the typed text).
		if (!MenuAnchor->IsOpen())
		{
			OnTextCommittedDelegate.ExecuteIfBound(InText, CommitInfo);
		}
		break;

	case ETextCommit::OnCleared:
		CloseMenu();
		break;

	default:
		OnTextCommittedDelegate.ExecuteIfBound(InText, CommitInfo);
		break;
	}
}

TSharedRef<ITableRow> SDestinationComboBox::HandleGenerateRow(TSharedPtr<FPresetItem> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	if (Item->bIsAutoSelect)
	{
		// The trailing clear-the-field row, shown with its configured label (e.g. "Auto-selection").
		return SNew(STableRow<TSharedPtr<FPresetItem>>, OwnerTable)
			.ToolTipText(LOCTEXT("DestinationComboBox_AutoSelectTooltip", "Clear the destination to use the automatically computed default"))
			[
				SNew(STextBlock)
				.Text(AutoSelectLabel)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			];
	}

	// Display each row as "<value>  (<path>)".
	const FText RowText = FText::FromString(FString::Printf(TEXT("%s  (%s)"), *Item->Value, *Item->Path));

	return SNew(STableRow<TSharedPtr<FPresetItem>>, OwnerTable)
		.ToolTipText(FText::FromString(Item->Path))
		[
			SNew(STextBlock)
			.Text(RowText)
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.HighlightText_Lambda([this]()
			{
				return TextBox.IsValid() ? TextBox->GetText() : FText::GetEmpty();
			})
		];
}

void SDestinationComboBox::HandleSelectionChanged(TSharedPtr<FPresetItem> Item, ESelectInfo::Type SelectInfo)
{
	// Only react to direct user clicks; ignore programmatic clears from list refreshes.
	if (!Item.IsValid() || SelectInfo != ESelectInfo::OnMouseClick)
	{
		return;
	}

	TGuardValue<bool> SelectingGuard(bSelectingFromList, true);

	const FString Value = Item->Value;
	TextBox->SetText(FText::FromString(Value));
	OnTextCommittedDelegate.ExecuteIfBound(FText::FromString(Value), ETextCommit::OnEnter);

	CloseMenu();
	FocusTextBox();
}

void SDestinationComboBox::OnGlobalFocusChanging(const FFocusEvent& FocusEvent, const FWeakWidgetPath& OldFocusedWidgetPath, const TSharedPtr<SWidget>& OldFocusedWidget, const FWidgetPath& NewFocusedWidgetPath, const TSharedPtr<SWidget>& NewFocusedWidget)
{
	if (!TextBox.IsValid() || bSelectingFromList)
	{
		return;
	}

	const bool bTextBoxHadFocus = OldFocusedWidgetPath.ContainsWidget(TextBox.Get());
	const bool bTextBoxHasFocus = NewFocusedWidgetPath.ContainsWidget(TextBox.Get());

	// The list is only summoned via the dropdown arrow, so we never open on focus. We still close
	// (and commit the typed text) when focus leaves the text box for somewhere other than the popup.
	// Mirrors SSuggestionTextBox: only act on mouse-caused focus loss while open.
	if (bTextBoxHadFocus && !bTextBoxHasFocus && MenuAnchor.IsValid() && MenuAnchor->IsOpen() && FocusEvent.GetCause() == EFocusCause::Mouse)
	{
		// Only close when focus genuinely leaves this control. Clicking the (non-focusable) arrow
		// moves focus to this compound widget itself (it supports keyboard focus), and clicking a row
		// moves it into the popup; neither should dismiss the list. Closing here is reserved for the
		// user clicking some other widget entirely.
		const bool bFocusStaysWithinControl =
			NewFocusedWidgetPath.ContainsWidget(this) ||
			(MenuContentBox.IsValid() && NewFocusedWidgetPath.ContainsWidget(MenuContentBox.Get()));
		if (!bFocusStaysWithinControl)
		{
			// Only close the list here; do NOT commit. This handler runs before the text box's own
			// focus-loss commit, so once the menu is closed HandleTextCommitted(OnUserMovedFocus) runs
			// with the menu closed and commits the typed text exactly once. Committing here as well
			// would deliver the same value to the host twice for one focus-loss action.
			CloseMenu();
		}
	}
}

#undef LOCTEXT_NAMESPACE
