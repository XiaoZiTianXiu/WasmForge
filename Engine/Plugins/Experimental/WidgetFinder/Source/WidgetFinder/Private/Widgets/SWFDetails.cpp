// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SWFDetails.h"
#include "Internationalization/Internationalization.h"
#include "UObject/NameTypes.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"

#define LOCTEXT_NAMESPACE "SWFDetails"

namespace UE::WidgetFinder::Private::Widgets
{
	void SDetails::Construct(const FArguments& InArgs)
	{
		ChildSlot
		[
			SNew(SVerticalBox)

			// Only on a multi-row selection: a single record's identity rows already say what is inspected.
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(4.0f, 4.0f, 4.0f, 2.0f)
			[
				SAssignNew(ItemCombo, SItemComboBox)
				.OptionsSource(&SelectedItems)
				.OnGenerateWidget(this, &SDetails::HandleGenerateComboItem)
				.OnSelectionChanged(this, &SDetails::HandleComboSelectionChanged)
				.Visibility(this, &SDetails::GetItemComboVisibility)
				[
					SNew(STextBlock)
					.Text(this, &SDetails::GetActiveItemLabel)
				]
			]

			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SOverlay)

				+ SOverlay::Slot()
				[
					SAssignNew(PropertyList, SDetailListView)
					.ListItemsSource(&PropertyRows)
					.SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &SDetails::HandleGenerateDetailRow)
					.HeaderRow(
						SNew(SHeaderRow)
						+ SHeaderRow::Column(SDetailPropertyRow::Category).DefaultLabel(LOCTEXT("DetailColCategory", "Category")).FillWidth(0.10f)
						+ SHeaderRow::Column(SDetailPropertyRow::Property).DefaultLabel(LOCTEXT("DetailColProperty", "Property")).FillWidth(0.10f)
						+ SHeaderRow::Column(SDetailPropertyRow::Value).DefaultLabel(LOCTEXT("DetailColValue", "Value")).FillWidth(0.80f)
						+ SHeaderRow::Column(SDetailPropertyRow::Actions).DefaultLabel(LOCTEXT("DetailColActions", "Actions")).FixedWidth(56.0f).HAlignHeader(HAlign_Center).HAlignCell(HAlign_Center)
					)
				]

