// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SSandboxListRow.h"

#include "Features/Browser/ViewModels/List/ISandboxColumnWidgetFactory.h"
#include "Features/Browser/ViewModels/List/SandboxListItem.h"

namespace UE::SandboxedEditing
{
void SSandboxListRow::Construct(const FArguments& InArgs, const TSharedRef<FSandboxListItem>& InItem, const TSharedRef<STableViewBase>& InOwnerTable)
{
	Item = InItem;
	ColumnFactoryMap = InArgs._ColumnFactories;
	
	HighlightTextAttr = InArgs._HighlightText;
	IsSelectedAttr = InArgs._IsSelected;
	
	SMultiColumnTableRow::Construct(
		SMultiColumnTableRow::FArguments().Padding(InArgs._Padding),
		InOwnerTable
		);
}

TSharedRef<SWidget> SSandboxListRow::GenerateWidgetForColumn(const FName& InColumnName)
{
	if (TSharedRef<ISandboxColumnWidgetFactory>* Factory = ColumnFactoryMap.Find(InColumnName))
	{
		return Factory->Get().MakeColumnWidget(
			FMakeSandboxColumnWidgetArgs(
				Item.ToSharedRef(), HighlightTextAttr,
				FIsSelected::CreateLambda([this]{ return IsSelectedAttr.Get(); })
			)
		);
	}

	checkNoEntry();
	return SNullWidget::NullWidget;
}
}
