// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Input/Reply.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STableViewBase.h"

namespace UE::WidgetFinder::Private::Widgets
{
	/** One displayed property: a category-grouped key/value pair flattened from a record. */
	struct FDetailRow
	{
		FDetailRow(FString InCategory, FString InKey, FString InValue)
			: Category(MoveTemp(InCategory))
			, Key(MoveTemp(InKey))
			, Value(MoveTemp(InValue))
		{
		}

		/** Section name, rendered on the first row of each group and empty on the rest. */
		FString Category;
		FString Key;
		FString Value;
	};

	using FDetailRowPtr = TSharedPtr<FDetailRow>;

	/** One row of the detail property table, pulling its cells from the detail row. */
	class SDetailPropertyRow : public SMultiColumnTableRow<FDetailRowPtr>
	{
	public:
		// The row owns the schema it renders, and the detail view reads these to build the matching header.
		static constexpr FLazyName Category = "Category";
		static constexpr FLazyName Property = "Property";
		static constexpr FLazyName Value = "Value";
		static constexpr FLazyName Actions = "Actions";

		SLATE_BEGIN_ARGS(SDetailPropertyRow) {}
			SLATE_ARGUMENT(FDetailRowPtr, Row)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable);

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override;

	private:
		/** Copy this row's value, not the whole row, to the OS clipboard. */
		FReply HandleCopyClicked();

		FDetailRowPtr Row;
	};
}