				// Placeholder for an empty selection.
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DetailEmptyHint", "Select a row to inspect its details."))
					.Visibility(this, &SDetails::GetEmptyHintVisibility)
				]
			]
		];
	}

	void SDetails::SetSelection(const TArray<FRecordPtr>& InItems)
	{
		SelectedItems = InItems;

		// Keep the same record while it stays selected, else fall back to the first, the caller passing these in
		// the order they appear on screen, or nothing.
		if (!ActiveItem.IsValid() || !SelectedItems.Contains(ActiveItem))
		{
			ActiveItem = !SelectedItems.IsEmpty() ? SelectedItems[0] : nullptr;
		}

		if (ItemCombo.IsValid())
		{
			ItemCombo->RefreshOptions();

			// Not while the picker is open: SComboBox::SetSelectedItem drives its list, whose selection handler
			// closes the menu unconditionally. The panel refreshes on the store's cadence, and opening the menu
			// is itself a structural change, so this would shut it the moment it was opened.
			if (!ItemCombo->IsOpen())
			{
				ItemCombo->SetSelectedItem(ActiveItem);
			}
		}

		RebuildPropertyRows();
	}

	void SDetails::RebuildPropertyRows()
	{
		PropertyRows.Reset();

		if (ActiveItem.IsValid())
		{
			const FRecord& Record = *ActiveItem;

			// Only on the first row of each group, for a cleaner read.
			FString LastCategory;
			auto Add = [this, &LastCategory](const TCHAR* Category, const FString& Key, const FString& Value)
			{
				const FString CategoryCell = (LastCategory == Category) ? FString() : FString(Category);
				LastCategory = Category;
				PropertyRows.Add(MakeShared<FDetailRow>(CategoryCell, Key, Value));
			};
			auto Bool = [](bool bValue) { return bValue ? FString(TEXT("true")) : FString(TEXT("false")); };

			Add(TEXT("Identity"), TEXT("stableid"), Record.StableId.ToString());
			Add(TEXT("Identity"), TEXT("type"), Record.Type);
			Add(TEXT("Identity"), TEXT("name"), Record.Name);
			Add(TEXT("Identity"), TEXT("selector"), Record.Path);
			if (!Record.SourceLocation.IsEmpty())
			{
				Add(TEXT("Identity"), TEXT("source"), Record.SourceLocation);
			}
			if (!Record.WindowTitle.IsEmpty())
			{
				Add(TEXT("Identity"), TEXT("window"), Record.WindowTitle);
			}
			Add(TEXT("Identity"), TEXT("depth"), FString::FromInt(Record.Depth));
			Add(TEXT("Identity"), TEXT("sibling"), FString::FromInt(Record.SiblingIndex));
			Add(TEXT("Identity"), TEXT("nthtype"), FString::FromInt(Record.TypeIndex));

			// State: what the widget is right now. checked and pressed arrive as meta but are state, so they
			// surface here and are skipped in the generic Data dump below.
			auto IsStateMeta = [](FName Key) { return Key == Meta::Checked || Key == Meta::Pressed; };

			Add(TEXT("State"), TEXT("visible"), Bool(Record.bVisible));
			Add(TEXT("State"), TEXT("enabled"), Bool(Record.bEnabled));
			Add(TEXT("State"), TEXT("hovered"), Bool(Record.bHovered));
			Add(TEXT("State"), TEXT("focused"), Bool(Record.bFocused));
			Add(TEXT("State"), TEXT("detached"), Bool(Record.bDetached));
			for (const TPair<FName, FString>& Pair : Record.Meta)
			{
				if (IsStateMeta(Pair.Key))
				{
					Add(TEXT("State"), Pair.Key.ToString(), Pair.Value);
				}
			}

			// Capability: what the widget can be.
			Add(TEXT("Capability"), TEXT("focusable"), Bool(Record.bFocusable));
			Add(TEXT("Capability"), TEXT("hoverable"), Bool(Record.bHoverable));
			Add(TEXT("Capability"), TEXT("navigable"), Bool(Record.IsNavigable()));
			Add(TEXT("Capability"), TEXT("customnav"), Bool(Record.bHasCustomNav));

			Add(TEXT("Geometry"), TEXT("position"), FString::Printf(TEXT("%.0f, %.0f"), Record.PosX, Record.PosY));
			Add(TEXT("Geometry"), TEXT("size"), FString::Printf(TEXT("%.0f x %.0f"), Record.SizeX, Record.SizeY));

			// Sorted, because the backends disagree on meta order and neither is a presentation order: SQLite
			// returns it by key, TEDS in the hash order of the row's key set. Pointers, so the sort moves no
			// strings, and by key so a layered image's brushname, brushname_1, brushname_2 read in sequence.
			TArray<const TPair<FName, FString>*> DataMeta;
			DataMeta.Reserve(Record.Meta.Num());
			for (const TPair<FName, FString>& Pair : Record.Meta)
			{
				if (!IsStateMeta(Pair.Key))
				{
					DataMeta.Add(&Pair);
				}
			}
			DataMeta.Sort([](const TPair<FName, FString>& A, const TPair<FName, FString>& B)
			{
				return A.Key.LexicalLess(B.Key);
			});

			for (const TPair<FName, FString>* Pair : DataMeta)
			{
				Add(TEXT("Data"), Pair->Key.ToString(), Pair->Value);
			}
		}

		if (PropertyList.IsValid())
		{
			PropertyList->RequestListRefresh();
		}
	}

	TSharedRef<ITableRow> SDetails::HandleGenerateDetailRow(FDetailRowPtr Item, const TSharedRef<STableViewBase>& OwnerTable)
	{
		return SNew(SDetailPropertyRow, OwnerTable)
			.Row(Item);
	}

	TSharedRef<SWidget> SDetails::HandleGenerateComboItem(FRecordPtr Item)
	{
		return SNew(STextBlock)
			.Text(MakeItemLabel(Item));
	}

	void SDetails::HandleComboSelectionChanged(FRecordPtr Item, ESelectInfo::Type SelectInfo)
	{
		// Ignore SetSelection's programmatic re-selection of the same item.
		if (SelectInfo == ESelectInfo::Direct && Item == ActiveItem)
		{
			return;
		}
		if (Item.IsValid())
		{
			ActiveItem = Item;
			RebuildPropertyRows();
		}
	}

	FText SDetails::GetActiveItemLabel() const
	{
		return ActiveItem.IsValid() ? MakeItemLabel(ActiveItem) : LOCTEXT("DetailNoSelection", "(nothing selected)");
	}

	EVisibility SDetails::GetItemComboVisibility() const
	{
		// Only on a multi-row selection: a single record's identity rows already say what is inspected.
		return SelectedItems.Num() > 1 ? EVisibility::Visible : EVisibility::Collapsed;
	}

	EVisibility SDetails::GetEmptyHintVisibility() const
	{
		return PropertyRows.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
	}

	FText SDetails::MakeItemLabel(const FRecordPtr& Item)
	{
		if (!Item.IsValid())
		{
			return FText::GetEmpty();
		}
		// Led by the id, a multi-row selection usually being several widgets of the same type, which neither
		// Type nor Name, falling back to Type in the record, tells apart.
		return FText::FromString(FString::Printf(TEXT("%s - %s"), *Item->StableId.ToString(), *Item->Type));
	}
}

#undef LOCTEXT_NAMESPACE
