// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "WFCoreRecord.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STableViewBase.h"

namespace UE::WidgetFinder::Private::Widgets
{
	/** One row of the result list, rendering a cached widget record by column. */
	class SRow : public SMultiColumnTableRow<FRecordPtr>
	{
	public:
		// Identity only; the rest of a record shows in the detail inspector, including Name, which falls back
		// to Type in the record and so rarely differs from the column beside it. The row owns the schema it
		// renders, and the panel reads these to build the matching header.
		static constexpr FLazyName StableId = "StableId";
		static constexpr FLazyName Type = "Type";
		static constexpr FLazyName Path = "Path";

		SLATE_BEGIN_ARGS(SRow) {}
			SLATE_ARGUMENT(FRecordPtr, Record)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable);

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override;

	private:
		FRecordPtr Record;
	};
}
