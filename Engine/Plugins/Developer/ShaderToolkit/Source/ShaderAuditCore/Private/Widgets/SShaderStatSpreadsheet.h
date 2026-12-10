// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class IShaderTableModel;
class ITableRow;
class STableViewBase;

class SShaderStatSpreadsheet : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SShaderStatSpreadsheet) {}
		SLATE_ARGUMENT(TSharedPtr<IShaderTableModel>, Model)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	TArray<TSharedPtr<FName>> Items;
	TSharedPtr<IShaderTableModel> Model;
	TArray<FName> ColumnIds;

	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FName> InItem, const TSharedRef<STableViewBase>& OwnerTable);
};
