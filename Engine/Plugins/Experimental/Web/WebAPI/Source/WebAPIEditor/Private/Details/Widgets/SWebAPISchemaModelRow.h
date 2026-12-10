// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Details/Widgets/SWebAPISchemaTreeTableRow.h"
#include "SWebAPISchemaTreeTableRow.inl"
#include "Widgets/Views/ITableRow.h"
#include "Widgets/Views/SListView.h"

class FWebAPIModelViewModel;

class SWebAPISchemaModelRow
	: public SWebAPISchemaTreeTableRow<FWebAPIModelViewModel>
{
public:
	SLATE_BEGIN_ARGS(SWebAPISchemaModelRow)
	{ }
	SLATE_END_ARGS()

public:
	void Construct(const FArguments& InArgs, const TSharedRef<FWebAPIModelViewModel>& InViewModel, const TSharedRef<STableViewBase>& InOwnerTableView);
};
