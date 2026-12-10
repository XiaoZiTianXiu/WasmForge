// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Layout/Visibility.h"
#include "Templates/SharedPointer.h"
#include "WFCoreRecord.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWFDetailPropertyRow.h"
#include "Widgets/Views/SListView.h"

class ITableRow;
class STableViewBase;

namespace UE::WidgetFinder::Private::Widgets
{
	/**
	 * Read-only inspector for the selected record: a property table scaling to any number of trait keys, plus
	 * a combo box choosing which row to inspect out of a multi-row selection. Cheap enough to rebuild from
	 * scratch on each SetSelection, so it tracks selection changes and in-place record updates alike.
	 */
	class SDetails : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDetails) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

		/**
		 * Keeps the previously-inspected record active while it is still selected, else falls back to the
		 * first. Empty input clears the table. Expects InItems in the order they appear on screen, which is
		 * also the order the picker lists them in.
		 */
		void SetSelection(const TArray<FRecordPtr>& InItems);

	private:
		using SDetailListView = SListView<FDetailRowPtr>;
		using SItemComboBox = SComboBox<FRecordPtr>;

		/** Flatten the active record into category-grouped property rows. */
		void RebuildPropertyRows();

		TSharedRef<ITableRow> HandleGenerateDetailRow(FDetailRowPtr Item, const TSharedRef<STableViewBase>& OwnerTable);
		TSharedRef<SWidget> HandleGenerateComboItem(FRecordPtr Item);
		void HandleComboSelectionChanged(FRecordPtr Item, ESelectInfo::Type SelectInfo);
		FText GetActiveItemLabel() const;

		/** The item picker shows only on a multi-row selection, the empty hint only when there are no rows. */
		EVisibility GetItemComboVisibility() const;
		EVisibility GetEmptyHintVisibility() const;

		/** A short "stable id, type" label for the combo button and its items. */
		static FText MakeItemLabel(const FRecordPtr& Item);

		/** Items selected in the result list, and the combo's source. */
		TArray<FRecordPtr> SelectedItems;

		/** The record being inspected, one of SelectedItems, or null when nothing is selected. */
		FRecordPtr ActiveItem;

		/** Flattened property rows for ActiveItem. */
		TArray<FDetailRowPtr> PropertyRows;

		TSharedPtr<SItemComboBox> ItemCombo;
		TSharedPtr<SDetailListView> PropertyList;
	};
}
