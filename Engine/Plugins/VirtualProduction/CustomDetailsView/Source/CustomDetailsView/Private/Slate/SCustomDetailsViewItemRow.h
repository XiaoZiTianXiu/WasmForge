// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomDetailsViewFwd.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SListView.h"

struct FCustomDetailsViewArgs;

class SCustomDetailsViewItemRow : public STableRow<TSharedPtr<ICustomDetailsViewItem>>
{
public:
	SLATE_BEGIN_ARGS(SCustomDetailsViewItemRow) {}
		SLATE_ARGUMENT(STableRow<TSharedPtr<ICustomDetailsViewItem>>::FArguments, TableRowArgs)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs
		, const TSharedRef<STableViewBase>& InOwnerTable
		, const TSharedPtr<ICustomDetailsViewItem>& InItem
		, const FCustomDetailsViewArgs& InViewArgs);

	//~ Begin STableRow
	virtual void ConstructChildren(ETableViewMode::Type InOwnerTableMode
		, const TAttribute<FMargin>& InPadding
		, const TSharedRef<SWidget>& InContent) override;
	//~ End STableRow
};
